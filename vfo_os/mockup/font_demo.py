
from PIL import Image

# these are in the fonts directory
from aa_fonts import inconsolata_bold_22 as large
# from aa_fonts import dejavu_sans_12 as small
#from aa_fonts import dejavu_sans_bold_12 as bold

from aa_fonts import smallwide_10 as small
from aa_fonts import dejavu_sans_12 as bold

img = Image.new("RGB", (320, 240), "black")

def draw_text(img, font, x, baseline, text,
              fg=(255, 255, 255), bg=(0, 0, 0)):

    palette = [
        tuple((b * (3-i) + f * i + 1) // 3
              for f, b in zip(fg, bg))
        for i in range(4)
    ]

    for char in text:
        glyph = font.GLYPHS.get(ord(char))

        if glyph is None:
            continue

        off, cp, w, h, advance, xo, yo = glyph

        for row in range(h):
            for col in range(w):
                i = row * w + col

                p = (font.BITMAP[off + (i >> 2)]
                     >> (6 - 2 * (i & 3))) & 3

                px = x + xo + col
                py = baseline + yo + row

                if 0 <= px < img.width and \
                   0 <= py < img.height:
                    img.putpixel((px, py), palette[p])

        x += advance

    return x

draw_text(img, bold, 10, 20, "VFO A")
draw_text(img, large, 10, 55, "144.234 300 MHz")
draw_text(img, small, 10, 85, "RIT +120 Hz")
draw_text(img, bold, 10, 110, "USB")

img.save("mockup.png")

img.resize(
    (640, 480), Image.NEAREST
).save("mockup_2x.png")
