#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""How late the board shows Virtua Fighter 2's polygons against its backdrop (docs/MODEL2.md, "From the finished list to the screen").
For each picture of a capture of the show: which frame of ours has the same stage, then which has the same backdrop, by likeness where only
that is seen. 0: as ours is, in step. With "once" given to layers.cpp (Draw at once), backdrop less stage is 1 if a list is on the screen in the frame after it is finished, 3 if it is two frames later. Needs
numpy and ffmpeg, a capture of 1280 x 720 at 59.94 a second, and layers.cpp's file of ours. The video is not kept here.
  backdrop.py VIDEO OURS.raw FIRST FROM SECONDS LATER W:H:X:Y RATE OUT.pkl     (FIRST: our frame the file starts at; LATER as in beside.py)
Look at the W:H:X:Y it settles on: in one capture it must come out the same each time, or start it nearer."""
import subprocess
import sys

import numpy as np

vid,raw,first,t0,dur,later=sys.argv[1],sys.argv[2],int(sys.argv[3]),float(sys.argv[4]),float(sys.argv[5]),float(sys.argv[6])
crop=[float(x) for x in sys.argv[7].split(':')]; rate=float(sys.argv[8]) if len(sys.argv)>8 else 16e6/656/424
W,H=496,384
O=np.memmap(raw,np.uint8,'r').reshape(-1,3,H,W)
r=subprocess.run(['ffmpeg','-v','error','-ss',str(t0),'-t',str(dur),'-i',vid,'-pix_fmt','gray','-f','rawvideo','-'],capture_output=True).stdout
fps=60000/1001; V=np.frombuffer(r,np.uint8).reshape(-1,720,1280)
def warp(f,c):
    w,h,x,y=c; xs=x+(np.arange(W)+.5)*w/W-.5; ys=y+(np.arange(H)+.5)*h/H-.5
    f=f.astype(np.float32); 
    # (a little blur first: two capture pixels to one of ours)
    f=(f+np.roll(f,1,1)+np.roll(f,-1,1))/3
    x0=np.clip(xs.astype(int),0,1278); y0=np.clip(ys.astype(int),0,718); fx=(xs-x0).astype(np.float32); fy=(ys-y0).astype(np.float32)[:,None]
    a=f[y0]; b=f[y0+1]; a=a[:,x0]*(1-fx)+a[:,x0+1]*fx; b=b[:,x0]*(1-fx)+b[:,x0+1]*fx
    return a*(1-fy)+b*fy
def hp(f): # (slow brightness out: a box of 17 taken off)
    f=np.asarray(f,np.float32); k=8
    def box(g,ax):
        c=np.cumsum(np.pad(g,[(k+1,k) if i==ax else (0,0) for i in (0,1)],mode='edge'),ax)
        return (np.take(c,range(2*k+1,c.shape[ax]),ax)-np.take(c,range(0,c.shape[ax]-2*k-1),ax))/(2*k+1)
    return f-box(box(f,0),1)
def cor(a,b,m):
    a,b=a[m],b[m]; a=a-a.mean(); b=b-b.mean(); return float((a*b).sum()/np.sqrt((a*a).sum()*(b*b).sum()+1e-3))
def shrink(m,k=2):
    o=m.copy()
    for d in range(1,k+1):
        for ax in (0,1): o&=np.roll(m,d,ax)&np.roll(m,-d,ax)
    o[:4]=o[-4:]=False;o[:,:4]=o[:,-4:]=False; return o
text=np.ones((H,W),bool); text[285:]=False; text[:44]=False  # (the lines of text, and the bars)
from functools import lru_cache
@lru_cache(400)
def ours(i): 
    s,b,f=O[i]; return hp(np.where(f>0,f,np.where(s>0,s,b))),hp(b),shrink((s>0)&(f==0))&text,shrink((s==0)&(f==0))&text
def solid(i,v): 
    o=ours(i); return cor(o[0],v,o[2])
def near(j): return int(round((t0+j/fps)*rate-later))-first
def bests(v,c,span=8):
    ii=[i for i in range(c-span,c+span+1) if 0<=i<len(O)]; q=[solid(i,v) for i in ii]; return ii[int(np.argmax(q))],max(q),q
# the capture's frame against ours: fitted on a few pictures by the stage alone
if __name__=='__main__':
    probe=[int(len(V)*k) for k in (.1,.3,.5,.7,.9)]
    def score(c): return np.mean([bests(hp(warp(V[j],c)),near(j)+shift)[1] for j in probe])
    shift=0; best=score(crop); step=4.
    while step>=.5:
        moved=False
        for k in range(4):
            for d in (step,-step):
                c=list(crop); c[k]+=d; s=score(c)
                if s>best+1e-5: best,crop,moved=s,c,True
        if not moved: step/=2
    print('crop',crop,'stage alike %.3f'%best)
    out=[]
    for j in range(len(V)):
        v=hp(warp(V[j],crop)); s,q,row=bests(v,near(j))
        if q<.5: out.append((j,s,q,None)); continue
        rest=[cor(ours(k)[1],v,ours(s)[3]) if 0<=k<len(O) else -1 for k in range(s-4,s+9)] if ours(s)[3].sum()>8000 else None
        out.append((j,s,q,rest))
    import pickle; pickle.dump((crop,first,t0,out),open(sys.argv[9],'wb'))
    good=[(j,s,q,r) for j,s,q,r in out if r and max(r)>.5]
    print(len(out),'pictures,',len(good),'with enough backdrop')
    from collections import Counter
    print('backdrop frame less stage frame, picture by picture:',sorted(Counter(int(np.argmax(r))-4 for *_,r in good).items()))
    m=np.mean([r for *_,r in good],0); print('likeness at -4..+8:',' '.join('%.3f'%x for x in m))
    n, still = Counter(), 0
    for *_, r in good:
        k = int(np.argmax(r))
        if r[k] - max(r[i] for i in range(13) if abs(i - k) == 3) < .08:
            still += 1  # (the camera stands: any frame fits)
        else:
            n[k - 4] += 1
    print('with the camera moving:', dict(sorted(n.items())), '| standing:', still)
