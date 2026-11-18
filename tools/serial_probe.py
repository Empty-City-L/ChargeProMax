import serial, time, sys
LOG = r"C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v71_120m_serial.log"
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.3)
port.rts = True
time.sleep(0.15)
port.rts = False
buf = bytearray()

def pump(dur):
    end = time.time() + dur
    while time.time() < end:
        d = port.read(8192)
        if d:
            buf.extend(d)
            sys.stdout.write(d.decode("utf-8", "replace"))
            sys.stdout.flush()

print("=== capture boot 22s ===")
pump(22)
for i in range(6):
    print("\n>>> SEND pg #%d" % (i+1))
    port.write(b"pg\n")
    port.flush()
    pump(4)
print("\n>>> idle 28s")
pump(28)
open(LOG, "wb").write(bytes(buf))
port.close()
print("\n=== saved %d bytes to %s ===" % (len(buf), LOG))
