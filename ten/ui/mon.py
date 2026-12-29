import socket,sys,time,os
os.chdir(os.path.dirname(os.path.abspath(__file__)))
s=socket.socket(socket.AF_UNIX); s.connect('monitor.sock'); s.settimeout(1); s.recv(999)
for c in sys.argv[1:]:
    if c.startswith('sleep'): time.sleep(float(c.split()[1])); continue
    s.sendall(c.encode()+b'\n'); time.sleep(.15)
try: print(s.recv(9999).decode(errors='replace')[-400:])
except Exception: pass
