import socket,sys,time
s=socket.socket(socket.AF_UNIX); s.settimeout(3); s.connect('monitor.sock'); time.sleep(.3); print(s.recv(999)[:60])
s.sendall(('screendump %s -f png\n'%sys.argv[1]).encode()); time.sleep(3)
s.sendall(b'info mice\n'); time.sleep(.5); print(s.recv(9999).decode(errors='replace')[-300:])
