# shot.py out.png : what the window shows
import sys, zlib, struct, os
D=os.path.basename(os.path.dirname(os.path.abspath(__file__))); f=open('/dev/shm/pw5-%s.ram'%D,'rb'); w,h=1236,1648; o=474<<20; n=(w*h*8+4095)&~4095
f.seek(o+n); y=struct.unpack('<I',f.read(4))[0]; f.seek(o+y*w*4); d=bytearray(f.read(w*h*4)); d[3::4]=b'\xff'*(w*h)
c=lambda t,b: struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
open(sys.argv[1],'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+c(b'IDAT',zlib.compress(b''.join(b'\0'+d[i*w*4:(i+1)*w*4] for i in range(h)),2))+c(b'IEND',b''))
