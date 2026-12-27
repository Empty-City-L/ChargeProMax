import serial, time, sys
LOG = r"C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v71_120m_coldboot.log"
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.3)
port.rts = True
time.sleep(0.15)
port.rts = False
buf = bytearray()
end = time.time() + 22
while time.time() < end:
    d = port.read(8192)
    if d:
        buf.extend(d)
        sys.stdout.write(d.decode("utf-8", "replace")); sys.stdout.flush()
open(LOG, "wb").write(bytes(buf))
port.close()
print("\n=== saved %d bytes ===" % len(buf))
