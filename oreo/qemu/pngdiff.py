# pngdiff.py a.png b.png: which rows and columns differ
import sys,zlib,struct
def load(p):
    d=open(p,'rb').read(); i=8; z=b''
    while i<len(d):
        n,t=struct.unpack('>I4s',d[i:i+8]); b=d[i+8:i+8+n]; i+=12+n
        if t==b'IHDR': w,h,_,c=struct.unpack('>IIBB',b[:10])
        if t==b'IDAT': z+=b
    B={0:1,2:3,6:4}[c]; r=zlib.decompress(z); s=w*B; prev=bytearray(s); out=[]
    for y in range(h):
        f=r[y*(s+1)]; l=bytearray(r[y*(s+1)+1:(y+1)*(s+1)])
        if f:
            for x in range(s):
                a=l[x-B] if x>=B else 0; u=prev[x]; c0=prev[x-B] if x>=B else 0
                if f==1:v=a
                elif f==2:v=u
                elif f==3:v=(a+u)//2
                else:
                    q=a+u-c0; v=min((abs(q-a),0,a),(abs(q-u),1,u),(abs(q-c0),2,c0))[2]
                l[x]=(l[x]+v)&255
        out.append(bytes(l)); prev=l
    return w,h,B,out
w,h,B,a=load(sys.argv[1]); b=load(sys.argv[2])[3]
rows=[y for y in range(h) if a[y]!=b[y]]
cols=[x for y in rows for x in range(w) if a[y][x*B:x*B+B]!=b[y][x*B:x*B+B]]
print('rows',(rows[0],rows[-1],len(rows)) if rows else 'same','cols',(min(cols),max(cols)) if cols else '')
