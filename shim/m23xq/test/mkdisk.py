"""Test disk: GPT with 4 KiB sectors, recovery = the real backup, userdata = marker data. mkdisk.py RECOVERY OUT"""
import sys,struct
r=open(sys.argv[1],'rb').read(); n=len(r)//4096; total=65536; b=bytearray(total*4096)
parts=[('boot',64,1024),('recovery',2048,n),('super',2048+n,4096),('userdata',2048+n+4096,16384)]
b[4096:4096+92]=struct.pack('<8sIIIIQQQQ16sQIII',b'EFI PART',0x10000,92,0,0,1,total-1,6,total-6,b'\1'*16,2,64,128,0)
for i,(name,f,c) in enumerate(parts):
    b[8192+i*128:8192+i*128+128]=struct.pack('<16s16sQQQ72s',b'\2'*16,bytes([i+1])*16,f,f+c-1,0,name.encode('utf-16le'))
b[2048*4096:(2048+n)*4096]=r; u=parts[3][1]*4096; b[u:u+16384*4096]=b'USERDATA-MARKER!'*(16384*256)
open(sys.argv[2],'wb').write(b)
