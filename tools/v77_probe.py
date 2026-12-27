import serial, time, sys, urllib.request, json
def post(ms):
    req=urllib.request.Request("http://192.168.10.129/api/refresh", data=json.dumps({"ms":ms}).encode(), headers={"Content-Type":"application/json"})
    return urllib.request.urlopen(req, timeout=8).read().decode()
print("set500:", post(500))
port = serial.Serial("COM26", 115200, timeout=0.1)
port.dtr = False; port.rts = False
time.sleep(0.2)
t0=time.time()
for i in range(3):
    port.write(b"pg\n"); port.flush()
    print(">>> pg", i+1, "at", round(time.time()-t0,2))
    end=time.time()+3
    while time.time()<end:
        d=port.read(8192)
        if d: sys.stdout.write(d.decode("utf-8","replace")); sys.stdout.flush()
print("set1000:", post(1000))
port.close()
