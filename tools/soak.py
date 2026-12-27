import serial, time, sys, os
LOG = r"C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v71_120m_soak.log"
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.3)
f = open(LOG, "wb")
t0 = time.time()
end = t0 + 330
n = 0
while time.time() < end:
    # every 20 s send one page switch
    if time.time() - t0 >= n * 20:
        port.write(b"pg\n"); port.flush()
        f.write(("\n>>> pg #%d at T+%.1f\n" % (n+1, time.time()-t0)).encode())
        f.flush()
        n += 1
    d = port.read(8192)
    if d:
        f.write(d); f.flush()
f.close()
port.close()
print("soak done, %d pg, log=%s" % (n, LOG))
