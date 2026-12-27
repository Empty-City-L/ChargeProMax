import serial, time
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False
port.rts = False
time.sleep(0.2)
port.write(b"rs\n")
port.flush()
time.sleep(1.2)
d = port.read(4096)
print(d.decode("utf-8", "replace"))
port.close()
