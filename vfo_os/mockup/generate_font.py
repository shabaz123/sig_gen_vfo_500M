#!/usr/bin/env python3
"""Generate portable 2bpp C and Python fonts using Pillow."""
import argparse
import re
from pathlib import Path
from PIL import ImageFont

HEADER = '''#ifndef FONT_2BPP_H
#define FONT_2BPP_H
#include <stdint.h>
typedef struct {
    uint32_t offset;
    uint32_t codepoint;
    uint16_t width, height, advance;
    int16_t x_offset, y_offset;
} glyph_2bpp_t;
typedef struct {
    const uint8_t *bitmap;
    const glyph_2bpp_t *glyphs;
    uint32_t glyph_count;
    uint16_t ascent, descent;
} font_2bpp_t;
#endif
'''

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('font', help='TTF or OTF file')
    p.add_argument('size', type=int, help='Rasterisation size in pixels')
    p.add_argument('name', help='C identifier and Python module name')
    p.add_argument('--out', type=Path, default=Path('.'))
    p.add_argument('--range', action='append', dest='ranges', metavar='FIRST:LAST', help='Inclusive decimal or 0x hex codepoints; repeatable')
    p.add_argument('--chars', default='', help='Additional literal characters; alone replaces default ASCII')
    p.add_argument('--advance', type=int, help='Override advance for every glyph (pixels)')
    a = p.parse_args()
    if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_]*', a.name) or a.size <= 0:
        p.error('Use a positive size and a simple identifier starting with a letter')
    codes = set(map(ord, a.chars))
    for r in a.ranges or ([] if a.chars else ['32:126']):
        try:
            lo, hi = (int(x, 0) for x in r.split(':'))
            if not 0 <= lo <= hi <= 0x10ffff: raise ValueError()
        except ValueError:
            p.error('Invalid range: ' + r)
        codes.update(range(lo, hi+1))
    font = ImageFont.truetype(a.font, a.size)
    data = bytearray(); glyphs = []
    for cp in sorted(codes):
        c = chr(cp)
        mask, (x, y) = font.getmask2(c, mode='L', anchor='ls')
        w, h = mask.size
        q = [(v*3+127)//255 for v in mask]
        # Crop fully transparent edges after quantisation.
        xs = [i % w for i,v in enumerate(q) if v]
        ys = [i // w for i,v in enumerate(q) if v]
        if xs:
            l,r,t,b = min(xs),max(xs)+1,min(ys),max(ys)+1
            q = [q[j*w+i] for j in range(t,b) for i in range(l,r)]
            x += l; y += t; w,h = r-l,b-t
        else:
            q=[]; w=h=x=y=0
        advance = a.advance if a.advance is not None else int(font.getlength(c)+0.5)
        if not (0 <= advance <= 65535 and 0 <= w <= 65535 and 0 <= h <= 65535 and -32768 <= x <= 32767 and -32768 <= y <= 32767):
            p.error('Glyph metrics exceed storage limits')
        glyphs.append((len(data),cp,w,h,advance,x,y))
        for i in range(0,len(q),4):
            data.append(sum(v << (6-2*j) for j,v in enumerate(q[i:i+4])))
    ascent=max([0]+[-g[6] for g in glyphs]); descent=max([0]+[g[6]+g[3] for g in glyphs])
    a.out.mkdir(parents=True,exist_ok=True)
    (a.out/'font_2bpp.h').write_text(HEADER)
    name=a.name
    rows='\n'.join('    '+', '.join(f'0x{v:02X}' for v in data[i:i+16])+',' for i in range(0,len(data),16)) or '    0,'
    metrics='\n'.join('    {'+', '.join(map(str,g))+'},' for g in glyphs)
    (a.out/(name+'.c')).write_text(f'/* Generated from {Path(a.font).name}, {a.size}px. See source font license. */\n#include "{name}.h"\nstatic const uint8_t bitmap[] = {{\n{rows}\n}};\nstatic const glyph_2bpp_t glyphs[] = {{\n{metrics}\n}};\nconst font_2bpp_t {name} = {{bitmap, glyphs, {len(glyphs)}, {ascent}, {descent}}};\n')
    guard=name.upper()+'_H'
    (a.out/(name+'.h')).write_text(f'#ifndef {guard}\n#define {guard}\n#include "font_2bpp.h"\nextern const font_2bpp_t {name};\n#endif\n')
    hexrows='\n'.join('    "'+data[i:i+32].hex()+'"' for i in range(0,len(data),32)) or '    ""'
    py=f'''# Generated from {Path(a.font).name}, {a.size}px. See source font license.
# Glyph tuple: offset, codepoint, width, height, advance, x_offset, y_offset
# Offsets are relative to the pen position and baseline (positive Y down).
ASCENT = {ascent}
DESCENT = {descent}
BITMAP = bytes.fromhex(\n{hexrows}\n)
GLYPHS = {{\n'''+''.join(f'    {g[1]}: {g!r},\n' for g in glyphs)+'''}

def pixels(char):
    """Return rows of coverage values 0..3 for one character."""
    off, cp, w, h, advance, x, y = GLYPHS[ord(char)]
    return [[(BITMAP[off + (i >> 2)] >> (6 - 2*(i & 3))) & 3
             for i in range(row*w, (row+1)*w)] for row in range(h)]
'''
    (a.out/(name+'.py')).write_text(py)
    print(f'{name}: {len(glyphs)} glyphs, {len(data)} bitmap bytes, ascent {ascent}, descent {descent}, advances {min(g[4] for g in glyphs)}..{max(g[4] for g in glyphs)}')

if __name__ == '__main__':
    main()
