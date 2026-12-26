"""Phone ADT with UFS -> QEMU twin (GIC, timer interrupt and UFS address swapped). mkufsadt.py PHONE.adt QEMU.adt OUT"""
import sys,struct; sys.path.insert(0,'tools'); import adt
r,q=[adt.parse(open(f,'rb').read())[0] for f in sys.argv[1:3]]
f=lambda n,*p: n if not p else f(next(c for c in n.children if c.name==p[0]),*p[1:])
g,g2=f(r,'arm-io','gic'),f(q,'arm-io','gic')
for i,p in enumerate(g.props):
    if p[0] in('reg','virtual-timer-intid'): g.props[i]=next(x for x in g2.props if x[0]==p[0])
u=f(r,'sweet-ufs')
for i,p in enumerate(u.props):
    if p[0]=='reg': u.props[i]=('reg',p[1],struct.pack('<2Q',0x10000000,0x3000))
open(sys.argv[3],'wb').write(adt.serialize(r))
