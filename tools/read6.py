import serial, time, sys
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False; port.rts = False
time.sleep(0.2)
t0=time.time()
while time.time()-t0 < 6:
    d=port.read(8192)
    if d:
        sys.stdout.write(d.decode("utf-8","replace")); sys.stdout.flush()
port.close()
