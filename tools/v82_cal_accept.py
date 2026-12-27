# tools/v82_cal_accept.py — V82 电压电流校准台架验收（HTTP + 串口两侧核对）
# 用法：python tools/v82_cal_accept.py [ip]      默认 192.168.10.129
import json
import sys
import time
import urllib.request

IP = sys.argv[1] if len(sys.argv) > 1 else "192.168.10.129"
BASE = "http://%s" % IP
results = []


def req(path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    r = urllib.request.Request(BASE + path, data=data,
                               headers={"Content-Type": "application/json"} if data else {})
    try:
        with urllib.request.urlopen(r, timeout=6) as f:
            return f.status, f.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode("utf-8", "replace")
    except Exception as e:  # noqa
        return -1, "%s: %s" % (type(e).__name__, e)


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print("%-58s %s  %s" % (name, "PASS" if ok else "FAIL", detail))


def cal():
    st, txt = req("/api/cal")
    return json.loads(txt)["cal"] if st == 200 else None


def meas():
    st, txt = req("/api/meas")
    return json.loads(txt) if st == 200 else None


print("目标设备：", BASE)
st, _ = req("/api/status")
check("设备可达 /api/status", st == 200, "HTTP %d" % st)
if st != 200:
    sys.exit(1)

# 1) 默认值
c = cal()
check("GET /api/cal 返回四路", c is not None and len(c) == 4, str(c)[:90])
check("四路默认 1000/0/1000/0", all(x == {"vg": 1000, "vo": 0, "ig": 1000, "io": 0} for x in c),
      str(c))

# 2) 单字段修改，其他不动
st, txt = req("/api/cal", {"ch": 0, "ig": 967})
c = cal()
check("POST 单字段 ig=967 被接受", st == 200 and json.loads(txt).get("ok"), txt[:60])
check("CH1 电流系数生效", c and c[0]["ig"] == 967, str(c[0]) if c else "")
check("CH1 其余字段没被动", c and c[0]["vg"] == 1000 and c[0]["vo"] == 0 and c[0]["io"] == 0,
      str(c[0]) if c else "")
check("CH2..4 完全没受影响", c and all(x == {"vg": 1000, "vo": 0, "ig": 1000, "io": 0} for x in c[1:]),
      str(c[1:]) if c else "")

# 3) 多字段一次改
st, txt = req("/api/cal", {"ch": 1, "vg": 1020, "vo": -30})
c = cal()
check("POST 多字段 vg/vo 一次改", st == 200 and c and c[1]["vg"] == 1020 and c[1]["vo"] == -30,
      str(c[1]) if c else "")

# 4) 越界与非法请求一律 400
for name, body in [("电流系数越界 2000", {"ch": 2, "ig": 2000}),
                   ("电压系数越界 499", {"ch": 2, "vg": 499}),
                   ("电压偏移越界 -6000", {"ch": 2, "vo": -6000}),
                   ("电流偏移越界 20000", {"ch": 2, "io": 20000}),
                   ("通道号越界 ch=5", {"ch": 5, "ig": 1000}),
                   ("没有 ch 字段", {"ig": 1000}),
                   ("有 ch 但没有任何字段", {"ch": 3}),
                   ("空 body", {})]:
    st, _ = req("/api/cal", body)
    check("非法请求被拒：" + name, st == 400, "HTTP %d" % st)
c = cal()
check("非法请求没有污染 CH3", c and c[3] == {"vg": 1000, "vo": 0, "ig": 1000, "io": 0},
      str(c[3]) if c else "")

# 5) 校准真的作用到读数上：电压偏移是精确加法，最适合验证
m = meas()
ch = -1
if m and m.get("ports"):
    for i in range(4):
        if m["ports"][i]["v"] > 1.0:
            ch = i
            break
check("找到一路有输出电压的通道", ch >= 0, "CH%d" % (ch + 1) if ch >= 0 else "四路都是 0V（没插负载）")
if ch >= 0:
    base_v = meas()["ports"][ch]["v"]
    req("/api/cal", {"ch": ch, "vo": -100})
    time.sleep(2.5)
    off_v = meas()["ports"][ch]["v"]
    req("/api/cal", {"ch": ch, "vo": 100})
    time.sleep(2.5)
    up_v = meas()["ports"][ch]["v"]
    req("/api/cal", {"ch": ch, "vo": 0})
    time.sleep(2.5)
    back_v = meas()["ports"][ch]["v"]
    check("电压偏移 -100mV 生效", abs((base_v - off_v) - 0.100) < 0.02,
          "%.2f -> %.2f" % (base_v, off_v))
    check("电压偏移 +100mV 生效", abs((up_v - base_v) - 0.100) < 0.02,
          "%.2f -> %.2f" % (base_v, up_v))
    check("偏移归零后读数复原", abs(back_v - base_v) < 0.02, "%.2f -> %.2f" % (base_v, back_v))

# 6) 电流系数作用（需要这一路真的有电流）
m = meas()
live = -1
if m:
    for i in range(4):
        a, c2 = m["ports"][i], m["ports"][4 + i]
        if max(a["i"], c2["i"]) > 0.30:
            live = i
            break
check("有一路电流 >0.3A 可做系数核对", live >= 0,
      "否则跳过（台架现在没带负载）" if live < 0 else "CH%d" % (live + 1))
if live >= 0:
    m0 = meas()
    i0 = max(m0["ports"][live]["i"], m0["ports"][4 + live]["i"])
    req("/api/cal", {"ch": live, "ig": 800})
    time.sleep(2.5)
    m1 = meas()
    i1 = max(m1["ports"][live]["i"], m1["ports"][4 + live]["i"])
    req("/api/cal", {"ch": live, "ig": 1000})
    time.sleep(2)
    check("电流系数 800‰ 把读数按 0.8 缩放", abs(i1 / i0 - 0.8) < 0.05,
          "%.3fA -> %.3fA（期望 %.3f）" % (i0, i1, i0 * 0.8))

# 7) 负值夹到 0（偏移给大了不该显示 -0.3A）
req("/api/cal", {"ch": 0, "io": -10000})
time.sleep(2.5)
m = meas()
check("电流偏移过大时读数夹在 0，不出现负值",
      m and all(p["i"] >= 0 for p in m["ports"]), str([p["i"] for p in m["ports"]])[:80] if m else "")
req("/api/cal", {"ch": 0, "io": 0})

# 8) 断电/复位后保持
st, _ = req("/api/cal", {"ch": 2, "vg": 1234, "ig": 567})
c_before = cal()
check("写入待保持的系数", st == 200 and c_before[2]["vg"] == 1234, str(c_before[2]))
import serial  # noqa: E402  设备复位（等价于重新上电后 NVS 恢复）

p = serial.Serial("COM26", 115200, timeout=1)
p.dtr = False
p.rts = False
time.sleep(0.2)
p.rts = True
time.sleep(0.2)
p.rts = False
p.close()
print("已复位设备，等待重新起来…")
ok = False
for _ in range(30):
    time.sleep(1)
    st, _ = req("/api/status")
    if st == 200:
        ok = True
        break
check("复位后设备重新可达", ok)
c_after = cal()
check("复位后系数保持（NVS）", c_after == c_before, "%s vs %s" % (c_after, c_before))

# 9) 恢复默认
st, _ = req("/api/cal", {"ch": 2, "vg": 1000, "ig": 1000})
st, _ = req("/api/cal", {"ch": 0, "ig": 967})
st, _ = req("/api/cal", {"ch": 1, "vg": 1020, "vo": -30})
st, _ = req("/api/cal", {"reset": 1})
c = cal()
check("reset=1 把四路全部回默认", st == 200 and c and
      all(x == {"vg": 1000, "vo": 0, "ig": 1000, "io": 0} for x in c), str(c))

# 10) 页面里确实有新面板
st, html = req("/")
check("网页含「电压电流校准」面板", st == 200 and 'data-cat="cal"' in html and "按当前读数折算" in html,
      "HTTP %d, %d 字节" % (st, len(html)))

bad = [r for r in results if not r[1]]
print("\n=== 汇总：%d 项，失败 %d 项 ===" % (len(results), len(bad)))
for n, _, d in bad:
    print("  FAIL", n, d)
sys.exit(1 if bad else 0)
