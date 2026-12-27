#!/usr/bin/env python3
"""ChargePro firmware HTTP fixture, Python standard library only.

Run manually: python tools/device_simulator.py
Then: adb reverse tcp:8765 tcp:8765
No sockets are created on import. The only bind is 127.0.0.1:8765.

Contract sources: web_admin.cpp, storage.cpp, proto.h/proto.cpp, fan.cpp,
cards.cpp, app_time.cpp and weather.cpp in ChargeProMax_V1.3/idf/main.
Hardware scheduling is deterministic: protocol writes settle on the next API
request, scan has one pending poll, WiFi connects on the next status read.
Weather models configuration and cached data, not an external provider.

Simulator-only controls (GET or POST): /__test/reset, /__test/fail?path=/api/bcstyle.
GET /__test/state: normal snapshots, API request counts, sanitized operation
history and file SHA256 metadata. Control requests do not count as API calls.
Reset clears everything. Failure injection affects exactly the next request to
that path without modifying device state. No request bodies, query strings,
WiFi passwords or weather keys are logged or retained in operation history.
"""

from collections import Counter, deque
from copy import deepcopy
from datetime import datetime, timedelta, timezone
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
import re
import threading
import time
from urllib.parse import parse_qs, urlsplit

HOST, PORT = "127.0.0.1", 8765
MAX_UPLOAD = 8 * 1024 * 1024
ALL_MASK = (1 << 24) - 1  # proto.h V91: 21 protocol + 3 line-compensation bits.
STORAGE_TOTAL = 8_060_928  # Representative usable FAT capacity, not a power rating.
BASE_EPOCH = int(datetime(2026, 11, 8, 4, 34, tzinfo=timezone.utc).timestamp())
GET_PATHS = {
    "/api/status", "/api/meas", "/api/proto", "/api/cal", "/api/fan",
    "/api/refresh", "/api/bcstyle", "/api/page_order", "/api/cards",
    "/api/weather", "/api/wifiscan", "/api/wifiscan/result", "/api/files",
}
BODY_CAPS = {
    "/api/settings": 512, "/api/time": 128, "/api/backlight": 64,
    "/api/couple": 512, "/api/weather": 320, "/api/page_order": 128,
    "/api/cal": 160, "/api/fan": 256, "/api/refresh": 64,
    "/api/bcstyle": 48, "/api/proto": 128, "/api/cards": 256,
    "/api/files/del": 160,
}
POST_PATHS = set(BODY_CAPS) | {"/api/files"}
API_PATHS = GET_PATHS | POST_PATHS
NAME_ERROR = "文件名不合法：ASCII/数字/._-，4..31 字，后缀 png/jpg/jpeg/bmp/rgb565/bin"


def valid_name(name):
    return (4 <= len(name) <= 31 and
            re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]*", name) is not None and
            "." in name and name.rsplit(".", 1)[1].lower() in
            {"png", "jpg", "jpeg", "bmp", "rgb565", "bin"})


def fail(message):
    # Storage errors deliberately use HTTP 200, unlike invalid web_admin bodies.
    return {"ok": False, "err": message}


def clipped(value, capacity, strict=False):
    raw = value.split("\0", 1)[0].encode("utf-8")[:capacity - 1]
    return raw.decode("utf-8", errors="strict" if strict else "replace")


def visible(value):
    # web_admin::json_escape drops control characters rather than escaping them.
    return "".join(c for c in value.split("\0", 1)[0] if ord(c) >= 32)


def date_days(value):
    m = re.match(r"\s*(\d+)-(\d+)-(\d+)", value)
    if not m:
        return 0
    y, month, day = map(int, m.groups())
    if y < 1970 or not 1 <= month <= 12 or not 1 <= day <= 31:
        return 0
    # Same civil-date arithmetic as firmware, including February day overflow.
    y -= month <= 2
    era, yoe = divmod(y, 400)
    doy = (153 * (month + (-3 if month > 2 else 9)) + 2) // 5 + day - 1
    return era * 146097 + yoe * 365 + yoe // 4 - yoe // 100 + doy - 719468


def date_text(days):
    return (datetime(1970, 1, 1) + timedelta(days=days)).strftime("%Y-%m-%d") if days > 0 else ""


class BadBody(Exception):
    pass


class Body:
    """Mirror firmware's small field parsers, not a stricter invented JSON API."""

    def __init__(self, raw):
        self.text = raw.decode("utf-8").split("\0", 1)[0]

    def after(self, key):
        token = '"' + key + '":'
        pos = self.text.find(token)
        return None if pos < 0 else self.text[pos + len(token):]

    def integer(self, key, default=None):
        text = self.after(key)
        if text is None:
            return default
        match = re.match(r"\s*([+-]?\d+)", text)
        return int(match[1]) if match else 0  # strtol without an end-pointer check.

    def number(self, key):
        text = self.after(key)
        match = re.match(r"\s*([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)", text or "")
        return float(match[1]) if match else None

    def boolean(self, key):
        text = (self.after(key) or "").lstrip(" \t")
        if text.startswith(("true", "1")):
            return True
        if text.startswith(("false", "0")):
            return False
        return None

    def string(self, key, default=None):
        text = (self.after(key) or "").lstrip()
        if not text.startswith('"'):
            return default
        try:
            value, _ = json.JSONDecoder().raw_decode(text)
            return value if isinstance(value, str) else default
        except ValueError:
            return default

    def first_integer(self, key):
        match = re.match(r'\{"' + re.escape(key) + r'":\s*([+-]?\d+)', self.text)
        if not match:
            raise BadBody()
        return int(match[1])


def in_range(value, low, high):
    if value is None or not low <= value <= high:
        raise BadBody()
    return value


def allowed(mask, neg):
    bits = {1: (8,), 2: (9,), 3: (10,), 4: (2,), 5: (3, 4), 6: (13,),
            8: (5,), 9: (5,), 13: (6,), 14: (7,), 15: (12,)}
    if neg == 7:
        return bool(mask & (1 << 13)) and bool(mask & (1 << 18))
    return any(mask & (1 << bit) for bit in bits[neg]) if neg in bits else True


class Simulator:
    def __init__(self):
        self.lock = threading.RLock()
        self.reset()

    def reset(self):
        self.started = self.clock_set = time.monotonic()
        self.epoch = BASE_EPOCH
        self.status_cfg = dict(time_ok=True, src="ntp", wifi="CONNECTED", ssid="ChargePro-Lab",
                               ip="192.168.1.88", ap="CPM-A1B2C3", tz_min=480, ntp=True,
                               bl=80, rssi=-48, heap_int=126976, heap_ps=6291456,
                               ann="2024-05-20", msg="今天也要一起吃饭")
        self.msg_time = "12:34"
        self.refresh, self.style, self.order = 1000, 0, list(range(5))
        self.masks, self.chips = [ALL_MASK] * 4, [ALL_MASK] * 4
        self.pending, self.viol = [False] * 4, [0] * 4
        self.neg = [2, 0, 6, 7]
        self.calibration = [dict(vg=1000, vo=0, ig=1000, io=0) for _ in range(4)]
        self.fan_cfg = dict(mode=0, manual=60, start=40.0, minp=30, full=65.0, max=100, floor=70.0)
        self.card_cfg = dict(c1=dict(ty=0, d="", ti=""), mg=dict(ty=2, d="", ti=""), rot=False, iv=60)
        self.weather_cfg = dict(key_set=True, busy=False, ok=True, has_data=True, err="",
                                city="邵阳", temp=23, text="晴", high=26, low=18,
                                hum=56, wind=8, upd="12:30", seq=1, interval=30)
        self.scan_poll = None
        self.files = {}
        self.requests = Counter()
        self.operations = deque(maxlen=512)
        self.fail_next = set()

    def now(self):
        return self.epoch + int(time.monotonic() - self.clock_set)

    def used(self):
        # FAT allocation units; replacement requires space for a temporary copy.
        return 32768 + sum((len(data) + 4095) // 4096 * 4096 for data in self.files.values())

    def status(self):
        out = dict(self.status_cfg)
        out.update(time=datetime.fromtimestamp(self.now() + out["tz_min"] * 60, timezone.utc).strftime("%Y-%m-%d %H:%M:%S"),
                   up_s=3600 + int(time.monotonic() - self.started),
                   sto_total=STORAGE_TOTAL, sto_used=self.used(), msg=visible(out["msg"]))
        return out

    def measurements(self):
        ports = []
        voltages, currents = [9.0, 5.0, 12.0, 20.0], [0.75, 0.0, 0.6, 0.0, 1.2, 0.0, 0.9, 2.1]
        for index, current in enumerate(currents):
            ch = index % 4
            c = self.calibration[ch]
            voltage = max(0, voltages[ch] * c["vg"] / 1000 + c["vo"] / 1000)
            current = max(0, current * c["ig"] / 1000 + c["io"] / 1000)
            ports.append(dict(v=round(voltage, 2), i=round(current, 3), p=round(voltage * current, 1),
                              on=current > 0.03, present=True, proto=self.neg[ch],
                              pallow=allowed(self.masks[ch], self.neg[ch])))
        return dict(ina_ok=True, tmp_ok=True, vin=24.0, iin=3.6, pin=86.4, temp=46.5, ports=ports)

    def protocols(self):
        return {"ch": [dict(cfg=f"{self.masks[ch]:08X}", chip=f"{self.chips[ch]:08X}",
                            ok=True, pend=self.pending[ch], neg=self.neg[ch],
                            allow=allowed(self.masks[ch], self.neg[ch]), viol=self.viol[ch], err="")
                       for ch in range(4)]}

    def fan(self):
        c = dict(self.fan_cfg)
        temp = self.measurements()["temp"]
        if c["mode"] == 2 or (c["mode"] == 0 and temp <= c["start"]):
            applied = 0
        elif c["mode"] == 1:
            applied = c["manual"]
        elif temp >= c["full"]:
            applied = c["max"]
        else:
            applied = int(c["minp"] + (c["max"] - c["minp"]) * (temp - c["start"]) / (c["full"] - c["start"]) + 0.5)
        forced = temp >= c["floor"]
        c.update(temp=temp, tmp_ok=True, applied=max(applied, c["max"]) if forced else applied,
                 forced=forced, pwm_hz=25000, pin=15)
        return c

    def cards(self):
        out = deepcopy(self.card_cfg)
        today = (self.now() + 8 * 3600) // 86400
        ann = date_days(self.status_cfg["ann"])
        previews = {}
        for key in ("c1", "mg"):
            p = out[key]
            target = date_days(p["d"]) if p["ty"] == 1 and p["d"] else ann
            default_title = "留言" if p["ty"] == 2 else ("在一起" if p["ty"] == 0 or not p["d"] else ("倒计时" if target > today else "正计时"))
            title = visible(p["ti"] or default_title)
            if p["ty"] == 2 and (not out["rot"] or self.now() // out["iv"] % 2 == 0):
                previews[key] = dict(kind="msg", title=title, text=visible(self.status_cfg["msg"]), meta="来自手机 · " + self.msg_time)
            else:
                days = today - target + 1
                number = days if days >= 1 else target - today
                milestone = (days // 100 + 1) * 100
                note = f"距{milestone}天还有{milestone - days}天" if days >= 1 else f"还有 {number} 天"
                previews[key] = dict(kind="days", title=title, num=str(number), note=note)
            p["ti"] = visible(p["ti"])
        out["pv"] = previews
        return out

    def file_list(self):
        return dict(ok=True, ready=True, total=STORAGE_TOTAL, used=self.used(),
                    files=[dict(n=name, s=len(data)) for name, data in list(self.files.items())[:40]])

    def test_state(self):
        return dict(request_count=sum(self.requests.values()), requests=dict(self.requests),
                    operations=list(self.operations), pending_failures=sorted(self.fail_next),
                    status=self.status(), proto=self.protocols(), cal=self.calibration,
                    fan=self.fan(), cards=self.cards(), weather=self.weather_cfg,
                    refresh=self.refresh, style=self.style, order=self.order,
                    files={name: dict(size=len(data), sha256=hashlib.sha256(data).hexdigest())
                           for name, data in self.files.items()})

    def dispatch(self, method, target, raw=b"", declared_size=None):
        """Socket-free entry point, also used by the regression tests."""
        with self.lock:
            parsed = urlsplit(target)
            path, query = parsed.path, parse_qs(parsed.query, keep_blank_values=True)
            if path == "/__test/reset" and method in {"GET", "POST"}:
                self.reset()
                return 200, {"ok": True}
            if path == "/__test/state" and method == "GET":
                return 200, deepcopy(self.test_state())
            if path == "/__test/fail" and method in {"GET", "POST"}:
                chosen = query.get("path", [""])[0]
                if chosen not in API_PATHS:
                    return 400, "Bad Request"
                self.fail_next.add(chosen)
                return 200, {"ok": True}
            if path not in API_PATHS:
                return 404, "Not Found"
            self.requests[f"{method} {path}"] += 1
            event = dict(index=sum(self.requests.values()), method=method, path=path, bytes=len(raw))
            # Only allowlisted numeric/boolean fields and fixed enum values enter logs.
            # Arbitrary JSON keys, free text and URL queries never enter logs.
            if method == "POST" and path != "/api/files":
                try:
                    b = Body(raw)
                    numeric = ("ch", "sw", "mask", "reset", "mode", "manual", "minp", "max",
                               "bl", "ms", "style", "iv", "rot", "interval", "vg", "vo", "ig", "io",
                               "p0", "p1", "p2", "p3", "p4", "c1ty", "mgty")
                    event["requested"] = {k: b.integer(k) for k in numeric if b.after(k) is not None}
                    for k in ("start", "full", "floor"):
                        if b.number(k) is not None and math.isfinite(b.number(k)):
                            event["requested"][k] = b.number(k)
                    if b.boolean("on") is not None:
                        event["requested"]["on"] = b.boolean("on")
                    preset = b.string("preset")
                    if preset in {"all_on", "pps_on", "pps_off"}:
                        event["requested"]["preset"] = preset
                except (ValueError, UnicodeError):
                    pass
            try:
                if path in self.fail_next:
                    self.fail_next.remove(path)
                    code, payload = 500, "Injected HTTP failure"
                else:
                    # Stand-in for firmware main-loop I2C work between HTTP calls.
                    for ch in range(4):
                        if self.pending[ch]:
                            self.chips[ch], self.pending[ch] = self.masks[ch], False
                            if not allowed(self.masks[ch], self.neg[ch]):
                                self.viol[ch] += 1
                    if method == "GET" and path in GET_PATHS:
                        code, payload = 200, self.get(path)
                    elif method == "POST" and path in POST_PATHS:
                        code, payload = 200, self.post(path, query, raw, len(raw) if declared_size is None else declared_size)
                    else:
                        code, payload = 405, "Method Not Allowed"
            except (BadBody, UnicodeError, ValueError, OverflowError):
                code, payload = 400, "Bad Request"
            event.update(status=code, accepted=code == 200 and not (isinstance(payload, dict) and payload.get("ok") is False))
            self.operations.append(event)
            return code, deepcopy(payload)

    def get(self, path):
        if path == "/api/status":
            if self.status_cfg["wifi"] == "CONNECTING":
                self.status_cfg.update(wifi="CONNECTED", ip="192.168.1.88", rssi=-48)
            return self.status()
        if path == "/api/wifiscan":
            self.scan_poll = 0
            return {"ok": True}
        if path == "/api/wifiscan/result":
            if self.scan_poll is None:
                return {"done": False}
            self.scan_poll += 1
            if self.scan_poll == 1:
                return {"done": False}
            aps = [dict(ssid="ChargePro-Lab", rssi=-48, lock=True),
                   dict(ssid='客厅 "WiFi"', rssi=-62, lock=True),
                   dict(ssid="Guest", rssi=-70, lock=False)] if self.scan_poll == 2 else []
            return dict(done=True, aps=aps)
        routes = {"/api/meas": self.measurements, "/api/proto": self.protocols,
                  "/api/cal": lambda: {"cal": self.calibration}, "/api/fan": self.fan,
                  "/api/refresh": lambda: {"ms": self.refresh}, "/api/bcstyle": lambda: {"style": self.style},
                  "/api/page_order": lambda: {"order": self.order}, "/api/cards": self.cards,
                  "/api/weather": lambda: self.weather_cfg, "/api/files": self.file_list}
        return routes[path]()

    def post(self, path, query, raw, size):
        if path == "/api/files":
            name = query.get("name", [""])[0]
            if not valid_name(name):
                return fail(NAME_ERROR)
            if size <= 0 or size > MAX_UPLOAD:
                return fail("大小为空或超过 8MB")
            if STORAGE_TOTAL - self.used() < size + 65536:
                return fail("剩余空间不够")
            if len(raw) != size:
                return fail(f"写入不完整（只收到 {len(raw)} 字节）")
            self.files[name] = bytes(raw)
            return dict(ok=True, name=name, size=size)
        if path == "/api/files/del":
            # storage.cpp does not JSON-unescape this field and only reads 159 bytes.
            text = raw[:159].decode("utf-8", errors="replace")
            match = re.search(r'"name"[^\"]*"([^\"]*)"', text)
            if not match or len(match[1].encode("utf-8")) >= 64:
                return fail("缺 name")
            name = match[1]
            if not valid_name(name):
                return fail("文件名不合法")
            if name not in self.files:
                return fail("删除失败")
            del self.files[name]
            return {"ok": True}
        if not 0 < size < BODY_CAPS[path] or size != len(raw):
            raise BadBody()
        b = Body(raw)
        if path == "/api/proto":
            ch = b.integer("ch")
            mask, sw = b.integer("mask"), b.integer("sw")
            preset = b.string("preset") if mask is None and sw is None else None
            if ch is None or ch >= 4 or (mask is None and sw is None and preset is None):
                raise BadBody()
            if mask is not None:
                in_range(mask, 0, ALL_MASK)
            if sw is not None:
                in_range(sw, 0, 23)
                if mask is None and b.boolean("on") is None:
                    raise BadBody()
            if preset is not None and preset not in {"all_on", "pps_on", "pps_off"}:
                raise BadBody()
            for i in range(4) if ch < 0 else [ch]:
                bit = 1 << (sw if sw is not None else 18)
                if mask is not None or preset == "all_on":
                    self.masks[i] = mask if mask is not None else ALL_MASK
                elif (sw is not None and b.boolean("on")) or preset == "pps_on":
                    self.masks[i] |= bit
                else:
                    self.masks[i] &= ~bit
                self.pending[i] = True
            return dict(ok=True, **self.protocols())
        if path == "/api/cal":
            if b.integer("reset", 0):
                self.calibration = [dict(vg=1000, vo=0, ig=1000, io=0) for _ in range(4)]
                return {"ok": True}
            ch = in_range(b.integer("ch"), 0, 3)
            c, touched = dict(self.calibration[ch]), False
            for key, lo, hi in (("vg", 500, 1500), ("vo", -5000, 5000), ("ig", 500, 1500), ("io", -10000, 10000)):
                value = b.integer(key)
                if value is not None:
                    c[key], touched = in_range(value, lo, hi), True
            if not touched:
                raise BadBody()
            self.calibration[ch] = c
            return dict(ok=True, ch=ch, **c)
        if path == "/api/fan":
            c, touched = dict(self.fan_cfg), False
            for key, lo, hi in (("mode", 0, 2), ("manual", 0, 100), ("minp", 0, 100), ("max", 0, 100),
                                ("start", 0, 120), ("full", 0.1, 150), ("floor", 45, 90)):
                is_temp = key in {"start", "full", "floor"}
                value = b.number(key) if is_temp else b.integer(key)
                if value is not None:
                    in_range(value, lo, hi)
                    c[key], touched = (int(value * 10 + 0.5) / 10 if is_temp else value), True
            if not touched or c["max"] < c["minp"] or c["full"] <= c["start"]:
                raise BadBody()
            self.fan_cfg = c
            return self.fan()  # Full state, NOT {ok:true}.
        if path == "/api/settings":
            ssid = clipped(b.string("ssid", ""), 33)
            self.status_cfg.update(ssid=ssid, tz_min=b.integer("tz_min", self.status_cfg["tz_min"]))
            if ssid:
                self.status_cfg["wifi"] = "CONNECTING"
            # Password is deliberately never stored; no authentication is simulated.
        elif path == "/api/time":
            ms = b.first_integer("epoch_ms")
            if ms <= 0:
                raise BadBody()
            self.epoch, self.clock_set = ms // 1000, time.monotonic()
            self.status_cfg.update(time_ok=True, src="manual")
        elif path == "/api/backlight":
            pct = in_range(b.first_integer("bl"), 0, 100)
            self.status_cfg["bl"] = (pct * 255 // 100) * 100 // 255
        elif path == "/api/refresh":
            value = b.first_integer("ms")
            if value not in {100, 500, 1000}:
                raise BadBody()
            self.refresh = value
            return dict(ok=True, ms=value)
        elif path == "/api/bcstyle":
            self.style = in_range(b.first_integer("style"), 0, 1)
            return dict(ok=True, style=self.style)
        elif path == "/api/page_order":
            order = [b.integer(f"p{i}") for i in range(5)]
            if any(v is None for v in order):
                raise BadBody()
            order = [v & 255 for v in order]  # Firmware casts each long to uint8_t.
            if sorted(order) != list(range(5)):
                raise BadBody()
            self.order = order
        elif path == "/api/couple":
            msg = clipped(b.string("msg", ""), 128)
            ann = date_days(clipped(b.string("ann", ""), 16))
            if msg:
                self.status_cfg["msg"] = msg
            if ann > 0:
                self.status_cfg["ann"] = date_text(ann)
            self.msg_time = datetime.fromtimestamp(self.now() + 8 * 3600, timezone.utc).strftime("%H:%M")
        elif path == "/api/cards":
            c, touched = deepcopy(self.card_cfg), False
            for panel in ("c1", "mg"):
                ty = b.integer(panel + "ty")
                if ty is not None:
                    c[panel]["ty"], touched = in_range(ty, 0, 2), True
                date = b.string(panel + "d")
                if date is not None:
                    c[panel]["d"], touched = date_text(date_days(clipped(date, 24))), True
                title = b.string(panel + "ti")
                if title is not None:
                    try:
                        c[panel]["ti"] = clipped(title, 32, strict=True)
                    except UnicodeError:
                        return fail("保存失败：标题编码不合法或 NVS 写入失败")
                    touched = True
            if b.integer("rot") is not None:
                c["rot"], touched = bool(b.integer("rot")), True
            if b.integer("iv") is not None:
                c["iv"], touched = in_range(b.integer("iv"), 5, 3600), True
            if not touched:
                raise BadBody()
            self.card_cfg = c
            return self.cards()  # Full state without an ok field.
        elif path == "/api/weather":
            w = self.weather_cfg
            city, key = clipped(b.string("city", ""), 32), clipped(b.string("key", ""), 48)
            if '"clear":true' in b.text:
                w["key_set"] = False
            elif key:
                w["key_set"] = True
            if city:
                w["city"] = city
            if not w["key_set"]:
                w.update(has_data=False, ok=False, text="", temp=0, upd="-", err="未设置密钥")
            if b.integer("interval") is not None:
                w["interval"] = max(5, min(720, b.integer("interval")))
            w["seq"] += 1
            # The firmware returns only ok, requiring a separate weather GET.
        return {"ok": True}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        self.connection.settimeout(8)

    def log_message(self, *_args):
        pass  # Base handler would log unsanitized URLs and queries.

    def send_error(self, code, message=None, explain=None):
        self.reply(code, "HTTP request rejected")

    def handle_expect_100(self):
        # Never emit a second/interim HTTP response; firmware clients do not use Expect.
        self.reply(417, "Expectation Failed")
        return False

    def reply(self, code, payload):
        is_json = isinstance(payload, (dict, list))
        data = (json.dumps(payload, ensure_ascii=False, separators=(",", ":")) if is_json else str(payload)).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json" if is_json else "text/html")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        self.wfile.write(data)

    def handle_request(self):
        path = urlsplit(self.path).path
        try:
            if self.headers.get("Transfer-Encoding"):
                self.reply(400, "Content-Length required")
                return
            size = int(self.headers.get("Content-Length", "0"))
            if size < 0:
                raise ValueError()
            cap = MAX_UPLOAD if path == "/api/files" else BODY_CAPS.get(path, 1024) - 1
            # Over-limit requests are rejected without allocating their advertised size.
            raw = self.rfile.read(size) if 0 < size <= cap else b""
            code, payload = self.server.simulator.dispatch(self.command, self.path, raw, size)
            self.reply(code, payload)
            safe_path = path if path in API_PATHS or path in {"/__test/reset", "/__test/state", "/__test/fail"} else "<unknown>"
            print(f"{self.command} {safe_path} -> {code}", flush=True)
        except (ValueError, TimeoutError):
            self.reply(400, "Bad Request")
        except (BrokenPipeError, ConnectionResetError):
            self.close_connection = True

    do_GET = handle_request
    do_POST = handle_request


def main():
    with ThreadingHTTPServer((HOST, PORT), Handler) as server:
        server.simulator = Simulator()
        server.daemon_threads = True
        print(f"ChargePro simulator: http://{HOST}:{PORT} (adb reverse tcp:8765 tcp:8765)", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
