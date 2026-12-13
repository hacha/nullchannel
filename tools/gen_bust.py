#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
"""NULL CHANNEL's statue (CH 03, a song that stays): a marble bust in profile, modelled here once and written as
app/bust.h. The outline is a polygon; the form a height over it (rounded from the outline in, curls over the hair,
the ear, the eye, the lips, the chin, the neck), lit from the right (the sun's side), with a little sheen and the
hollows darker. Drawn at four times the size, then brought down: each pixel's coverage (2 bits) and light (4 bits).
The firmware colours the light and tints it with the hour. Run it again after changing the model:

    python3 tools/gen_bust.py

Needs numpy, scipy and Pillow."""
import os
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

S=4; BW,BH=96,142
OUT=[(40,6),(50,4),(60,6),(68,11),(73,18),(75,24),(77,31),(79,38),(81,44),(82,47),(85,52),(88,57),(91,62),(92,64.5),
     (91,66),(88.5,67),(86,67.5),(86.3,69.5),(87.2,71.5),(87.4,72.8),(85.6,74.2),(86.6,75.6),(86.2,77.6),(83.6,80.2),
     (85,83),(86,86),(85.2,89),(82,91.5),(77,93),(72,94),(68,96),(66,99),(65,104),(65,110),(66,116),(70,122),(76,128),
     (74,125),(76,131),(75,137),(66,140),(40,141.5),(6,139.5),(7,126),(11,114),(17,104),(22,95),(24,86),(23,79),(19,73),(14,66),(10,57),(9,47),
     (11,35),(16,24),(23,15),(31,9)]
def poly_mask(pts):
    im=Image.new('L',(BW*S,BH*S),0); ImageDraw.Draw(im).polygon([(x*S,y*S) for x,y in pts],fill=255)
    return np.asarray(im)>127
m=poly_mask(OUT)
yy,xx=np.mgrid[0:BH*S,0:BW*S]/S
# hair region: above a line from the forehead's hairline back over the ear to the nape
HAIR=[(73,18),(75,26),(71,31),(64,33),(58,38),(55,45),(50,47),(44,49),(40,56),(41,65),(36,71),(29,76),(24,80),(23,79),
      (19,73),(14,66),(10,57),(9,47),(11,35),(16,24),(23,15),(31,9),(40,6),(50,4),(60,6),(68,11)]
hair=poly_mask(HAIR)&m
d=ndimage.distance_transform_edt(m)/S
h=13.0*np.tanh(d/8.0)
h=ndimage.gaussian_filter(h,1.5*S)
def bump(cx,cy,r,a,sharp=1.0):
    q=np.clip(1-((xx-cx)**2+(yy-cy)**2)/(r*r),0,1)
    return a*q**sharp
rng = np.random.default_rng(7)                   # (the curls' places: the same every time)
# curls: rows over the hair
curl=np.zeros_like(h)
ys=np.arange(6,80,4.2)
for j,y in enumerate(ys):
    for x in np.arange(6+(j%2)*2.3,80,4.6):
        xr,yr=x+rng.uniform(-.6,.6),y+rng.uniform(-.6,.6)
        ix,iy=int(xr*S),int(yr*S)
        if 0<=iy<BH*S and 0<=ix<BW*S and hair[iy,ix]:
            curl+=bump(xr,yr,2.9+rng.uniform(0,.5),1.6,0.7)
curl=ndimage.gaussian_filter(curl,0.5*S)
h+=curl*hair
def ell(cx,cy,rx,ry,a,sharp=1.0):
    q=np.clip(1-((xx-cx)/rx)**2-((yy-cy)/ry)**2,0,1)
    return a*q**sharp
def ridge(x0,y0,x1,y1,w,a):
    vx,vy=x1-x0,y1-y0; L2=vx*vx+vy*vy
    t=np.clip(((xx-x0)*vx+(yy-y0)*vy)/L2,0,1)
    dd=np.hypot(xx-(x0+t*vx),yy-(y0+t*vy))
    return a*np.clip(1-(dd/w)**2,0,1)
# the ear: its rim raised, the bowl hollow, the lobe
h+=ell(48.5,58.5,4.6,8.0,2.0)-ell(49.6,58,2.4,4.8,1.4)+ell(49.5,66,2.6,2.4,0.7)
# the eye: a socket under the brow ridge, the upper lid, the ball
h+=ridge(69,48.5,81,47.5,2.4,1.4)
h-=ell(76.5,53.2,5.0,3.2,2.2)
h+=ell(77,53.6,3.2,1.9,1.4)+ridge(73.5,51.6,80,51.8,0.9,0.5)
# the cheek and the jaw's line; the lips; the chin
h+=ell(70,66,10,8,1.8)
h+=ridge(52,70,79,91,4.0,0.2)
h+=ell(85.2,72.2,2.6,1.8,0.8)+ell(84.6,76.4,2.5,1.8,0.8)
h-=ell(82,74.3,1.4,1.0,0.8)+ell(82,80,2.4,1.4,0.7)
h+=ell(82,87,4.5,4.5,1.1)
# the nose: its wing, the nostril
h+=ell(84.5,63.5,2.8,2.4,1.0)-ell(86.6,66.2,1.4,0.9,0.7)
# the neck: in shade under the jaw; its muscle; the collarbone, the chest
h-=ell(66,99,7,4,1.4)
h+=ridge(56,80,66,116,2.6,0.8)
h+=ell(58,132,18,9,1.4)
h=ndimage.gaussian_filter(h,0.6*S)*m
gy,gx=np.gradient(h,1.0/S)
n=np.stack([-gx,-gy,np.ones_like(h)*1.0]); n/=np.linalg.norm(n,axis=0)
L=np.array([0.78,-0.45,0.45]); L/=np.linalg.norm(L)
diff=np.clip((n*L[:,None,None]).sum(0),0,1)
# specular (marble sheen)
V=np.array([0,0,1.0]); Hh=(L+V)/np.linalg.norm(L+V)
spec=np.clip((n*Hh[:,None,None]).sum(0),0,1)**28
ao=np.clip(1-0.22*np.maximum(ndimage.gaussian_filter(h,2.5*S)-h,0),0.4,1)
lit=(0.2+0.8*diff)*ao+0.35*spec
# the far side (left, away from the sun) a little darker still
lit*=0.86+0.14*np.clip(xx/80,0,1)
lit=np.clip(lit,0,1)
# down to 1x: coverage and the mean light
cov=m.reshape(BH,S,BW,S).mean((1,3))
ls=(lit*m).reshape(BH,S,BW,S).sum((1,3))/np.maximum(m.reshape(BH,S,BW,S).sum((1,3)),1)
a2=np.round(cov*3).astype(int)
l4=np.clip(np.round(ls*15),0,15).astype(int)

# the rows: where each starts and how many pixels it has (the rest is clear)
rows, data = [], []
for y in range(BH):
    xs = np.nonzero(a2[y] > 0)[0]
    if len(xs) == 0:
        rows.append((0, 0, len(data)))
        continue
    x0, x1 = int(xs[0]), int(xs[-1]) + 1
    rows.append((x0, x1 - x0, len(data)))
    data += [int(a2[y, x]) << 4 | int(l4[y, x]) for x in range(x0, x1)]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'app', 'bust.h')
with open(out, 'w') as f:
    f.write('/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 hacha */\n')
    f.write('/* made by tools/gen_bust.py: do not edit. The statue: each pixel its coverage (bits 4-5, of 3) and its light\n'
            ' * (bits 0-3, of 15); each row where it starts, how many, where in BUST_PX */\n')
    f.write('#define BUST_W %d\n#define BUST_H %d\n' % (BW, BH))
    f.write('#define BUST_NOSE_X %d\n#define BUST_NOSE_Y %d\n' % (92, 64))
    f.write('static const struct {\n    uint8_t x0, n;\n    uint16_t at;\n} BUST_ROW[BUST_H] = {\n')
    for i in range(0, BH, 6):
        f.write('    ' + ' '.join('{%d, %d, %d},' % r for r in rows[i:i + 6]) + '\n')
    f.write('};\nstatic const uint8_t BUST_PX[%d] = {\n' % len(data))
    for i in range(0, len(data), 24):
        f.write('    ' + ' '.join('0x%02x,' % b for b in data[i:i + 24]) + '\n')
    f.write('};\n')
print('app/bust.h: %d x %d, %d pixels' % (BW, BH, len(data)))
