# tools/proto_stress.py — 反复开关同一协议位，验证"写入=回读=期望"且不漂移
# 用法：python tools/proto_stress.py [轮数] [位]
import json
import sys
import urllib.request

BASE = "http://192.168.10.129"
ROUNDS = int(sys.argv[1]) if len(sys.argv) > 1 else 10
BIT = int(sys.argv[2]) if len(sys.argv) > 2 else 7


def get():
    with urllib.request.urlopen(BASE + "/api/proto", timeout=12) as r:
        return json.loads(r.read().decode())


def post(body):
    req = urllib.request.Request(
        BASE + "/api/proto",
        data=json.dumps(body).encode(),
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.loads(r.read().decode())


def expect(resp, on, tag):
    bad = []
    want = 0x3FFF if on else (0x3FFF & ~(1 << BIT))
    for i, c in enumerate(resp["ch"]):
        cfg = int(c["cfg"], 16)
        chip = int(c["chip"], 16)
        if cfg != want or chip != want or not c["ok"] or c["pend"]:
            bad.append(f"路{i+1} cfg={c['cfg']} chip={c['chip']} ok={c['ok']} "
                       f"pend={c['pend']} err={c['err']}")
    print(f"{tag}: want=0x{want:04X} " + ("OK" if not bad else "MISMATCH"))
    for b in bad:
        print("   " + b)
    return not bad


fails = 0
base = get()
print("start: " + " ".join(c["cfg"] for c in base["ch"]))
for n in range(ROUNDS):
    on = (n % 2) == 1
    r = post({"ch": -1, "bit": BIT, "on": on})
    if not r.get("ok"):
        fails += 1
        print(f"round {n}: POST not ok -> {json.dumps(r['ch'], ensure_ascii=False)}")
        continue
    if not expect(r, on, f"round {n} bit{BIT}={'on' if on else 'off'}"):
        fails += 1
    g = get()  # 独立复读一次，确认没有事后漂移
    if not expect(g, on, f"round {n} re-read"):
        fails += 1

rest = post({"ch": -1, "mask": 0x3FFF})
expect(rest, True, "restore 0x3FFF")
print(f"\n=== fails={fails} ===")
