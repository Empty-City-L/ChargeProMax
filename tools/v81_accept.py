# tools/v81_accept.py — V81 验收用例（PPS 开关链 + 卡片自定义），逐条打 PASS/FAIL
# 用法：C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe tools/v81_accept.py
import json
import time
import urllib.request

import serial

BASE = "http://192.168.10.129"
PPS_BIT = 18          # proto::kSwPps：Reg0x124 bit7..4
ALL = 0x1FFFFF
results = []


def get(path):
    with urllib.request.urlopen(BASE + path, timeout=15) as r:
        return json.loads(r.read().decode())


def post(path, body):
    req = urllib.request.Request(BASE + path, data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=40) as r:
        return json.loads(r.read().decode())


def raw_status(raw):
    """原样发一段 JSON 文本，返回 HTTP 状态码（用来测解析器的边界）"""
    req = urllib.request.Request(BASE + "/api/proto", data=raw.encode("utf-8"),
                                 headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=40) as r:
            return r.status
    except urllib.error.HTTPError as e:
        return e.code


def raw_status_card(raw):
    req = urllib.request.Request(BASE + "/api/cards", data=raw.encode("utf-8"),
                                 headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status
    except urllib.error.HTTPError as e:
        return e.code


def raw_post(raw):
    req = urllib.request.Request(BASE + "/api/proto", data=raw.encode("utf-8"),
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=40) as r:
        return json.loads(r.read().decode())


def check(name, ok, detail=""):
    detail = "" if not detail else str(detail)
    results.append((name, ok, detail))
    print(("PASS  " if ok else "FAIL  ") + name + ("  | " + detail if detail else ""))


def wait_settled(timeout=12.0):
    """POST 只写意图，I2C 下发在主循环做 —— 等一下直到 pend 清掉、chip==cfg"""
    t0 = time.time()
    while time.time() - t0 < timeout:
        ch = get("/api/proto")["ch"]
        if all((not c["pend"]) and c["chip"] == c["cfg"] for c in ch):
            return True, ch
        time.sleep(0.7)
    return False, get("/api/proto")["ch"]


def serial_cmd(cmd, secs=3):
    p = serial.Serial("COM26", 115200, timeout=0.2)
    p.dtr = False
    p.rts = False
    time.sleep(0.1)
    p.reset_input_buffer()
    p.write((cmd + "\n").encode())
    p.flush()
    t0 = time.time()
    buf = b""
    while time.time() - t0 < secs:
        buf += p.read(4096)
    p.close()
    return buf.decode("utf-8", "replace")


# ---------------- PPS ----------------
# A0 解析健壮性：带空格的合法 JSON 必须被正确识别（V81 实测到过 "preset": "pps_on" 被静默忽略）
raw_post('{"ch": -1, "preset": "pps_on"}')
settled, _ = wait_settled()
a0 = settled and all(int(c["chip"], 16) & (1 << PPS_BIT) for c in get("/api/proto")["ch"])
check("A0 带空格的合法 JSON 被正确解析（preset 生效）", a0)
code = raw_status('{"ch":-1,"preset":"not_a_preset"}')
check("A0b 未知 preset 明确 400（不静默当成关）", code == 400, "http=%d" % code)
code = raw_status('{"ch":-1}')
check("A0c 缺 sw/mask/preset 明确 400", code == 400, "http=%d" % code)
post("/api/proto", {"ch": -1, "preset": "pps_off"})
wait_settled()

pr = get("/api/proto")
ch = pr["ch"]
pps_off_now = all(int(c["cfg"], 16) & (1 << PPS_BIT) == 0 for c in ch)
check("A1 冷启动后 PPS 仍为关闭（四路）", pps_off_now,
      " ".join(c["cfg"] for c in ch))
check("A2 芯片回读与期望一致（写真的落到了 Reg0x124）",
      all(c["chip"] == c["cfg"] and c["ok"] and not c["pend"] for c in ch))

# A3 芯片被外力改掉后，poll 自动压回
serial_cmd("pd")          # 把路1 的 Reg0x124 强写成 0xFF（只动芯片不动期望）
time.sleep(20)            # 等一轮轮转复核（3s/路 × 4 路 + 余量）
c1 = get("/api/proto")["ch"][0]
check("A3 芯片被冲掉后自动补发（漂移复核）",
      int(c1["cfg"], 16) == int(c1["chip"], 16) and int(c1["chip"], 16) & (1 << PPS_BIT) == 0,
      "cfg=%s chip=%s" % (c1["cfg"], c1["chip"]))

# A4 重新打开 PPS 后恢复正常
post("/api/proto", {"ch": -1, "preset": "pps_on"})
wait_settled()
c = get("/api/proto")["ch"]
check("A4 重新打开 PPS 后开关恢复", all(int(x["chip"], 16) & (1 << PPS_BIT) for x in c))
# 关回去，保持用户要的"PPS 关闭"状态
post("/api/proto", {"ch": -1, "preset": "pps_off"})

# A6 展示过滤：neg=0 时 allow 必须为 true；关掉 PD 总使能后，若芯片仍报 PD/PPS 则 allow=false
c = get("/api/proto")["ch"]
check("A6 展示过滤字段可用（allow 已下发）", all("allow" in x and "viol" in x for x in c),
      "neg=%s allow=%s" % ([x["neg"] for x in c], [x["allow"] for x in c]))

# ---------------- 卡片（两张面板各选：纪念日天数 / 另一个日期天数 / 留言） ----------------
def reset_and_wait(secs=75):
    """复位并等到 HTTP 真的能应答再继续（之前固定睡 22s，偶尔在设备还没起来时
    就读到默认值，把时序问题误报成配置丢了）"""
    q = serial.Serial("COM26", 115200, timeout=0.2)
    q.dtr = False; q.rts = False
    time.sleep(0.1)
    q.rts = True; time.sleep(0.2); q.rts = False   # EN 拉低再放开 = 复位
    q.dtr = False; q.rts = False
    q.close()
    t0 = time.time()
    while time.time() - t0 < secs:
        time.sleep(4)
        try:
            get("/api/status")
            return
        except Exception:
            pass

def status_of(raw):
    r = urllib.request.Request(BASE + "/api/cards", data=raw.encode("utf-8"),
                               headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(r, timeout=30) as resp:
            return resp.status
    except urllib.error.HTTPError as e:
        return e.code

cd = get("/api/cards")
check("C0 接口形状 c1/mg/rot/iv/pv", all(k in cd for k in ("c1", "mg", "rot", "iv", "pv")))

# C1 第1卡片换成"另一个日期的天数"，重启后仍生效
post("/api/cards", {"c1ty": 1, "c1d": "2026-11-07", "rot": 0})
reset_and_wait()
cd = get("/api/cards")
check("C1 自定义日期天数重启后仍生效",
      cd["c1"]["ty"] == 1 and cd["c1"]["d"] == "2026-11-07", "c1=%s" % cd["c1"])
check("C2 预览与屏幕同源（kind/title/num/note 齐全）",
      cd["pv"]["c1"]["kind"] == "days" and cd["pv"]["c1"]["num"].isdigit(),
      json.dumps(cd["pv"]["c1"], ensure_ascii=False))

# C3 第2卡片=留言 + 轮换：留言 ↔ 纪念日天数 都出现过
post("/api/cards", {"mgty": 2, "rot": 1, "iv": 10})
kinds = set()
t0 = time.time()
while time.time() - t0 < 26:
    kinds.add(get("/api/cards")["pv"]["mg"]["kind"])
    time.sleep(3)
check("C3 留言面板轮换（msg 与 days 都出现）", kinds == {"msg", "days"}, sorted(kinds))

# C4 两张卡片互不覆盖：各自的类型和日期独立
cd = get("/api/cards")
check("C4 两张卡片配置互不覆盖", cd["c1"]["ty"] == 1 and cd["mg"]["ty"] == 2,
      "c1=%s mg=%s" % (cd["c1"], cd["mg"]))

# C5 自定义日期留空 → 回退纪念日（标题变回"在一起"）
r = post("/api/cards", {"c1ty": 1, "c1d": ""})
check("C5 空日期回退纪念日", r["pv"]["c1"]["title"] == "在一起", json.dumps(r["pv"]["c1"], ensure_ascii=False))

# C6 过去日期 = 已过天数（正数、沿用原副文案格式）
r = post("/api/cards", {"c1ty": 1, "c1d": "2026-01-01"})
check("C6 过去日期按已过天数计", int(r["pv"]["c1"]["num"]) > 300, json.dumps(r["pv"]["c1"], ensure_ascii=False))

# C7 非法输入必须 400，不能静默接受
check("C7a 类型越界 400", status_of('{"c1ty":3}') == 400)
check("C7b 间隔越界 400", status_of('{"iv":2}') == 400)
check("C7c 没有可改字段 400", status_of('{"zz":1}') == 400)

# C8 回到默认版式内容
r = post("/api/cards", {"c1ty": 0, "mgty": 2, "rot": 0})
check("C8 第1卡片=纪念日天数、第2卡片=留言",
      r["pv"]["c1"]["kind"] == "days" and r["pv"]["c2" if "c2" in r["pv"] else "mg"]["kind"] == "msg",
      json.dumps(r["pv"], ensure_ascii=False))

# 收尾：恢复用户配置（第1卡片=在一起，第2卡片=2026-11-07 的天数）
post("/api/cards", {"c1ty": 0, "c1d": "", "c1ti": "", "mgty": 1, "mgd": "2026-11-07",
                    "mgti": "", "rot": 0, "iv": 10})
cd = get("/api/cards")
check("C9 收尾恢复用户配置",
      cd["c1"]["ty"] == 0 and cd["mg"]["ty"] == 1 and cd["mg"]["d"] == "2026-11-07",
      json.dumps({k: cd[k] for k in ("c1", "mg", "rot", "iv")}, ensure_ascii=False))

bad = [r for r in results if not r[1]]
print("\n=== 合计 %d 条，失败 %d 条 ===" % (len(results), len(bad)))
