# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The core begun at a moment of ours: moment.py SNAP MEMORY. SNAP is what mare-zn-explore writes with --moment PC:CLOCK:FILE:
our RAM, scratchpad and registers before the first instruction at PC from that clock on. MEMORY (memory.py's) is changed: that RAM is put in it, and in
the BIOS's place a small program that puts the rest back and goes to PC. Not put back: the caches, the sound unit, the GPU and its
memory, the timers and the serial port."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
m = bytearray(open(sys.argv[2], 'rb').read())
R=4<<20; scr=d[R:R+1024]; w=struct.unpack('<%dI'%((len(d)-R-1024)//4),d[R+1024:])
regs=w[:32]; hi,lo,sr,cause,pc,cc=w[32:38]; mc=w[38:47]; r60,ist,imask,a0,a4,f0,f4,gst=w[47:]
m[0:R]=d[:R]
B=0x400000; bios=m[B:B+0x80000]
# room for the stub
for fill in (0,0xFF):
    k=bios.find(bytes([fill])*0x1800,0x1000)
    if k>0: break
k=(k+0x40)&~15; assert k>0
code=[]
def li(r,v): code.extend([0x3C000000|r<<16|(v>>16)&0xFFFF,0x34000000|r<<21|r<<16|v&0xFFFF])
def sw(a,v): li(8,a); li(9,v); code.append(0xAD090000)
code+=[0x40806000]
sw(0xFFFE0130,cc)
for i,v in enumerate(mc): sw(0x1F801000+4*i,v)
sw(0x1F801060,r60)
sw(0x1F801814,0); sw(0x1F801814,0x04000002)
sw(0x1F8010F0,f0); sw(0x1F8010F4,f4&0xFFFFFF); sw(0x1F801070,0); 
tab=0xBFC00000+k+0x1000
li(8,tab); li(9,0x1F800000); li(10,tab+1024)
L=len(code)
code+=[0x8D0B0000,0x25080004,0xAD2B0000,0]
code+=[0x1500FFFF&0xFFFF0000|0,0] # placeholder
code[-2]=0x14000000|8<<21|10<<16|((L-(len(code)-1))&0xFFFF); code[-1]=0x25290004
sw(0x1F8010A0,a0); sw(0x1F8010A4,a4)
li(8,hi); code+=[8<<21|0x11]; li(8,lo); code+=[8<<21|0x13]
sw(0x1F801070,0); sw(0x1F801074,imask)
li(8,sr); code+=[0x40886000,0,0]
for r in range(1,32):
    if r!=26: li(r,regs[r])
li(26,pc); code+=[26<<21|8,0]
c=struct.pack('<%dI'%len(code),*code); assert len(c)<0x1000
m[B+k:B+k+len(c)]=c; m[B+k+0x1000:B+k+0x1000+1024]=scr
t=0xBFC00000+k
j=[0x3C1A0000|t>>16,0x375A0000|t&0xFFFF,26<<21|8,0]
m[B:B+16]=struct.pack('<4I',*j)
open(sys.argv[2], 'wb').write(m)
