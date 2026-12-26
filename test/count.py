#!/usr/bin/env python3
"""Counts the instructions bin/dabbench needs on the unit's processor for a recording: count.py <unicorn python folder> <file.iq> <station id> [dabsound]
Runs the program itself in Unicorn with the few C library calls answered here. Instructions, not cycles: caches and stalls are not in it."""
import struct,sys,collections,math
sys.path.insert(0,sys.argv[1])
from unicorn import *; from unicorn.arm_const import *
import os
elf=open(os.path.join(os.path.dirname(__file__),'../bin/'+(sys.argv[4] if len(sys.argv)>4 else 'dabbench')),'rb').read(); iq=open(sys.argv[2],'rb')
u=Uc(UC_ARCH_ARM,UC_MODE_ARM); u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A9)
e,ph=struct.unpack_from('<II',elf,24); n=struct.unpack_from('<H',elf,44)[0]; dyn=None; seg=[]
for i in range(n):
    t,o,v,_,f,m,_,_=struct.unpack_from('<8I',elf,ph+32*i)
    if t==1: a=v&~0xfff; z=((v+m+0xfff)&~0xfff)-a; seg.append((a,z,v,o,f))
    if t==2: dyn=(o,f)
lo=min(s[0] for s in seg); hi=max(s[0]+s[1] for s in seg); u.mem_map(lo,hi-lo)
for a,z,v,o,f in seg: u.mem_write(v,elf[o:o+f])
u.mem_map(0x50000000,0x1000000); heap=[0x50000000]; u.mem_map(0x70000000,0x100000); u.mem_map(0x60000000,0x1000)
D=dict(struct.unpack_from('<II',elf,dyn[0]+8*i) for i in range(dyn[1]//8)); rd=lambda a,k: bytes(u.mem_read(a,k)); cs=lambda a: rd(a,300).split(b'\0')[0]
names=[]
for tab,size in ((D.get(23,0),D.get(2,0)),(D.get(17,0),D.get(18,0))):
    for i in range(size//8):
        off,info=struct.unpack('<II',rd(tab+8*i,8)); nm,val,sz=struct.unpack('<III',rd(D[6]+16*(info>>8),12)); u.mem_write(off,struct.pack('<I',0x60000000+4*len(names))); names.append(cs(D[5]+nm).decode())
u.mem_write(0x60000000,b'\x1e\xff\x2f\xe1'*1024); R=[UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3]
cnt=collections.Counter(); lib=collections.Counter(); total=0
def block(u,a,size,_):
    global total
    if a>=0x60000000 and a<0x60001000:
        f=names[(a-0x60000000)//4]; r=[u.reg_read(x) for x in R]; ret=0
        if f=='read': b=iq.read(r[2]); u.mem_write(r[1],b); ret=len(b)
        elif f in('memcpy','memmove'): u.mem_write(r[0],rd(r[1],r[2])); ret=r[0]; lib[f]+=r[2]
        elif f=='memset': u.mem_write(r[0],bytes([r[1]&255])*r[2]); ret=r[0]; lib[f]+=r[2]
        elif f=='strtoul': ret=int(cs(r[0]),16)
        elif f=='atoi': ret=int(cs(r[0]))
        elif f=='open': ret=3
        elif f in('printf','clock','close'):
            if f=='printf' and b'frames %u' in cs(r[0]): sp=u.reg_read(UC_ARM_REG_SP); print('frames %d, FIB %d good %d bad, audio frames %d, sum %08x'%tuple(r[1:]+list(struct.unpack('<II',rd(sp,8)))))
        elif f in('__aeabi_uidiv','__aeabi_uidivmod'):
            ret=r[0]//r[1]; u.reg_write(R[1],r[0]%r[1]); total+=30
        elif f in('__aeabi_idiv','__aeabi_idivmod'):
            g=lambda x: x-(1<<32) if x>>31 else x
            ret=int(g(r[0])/g(r[1])); u.reg_write(R[1],(g(r[0])-ret*g(r[1]))&0xffffffff); ret&=0xffffffff; total+=30
        elif f=='__aeabi_uldivmod':
            x,y=r[0]|r[1]<<32,r[2]|r[3]<<32; q,m=divmod(x,y); ret=q&0xffffffff; u.reg_write(R[1],q>>32); u.reg_write(R[2],m&0xffffffff); u.reg_write(R[3],m>>32); total+=60
        elif f=='abs': ret=abs(r[0]-(1<<32) if r[0]>>31 else r[0])
        elif f in('malloc','calloc'): z=r[0]*(r[1] if f=='calloc' else 1); ret=heap[0]; heap[0]+=(z+15)&~15
        elif f=='free': pass
        elif f=='memcmp': x,y=rd(r[0],r[2]),rd(r[1],r[2]); ret=(x>y)-(x<y)&0xffffffff
        elif hasattr(math,f):
            v=struct.unpack('<2d',struct.pack('<4I',*r)); lo,hi=struct.unpack('<2I',struct.pack('<d',float(getattr(math,f)(*v[:2 if f=='pow' else 1])))); u.reg_write(R[1],hi); ret=lo; total+=150; lib['maths']+=0
        elif f=='exit': u.emu_stop()
        else: sys.exit('call '+f)
        u.reg_write(R[0],ret); return
    total+=size//4; cnt[a>>4]+=size//4
fp=u.reg_read(UC_ARM_REG_C1_C0_2); u.reg_write(UC_ARM_REG_C1_C0_2,fp|0xf<<20); u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
sp=0x700f0000; u.mem_write(sp+256,b'x\0'+b'f\0'+sys.argv[3].encode()+b'\0'); u.mem_write(sp,struct.pack('<5I',3,sp+256,sp+258,sp+260,0)); u.reg_write(UC_ARM_REG_SP,sp)
u.hook_add(UC_HOOK_BLOCK,block); u.emu_start(e,0xffffffff)
sec=os.path.getsize(sys.argv[2])/4096000; copy=sum(lib.values())/4   # bytes copied by the library, one instruction for four bytes
print('%.0f million instructions + %.0f for copying, for %.2f s of radio = %.0f million a second'%(total/1e6,copy/1e6,sec,(total+copy)/1e6/sec))
