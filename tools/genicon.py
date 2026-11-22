import sys; sys.path.insert(0,'/home/claude/rw/tools')
from psf import load
from PIL import Image
g,m,w,h=load('/usr/share/consolefonts/Uni2-VGA16.psf.gz')
def glyph(ch): return g[m[ord(ch)]]
def make(size):
    # draw at 32x32 logical pixels then scale
    im=Image.new('RGBA',(32,32),(0,0,0,0))
    px=im.load()
    blue=(0,0,170,255); gray=(170,170,170,255); white=(255,255,255,255); yellow=(255,255,85,255); green=(0,170,0,255)
    for y in range(32):
        for x in range(32):
            px[x,y]=blue
    for x in range(32):
        for y in range(0,5): px[x,y]=gray
    # double frame
    for x in range(1,31):
        px[x,6]=white; px[x,8]=white; px[x,29]=white; px[x,31]=white
    for y in range(6,32):
        px[1,y]=white; px[3,y]=white; px[28,y]=white; px[30,y]=white
    # menu bar dots
    for x in (3,4,5,9,10,11,12,16,17,18): px[x,2]=(0,0,0,255)
    px[3,2]=(170,0,0,255); px[9,2]=(170,0,0,255); px[16,2]=(170,0,0,255)
    # 'W' glyph (8x16) in yellow, rows 2..13 compressed to fit 
    for i,ch in enumerate('Rw'):
        gl=glyph(ch)
        for r in range(16):
            for b in range(8):
                if gl[r]&(0x80>>b):
                    y=9+r; x=6+i*10+b
                    if 9<=y<29 and 4<=x<28: px[x,y]=yellow
    # cursor underline
    for x in range(24,27): px[x,25]=white
    return im.resize((size,size),Image.NEAREST)
imgs=[make(s) for s in (16,32,48,64,128,256)]
imgs[-1].save('/home/claude/rw/res/retrowrite.ico',sizes=[(16,16),(32,32),(48,48),(64,64),(128,128),(256,256)],append_images=imgs[:-1])
imgs[3].save('/home/claude/rw/res/icon64.png')
print('ok')
