import serial, time
LOG = r"C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v76_soak.log"
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.2)
f = open(LOG, "wb")
t0 = time.time(); end = t0 + 240; n = 0
while time.time() < end:
    if time.time() - t0 >= n * 15:
        port.write(b"pg\n"); port.flush()
        f.write(("\n>>> pg #%d at T+%.1f\n" % (n+1, time.time()-t0)).encode()); f.flush()
        n += 1
    d = port.read(8192)
    if d:
        f.write(d); f.flush()
f.close(); port.close()
print("v76 soak done: %d pg" % n)
