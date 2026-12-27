"""Socket-free simulator regression tests; no listener or Android build is started.

python -B -m unittest discover -s tools -p test_device_simulator.py -v
"""

from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout
import hashlib
import io
import json
from types import SimpleNamespace
import unittest
from urllib.parse import quote

from device_simulator import (
    ALL_MASK, API_PATHS, BODY_CAPS, GET_PATHS, MAX_UPLOAD, POST_PATHS,
    Handler, Simulator, valid_name,
)


class ContractTests(unittest.TestCase):
    def setUp(self):
        self.sim = Simulator()

    def get(self, path):
        status, payload = self.sim.dispatch("GET", path)
        self.assertEqual(200, status)
        return payload

    def post(self, path, data):
        raw = json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        return self.sim.dispatch("POST", path, raw)

    def test_all_get_routes_and_coherent_measurements(self):
        for path in GET_PATHS:
            with self.subTest(path=path):
                self.assertIsInstance(self.get(path), dict)
        m, p = self.get("/api/meas"), self.get("/api/proto")
        self.assertEqual(8, len(m["ports"]))
        for ch in range(4):
            a, c = m["ports"][ch], m["ports"][ch + 4]
            self.assertEqual(a["v"], c["v"])
            self.assertEqual(a["proto"], c["proto"])
            self.assertEqual(a["proto"], p["ch"][ch]["neg"])
            self.assertEqual(a["pallow"], p["ch"][ch]["allow"])
            self.assertAlmostEqual(a["p"], a["v"] * a["i"], delta=0.06)
            self.assertEqual({"v", "i", "p", "on", "present", "proto", "pallow"}, set(a))
        self.assertLess(sum(p["p"] for p in m["ports"]), m["pin"])
        self.assertEqual(self.get("/api/status")["sto_used"], self.get("/api/files")["used"])

    def test_all_protocol_bits_masks_presets_and_pending_readback(self):
        for ch in range(4):
            for bit in range(24):
                code, result = self.post("/api/proto", dict(ch=ch, sw=bit, on=False))
                self.assertEqual(200, code)
                self.assertTrue(result["ch"][ch]["pend"])
                self.assertEqual(ALL_MASK ^ (1 << bit), int(result["ch"][ch]["cfg"], 16))
                settled = self.get("/api/proto")["ch"]
                self.assertFalse(settled[ch]["pend"])
                self.assertEqual(settled[ch]["cfg"], settled[ch]["chip"])
                for other in range(4):
                    if other != ch:
                        self.assertEqual(ALL_MASK, int(settled[other]["cfg"], 16))
                self.assertEqual(200, self.post("/api/proto", dict(ch=ch, sw=bit, on=True))[0])
        self.post("/api/proto", dict(ch=-1, preset="pps_off"))
        state = self.get("/api/proto")
        self.assertTrue(all(not int(c["cfg"], 16) & (1 << 18) for c in state["ch"]))
        self.assertFalse(state["ch"][3]["allow"])
        self.assertFalse(self.get("/api/meas")["ports"][7]["pallow"])
        self.post("/api/proto", dict(ch=-1, preset="pps_on"))
        self.assertTrue(self.get("/api/proto")["ch"][3]["allow"])
        self.post("/api/proto", dict(ch=-1, mask=0))
        self.assertTrue(all(c["cfg"] == "00000000" for c in self.get("/api/proto")["ch"]))
        self.post("/api/proto", dict(ch=-1, preset="all_on"))
        self.assertTrue(all(c["cfg"] == "00FFFFFF" for c in self.get("/api/proto")["ch"]))

    def test_full_fan_state_and_protection(self):
        config = dict(mode=1, manual=63, start=38.5, minp=22, full=62.5, max=91, floor=74.5)
        code, result = self.post("/api/fan", config)
        self.assertEqual(200, code)
        self.assertNotIn("ok", result)
        self.assertEqual(result, self.get("/api/fan"))
        self.assertEqual(63, result["applied"])
        for key, value in config.items():
            self.assertEqual(value, result[key])
        result = self.post("/api/fan", dict(mode=2, floor=45))[1]
        self.assertTrue(result["forced"])
        self.assertEqual(91, result["applied"])
        self.assertEqual(25000, result["pwm_hz"])
        self.assertEqual(15, result["pin"])

    def test_calibration_update_reset_and_validation(self):
        for ch in range(4):
            entry = dict(vg=990 + ch, vo=-20 + ch, ig=1010 + ch, io=10 + ch)
            code, result = self.post("/api/cal", dict(ch=ch, **entry))
            self.assertEqual(200, code)
            self.assertEqual(dict(ok=True, ch=ch, **entry), result)
            self.assertEqual(entry, self.get("/api/cal")["cal"][ch])
        self.post("/api/cal", dict(reset=1))
        self.assertEqual([dict(vg=1000, vo=0, ig=1000, io=0)] * 4, self.get("/api/cal")["cal"])
        for body in ({}, dict(ch=0), dict(ch=4, vg=1000), dict(ch=0, vg=499), dict(ch=0, io=10001)):
            self.assertEqual(400, self.post("/api/cal", body)[0])

    def test_display_time_couple_and_card_roundtrip(self):
        for pct in (0, 5, 37, 73, 100):
            self.assertEqual(200, self.post("/api/backlight", dict(bl=pct))[0])
            self.assertLessEqual(abs(self.get("/api/status")["bl"] - pct), 1)
        for ms in (100, 500, 1000):
            self.assertEqual(dict(ok=True, ms=ms), self.post("/api/refresh", dict(ms=ms))[1])
            self.assertEqual(ms, self.get("/api/refresh")["ms"])
        for style in (1, 0):
            self.post("/api/bcstyle", dict(style=style))
            self.assertEqual(style, self.get("/api/bcstyle")["style"])
        order = [4, 2, 0, 3, 1]
        self.post("/api/page_order", {f"p{i}": value for i, value in enumerate(order)})
        self.assertEqual(order, self.get("/api/page_order")["order"])
        self.post("/api/time", dict(epoch_ms=1794112440000))
        status = self.get("/api/status")
        self.assertEqual("manual", status["src"])
        self.assertTrue(status["time_ok"])
        message = '今天一起吃饭，"约定"与\\星光'
        self.post("/api/couple", dict(msg=message, ann="2024-06-01"))
        self.assertEqual(message, self.get("/api/status")["msg"])
        cfg = dict(c1ty=1, c1d="2027-01-01", c1ti='生日"约定"', mgty=2, mgd="", mgti="我们的留言", rot=0, iv=45)
        code, cards = self.post("/api/cards", cfg)
        self.assertEqual(200, code)
        self.assertNotIn("ok", cards)
        self.assertEqual(cards, self.get("/api/cards"))
        self.assertEqual(message, cards["pv"]["mg"]["text"])
        self.assertEqual(cfg["c1ti"], cards["pv"]["c1"]["title"])
        self.assertEqual("days", cards["pv"]["c1"]["kind"])
        self.assertEqual("msg", cards["pv"]["mg"]["kind"])
        escaped = json.dumps(dict(msg='一起 "yes"'), ensure_ascii=True).encode()
        self.assertEqual(200, self.sim.dispatch("POST", "/api/couple", escaped)[0])
        self.assertEqual('一起 "yes"', self.get("/api/status")["msg"])
        self.assertEqual(200, self.post("/api/cards", dict(rot=1, iv=15))[0])
        self.assertTrue(self.get("/api/cards")["rot"])

    def test_scan_settings_and_weather_shapes(self):
        self.assertEqual({"done": False}, self.get("/api/wifiscan/result"))
        self.assertEqual({"ok": True}, self.get("/api/wifiscan"))
        self.assertEqual({"done": False}, self.get("/api/wifiscan/result"))
        scan = self.get("/api/wifiscan/result")
        self.assertTrue(scan["done"])
        self.assertEqual('客厅 "WiFi"', scan["aps"][1]["ssid"])
        self.assertEqual({"done": True, "aps": []}, self.get("/api/wifiscan/result"))
        self.post("/api/settings", {"ssid": "实验室网络", "pass": "wifi-secret", "tz_min": 330})
        status = self.get("/api/status")
        self.assertEqual("实验室网络", status["ssid"])
        self.assertEqual(330, status["tz_min"])
        self.assertEqual("CONNECTED", status["wifi"])
        self.assertEqual((200, {"ok": True}), self.post("/api/weather", dict(key="weather-secret", city="杭州", interval=45)))
        weather = self.get("/api/weather")
        self.assertTrue(weather["key_set"])
        self.assertEqual("杭州", weather["city"])
        self.assertEqual(45, weather["interval"])
        self.post("/api/weather", dict(key="", city="上海", interval=9999))
        self.assertTrue(self.get("/api/weather")["key_set"])
        self.assertEqual(720, self.get("/api/weather")["interval"])
        self.post("/api/weather", dict(clear=True, city="上海", interval=0))
        weather = self.get("/api/weather")
        self.assertFalse(weather["key_set"])
        self.assertFalse(weather["ok"])
        self.assertFalse(weather["has_data"])
        self.assertEqual(5, weather["interval"])
        self.assertEqual("-", weather["upd"])
        state = json.dumps(self.get("/__test/state"), ensure_ascii=False)
        self.assertNotIn("wifi-secret", state)
        self.assertNotIn("weather-secret", state)

    def test_file_hash_limits_metadata_overwrite_and_delete(self):
        data = bytes(range(256)) * 513 + b"\0\r\n\xff"
        code, receipt = self.sim.dispatch("POST", "/api/files?name=payload.BIN", data)
        self.assertEqual(200, code)
        self.assertEqual(dict(ok=True, name="payload.BIN", size=len(data)), receipt)
        files = self.get("/api/files")
        self.assertEqual([dict(n="payload.BIN", s=len(data))], files["files"])
        state = self.get("/__test/state")["files"]["payload.BIN"]
        self.assertEqual(hashlib.sha256(data).hexdigest(), state["sha256"])
        self.assertNotIn("sha256", json.dumps(files))  # Test-only metadata, never a firmware endpoint field.
        self.sim.dispatch("POST", "/api/files?name=payload.BIN", b"\0\xff")
        self.assertEqual(2, self.get("/api/files")["files"][0]["s"])
        self.assertEqual((200, {"ok": True}), self.post("/api/files/del", dict(name="payload.BIN")))
        self.assertFalse(self.post("/api/files/del", dict(name="payload.BIN"))[1]["ok"])
        self.assertEqual([], self.get("/api/files")["files"])
        for name in ("a.b", ".png", "../a.png", "bad name.png", "中文.png", "a.exe", "a" * 28 + ".bin", "folder/a.bin"):
            self.assertFalse(valid_name(name))
            code, payload = self.sim.dispatch("POST", "/api/files?name=" + quote(name), b"x")
            self.assertEqual(200, code)
            self.assertFalse(payload["ok"])
        for name in ("x.bin", "a" * 27 + ".bin", "Image.JPG", "a.rgb565"):
            self.assertTrue(valid_name(name))
        for size in (0, MAX_UPLOAD + 1):
            code, payload = self.sim.dispatch("POST", "/api/files?name=limit.bin", b"", declared_size=size)
            self.assertEqual(200, code)
            self.assertEqual("大小为空或超过 8MB", payload["err"])
        # Eight MiB passes the per-request limit but cannot fit on this FAT fixture.
        self.assertEqual("剩余空间不够", self.sim.dispatch("POST", "/api/files?name=limit.bin", b"", MAX_UPLOAD)[1]["err"])
        incomplete = self.sim.dispatch("POST", "/api/files?name=broken.bin", b"ab", 10)[1]
        self.assertFalse(incomplete["ok"])
        self.assertNotIn("broken.bin", self.get("/__test/state")["files"])

    def test_invalid_bodies_and_atomic_configuration(self):
        bad = [
            ("/api/proto", dict(ch=0, sw=18)), ("/api/proto", dict(ch=0, sw=24, on=True)),
            ("/api/proto", dict(ch=0, mask=ALL_MASK + 1)), ("/api/proto", dict(ch=0, preset="invalid")),
            ("/api/fan", {}), ("/api/fan", dict(mode=3)), ("/api/fan", dict(start=70, full=60)),
            ("/api/fan", dict(minp=70, max=30)), ("/api/cards", dict(iv=4)),
            ("/api/cards", dict(c1ty=3)), ("/api/refresh", dict(ms=250)),
            ("/api/bcstyle", dict(style=2)), ("/api/backlight", dict(bl=101)),
            ("/api/time", dict(epoch_ms=0)),
            ("/api/page_order", dict(p0=0, p1=1, p2=1, p3=3, p4=4)),
            ("/api/page_order", dict(p0=0, p1=1, p2=2, p3=3)),
        ]
        for path, body in bad:
            with self.subTest(path=path, body=body):
                self.assertEqual(400, self.post(path, body)[0])
        for path, cap in BODY_CAPS.items():
            if path == "/api/files/del":
                self.assertFalse(self.sim.dispatch("POST", path, b"")[1]["ok"])
                continue
            self.assertEqual(400, self.sim.dispatch("POST", path, b"")[0])
            self.assertEqual(400, self.sim.dispatch("POST", path, b"x" * cap)[0])
        self.assertEqual(400, self.post("/api/bcstyle", dict(other=0, style=1))[0])
        self.assertEqual(0, self.get("/api/bcstyle")["style"])
        self.assertEqual([0, 1, 2, 3, 4], self.get("/api/page_order")["order"])
        # These firmware handlers allow partial/empty objects; do not invent a rejection.
        for path in ("/api/weather", "/api/couple", "/api/settings"):
            self.assertEqual((200, {"ok": True}), self.post(path, {}))

    def test_one_shot_failure_counts_sanitization_and_reset(self):
        self.get("/__test/fail?path=/api/bcstyle")
        self.assertEqual(500, self.post("/api/bcstyle", dict(style=1))[0])
        self.assertEqual(0, self.get("/api/bcstyle")["style"])
        self.assertEqual(200, self.post("/api/bcstyle", dict(style=1))[0])
        state = self.get("/__test/state")
        self.assertEqual(3, state["request_count"])
        self.assertEqual(2, state["requests"]["POST /api/bcstyle"])
        self.assertEqual([], state["pending_failures"])
        self.assertEqual({"style": 1}, state["operations"][0]["requested"])
        self.assertFalse(state["operations"][0]["accepted"])
        self.assertEqual(400, self.sim.dispatch("GET", "/__test/fail?path=/secret")[0])
        self.get("/__test/reset")
        state = self.get("/__test/state")
        self.assertEqual(0, state["request_count"])
        self.assertEqual({}, state["requests"])
        self.assertEqual([], state["operations"])
        self.assertEqual({}, state["files"])
        self.assertEqual(0, state["style"])

    def test_dispatch_thread_safety(self):
        with ThreadPoolExecutor(max_workers=8) as pool:
            replies = list(pool.map(lambda _: self.sim.dispatch("GET", "/api/status"), range(64)))
        self.assertTrue(all(code == 200 for code, _ in replies))
        self.assertEqual(64, self.get("/__test/state")["request_count"])

    def memory_http(self, request):
        output, log = io.BytesIO(), io.StringIO()

        class MemoryHandler(Handler):
            def setup(self):
                self.rfile = io.BytesIO(request)
                self.wfile = output

            def finish(self):
                pass

        with redirect_stdout(log):
            MemoryHandler(None, ("127.0.0.1", 12345), SimpleNamespace(simulator=self.sim))
        return output.getvalue(), log.getvalue()

    def test_wire_single_response_close_length_and_no_query_logging(self):
        wire, log = self.memory_http(b"GET /api/status?pass=never-log-me&key=also-secret HTTP/1.1\r\nHost: localhost\r\n\r\n")
        headers, body = wire.split(b"\r\n\r\n", 1)
        self.assertEqual(1, wire.count(b"HTTP/1.1 "))
        self.assertEqual(1, headers.count(b"Connection: close"))
        self.assertIn(f"Content-Length: {len(body)}".encode(), headers)
        self.assertEqual("CPM-A1B2C3", json.loads(body)["ap"])
        self.assertNotIn("never-log-me", log)
        self.assertNotIn("also-secret", log)
        self.assertNotIn("?", log)
        unknown, log = self.memory_http(b"GET /a-secret-path HTTP/1.1\r\nHost: localhost\r\n\r\n")
        self.assertIn(b"404", unknown.split(b"\r\n", 1)[0])
        self.assertNotIn("a-secret-path", log)

    def test_wire_post_binary_and_error_shapes(self):
        payload = b"\x00\xff\r\n\x80"
        request = b"POST /api/files?name=wire.bin HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\n" + payload
        wire, _ = self.memory_http(request)
        self.assertEqual(dict(ok=True, name="wire.bin", size=5), json.loads(wire.split(b"\r\n\r\n", 1)[1]))
        self.assertEqual(hashlib.sha256(payload).hexdigest(), self.get("/__test/state")["files"]["wire.bin"]["sha256"])
        for request, status in (
            (b"POST /api/fan HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\n{}", b"400"),
            (b"POST /api/files?name=x.bin HTTP/1.1\r\nHost: localhost\r\nContent-Length: 8388609\r\n\r\n", b"200"),
            (b"POST /api/files?name=x.bin HTTP/1.1\r\nHost: localhost\r\nExpect: 100-continue\r\nContent-Length: 1\r\n\r\nx", b"417"),
            (b"POST /api/fan HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n", b"400"),
        ):
            wire, _ = self.memory_http(request)
            self.assertEqual(1, wire.count(b"HTTP/1.1 "))
            self.assertIn(status, wire.split(b"\r\n", 1)[0])
            self.assertIn(b"Connection: close", wire)

    def test_route_method_contract(self):
        self.assertEqual(API_PATHS, GET_PATHS | POST_PATHS)
        self.assertEqual(405, self.sim.dispatch("GET", "/api/backlight")[0])
        self.assertEqual(405, self.sim.dispatch("POST", "/api/status", b"{}")[0])
        self.assertEqual(404, self.sim.dispatch("GET", "/api/not-real")[0])


if __name__ == "__main__":
    unittest.main()
