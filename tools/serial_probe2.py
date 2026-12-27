import serial, time, sys
LOG = r"C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v71_120m_idle.log"
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.3)
buf = bytearray()
t0 = time.time()

def pump(dur):
    end = time.time() + dur
    while time.time() < end:
        d = port.read(8192)
        if d:
            buf.extend(d)
            sys.stdout.write(d.decode("utf-8", "replace"))
            sys.stdout.flush()

print("=== idle 10s (no input) ===")
pump(10)
for i in range(3):
    print("\n>>> [T+%.1f] SEND single pg #%d" % (time.time()-t0, i+1))
    port.write(b"pg\n")
    port.flush()
    pump(6)
print("\n=== idle 35s ===")
pump(35)
open(LOG, "wb").write(bytes(buf))
port.close()
print("\n=== saved %d bytes ===" % len(buf))
