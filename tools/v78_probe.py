import serial, time, sys
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr=False; port.rts=False
time.sleep(0.2)
t0=time.time()
for i in range(4):
    port.write(b"pg\n"); port.flush()
    print(">>> pg %d at T+%.2f" % (i+1, time.time()-t0))
    end=time.time()+2.5
    while time.time()<end:
        d=port.read(8192)
        if d:
            txt=d.decode("utf-8","replace")
            for ln in txt.splitlines():
                if ln.strip():
                    print("[T+%.2f] %s" % (time.time()-t0, ln))
            sys.stdout.flush()
port.close()
