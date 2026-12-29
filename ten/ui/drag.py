# drag.py x1 y1 x2 y2 out.png : mouse drag through QEMU's input, as the window sends it
import socket,sys,time,json
x1,y1,x2,y2=map(int,sys.argv[1:5])
s=socket.socket(socket.AF_UNIX); s.settimeout(2); s.connect('qmp2.sock'); f=s.makefile('rw')
def q(c,**a):
    f.write(json.dumps({'execute':c,'arguments':a})+'\n'); f.flush()
    while True:
        r=json.loads(f.readline())
        if 'return' in r or 'error' in r: return r
f.readline(); q('qmp_capabilities')
def mv(x,y): return [{'type':'abs','data':{'axis':'x','value':x*32767//1236}},{'type':'abs','data':{'axis':'y','value':y*32767//1648}}]
def b(d): return [{'type':'btn','data':{'button':'left','down':d}}]
print(q('input-send-event',events=mv(x1,y1))); q('input-send-event',events=b(True))
for i in range(1,16): q('input-send-event',events=mv(x1+(x2-x1)*i//15,y1+(y2-y1)*i//15)); time.sleep(.02)
q('input-send-event',events=b(False)); time.sleep(4)
print(q('screendump',filename=sys.argv[5],format='png'))
