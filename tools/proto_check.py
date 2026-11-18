# tools/proto_check.py — V80 协议开关台架验证：复位设备 + 抓串口 + 可选发命令
# 用法：
#   python tools/proto_check.py            # 复位并抓 14s 启动日志
#   python tools/proto_check.py --no-reset --secs 8
#   python tools/proto_check.py --cmd pm   # 抓完日志后再发一条串口命令
import sys, time
import serial

PORT = "COM26"
BAUD = 115200
args = sys.argv[1:]
do_reset = "--no-reset" not in args
secs = 14
if "--secs" in args:
    secs = int(args[args.index("--secs") + 1])
cmd = None
if "--cmd" in args:
    cmd = args[args.index("--cmd") + 1]

p = serial.Serial(PORT, BAUD, timeout=0.2)
p.dtr = False
p.rts = False
time.sleep(0.2)
if do_reset:
    p.rts = True          # EN=低 -> 复位
    time.sleep(0.2)
    p.rts = False
    print("=== reset via RTS ===")
p.reset_input_buffer()
t0 = time.time()
buf = []
while time.time() - t0 < secs:
    d = p.read(4096)
    if d:
        s = d.decode("utf-8", "replace")
        buf.append(s)
        sys.stdout.write(s)
        sys.stdout.flush()
if cmd:
    p.write((cmd + "\n").encode())
    p.flush()
    t1 = time.time()
    while time.time() - t1 < 4:
        d = p.read(4096)
        if d:
            s = d.decode("utf-8", "replace")
            buf.append(s)
            sys.stdout.write(s)
            sys.stdout.flush()
p.dtr = False
p.rts = False
p.close()
txt = "".join(buf)
print("\n=== summary ===")
for key in ("BUILD TAG", "meas: self-test", "proto:", "Guru", "abort()",
            "panic", "underrun", "restart requested", "lvgl:", "heap_int"):
    hits = [ln for ln in txt.splitlines() if key in ln]
    if hits:
        print(f"[{key}] x{len(hits)}")
        for ln in hits[:12]:
            print("   " + ln.strip())
