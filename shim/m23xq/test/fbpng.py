"""Framebuffer dumps (1080x2408 BGRX) to PNG: fbpng.py OUT.png IN.fb..."""
import sys,struct,zlib
W,H=1080,2408
for src in sys.argv[1:]:
    b=open(src,'rb').read(); rows=[]
    for y in range(H):
        r=b[y*W*4:(y+1)*W*4]; o=bytearray(W*3); o[0::3]=r[2::4]; o[1::3]=r[1::4]; o[2::3]=r[0::4]; rows.append(b'\0'+bytes(o))
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(src[:-3]+'.png','wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',W,H,8,2,0,0,0))+c(b'IDAT',zlib.compress(b''.join(rows),6))+c(b'IEND',b''))
