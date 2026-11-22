# Generate src/vgafont.h: VGA 8x16 glyphs keyed by Unicode, from console-setup PSF fonts
import sys; sys.path.insert(0,'/home/claude/rw/tools')
from psf import load
import codecs
D='/usr/share/consolefonts/'
srcs=[load(D+'Uni2-VGA16.psf.gz'),load(D+'Uni1-VGA16.psf.gz'),load(D+'Lat15-VGA16.psf.gz'),load(D+'FullGreek-VGA16.psf.gz'),load(D+'FullCyrSlav-VGA16.psf.gz')]
cp437=[None]*256
lowmap=[0x0000,0x263A,0x263B,0x2665,0x2666,0x2663,0x2660,0x2022,0x25D8,0x25CB,0x25D9,0x2642,0x2640,0x266A,0x266B,0x263C,
        0x25BA,0x25C4,0x2195,0x203C,0x00B6,0x00A7,0x25AC,0x21A8,0x2191,0x2193,0x2192,0x2190,0x221F,0x2194,0x25B2,0x25BC]
for i in range(256):
    if i<32: cp437[i]=lowmap[i]
    elif i==127: cp437[i]=0x2302
    else: cp437[i]=ord(bytes([i]).decode('cp437'))
def rows(*s): 
    out=[]
    for r in s: out.append(int(r.replace('.','0').replace('#','1'),2))
    return bytes(out+[0]*(16-len(out)))
custom={
 0x2593: bytes([0xDD,0x77]*8),
 0x25BA: rows('........','........','........','........','#.......','###.....','#####...','#######.','#####...','###.....','#.......'),
 0x25C4: rows('........','........','........','........','......#.','....###.','..#####.','#######.','..#####.','....###.','......#.'),
 0x25B2: rows('........','........','........','........','...#....','..###...','..###...','.#####..','.#####..','#######.','#######.'),
 0x25BC: rows('........','........','........','........','#######.','#######.','.#####..','.#####..','..###...','..###...','...#....'),
 0x2195: rows('........','........','...#....','..###...','.#.#.#..','...#....','...#....','...#....','.#.#.#..','..###...','...#....'),
 0x263A: rows('........','........','.######.','#......#','#.#..#.#','#......#','#......#','#.####.#','#..##..#','#......#','.######.'),
 0x263B: rows('........','........','.######.','########','##.##.##','########','########','##....##','###..###','########','.######.'),
 0x2302: rows('........','........','........','........','...#....','..#.#...','.#...#..','#.....#.','#.....#.','#.....#.','#######.'),
 0x266A: rows('........','........','..####..','..#..#..','..####..','..#.....','..#.....','..#.....','.##.....','###.....','.#......'),
 0x266B: rows('........','........','.#######','.#.....#','.#######','.#.....#','.#.....#','.#....##','##...###','##...##.','........'),
}
glyph_of={}
for cp in set(cp437)|set().union(*[set(s[1].keys()) for s in srcs]):
    if cp in custom: glyph_of[cp]=custom[cp]; continue
    # Box drawing / block elements: FullCyrSlav has true IBM double lines (Uni2 approximates them)
    order = [srcs[4]]+srcs if 0x2500 <= cp < 0x25A0 else srcs
    for g,m,w,h in order:
        if cp in m: glyph_of[cp]=g[m[cp]]; break
glyph_of[0]=bytes(16); glyph_of[0x20]=bytes(16)
missing=[hex(c) for c in cp437 if c not in glyph_of]
print('missing cp437',missing, file=sys.stderr)
cps=sorted(c for c in glyph_of if c<0x10000)
dup=set(cp437[0xC0:0xE0])
with open('/home/claude/rw/src/vgafont.h','w') as f:
    f.write('// Generated from console-setup VGA16 fonts (IBM VGA 8x16 glyphs). Do not edit.\n#pragma once\n#include <cstdint>\n')
    f.write(f'static const int VGA_GLYPHS = {len(cps)};\n')
    f.write('static const uint16_t vga_cp[] = {'+','.join(str(c) for c in cps)+'};\n')
    f.write('static const uint8_t vga_dup9[] = {'+','.join('1' if c in dup else '0' for c in cps)+'};\n')
    f.write('static const uint8_t vga_bits[][16] = {\n')
    for c in cps: f.write('{'+','.join(str(b) for b in glyph_of[c][:16])+'},\n')
    f.write('};\n')
    f.write('static const uint16_t cp437_to_uni[256] = {'+','.join(str(c) for c in cp437)+'};\n')
print(len(cps),'glyphs', file=sys.stderr)
