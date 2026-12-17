#!/usr/bin/env python3
"""Front-panel input prototype. Python 3, standard-library Tkinter only."""
# Controls:
# Keyboard buttons 1-4: Soft buttons SW1 to SW4
# Buttons 5,6 or <> or ,. or left-right cursor keys: SW5 and SW6
# Up/down cursor keys, or mouse scroll wheel (anywhere over the application): ROTARY ENCODER
# Space or Enter, or clicking the encoder knob: SW7 (encoder push switch)
# G: toggle pixel grid (only visible if the prototype window is enlarged)
# C: change color theme
# L: toggle RX/TX line
# S: save native TFT framebuffer as tft_render.png

import math
from memory_model import MemoryBank
MEMORY_DEFAULT_SCHEME = "cyberpunk"
MENU_HOLD_MS = 1000
try:
    from aa_fonts import inconsolata_70_bold_22 as aa_narrow
except ImportError:
    aa_narrow = None
from aa_fonts import inconsolata_bold_22 as aa_main, smallwide_10 as aa_small, dejavu_sans_bold_12 as aa_units
from aa_fonts import barlow_semicondensed_medium_15 as aa_softkey
from color_schemes import COLOR_SCHEMES
from tuning_model import TuningController, ZOOM_LEVELS, BANDS, VIEW_MIN, VIEW_MAX, STEP_LABELS, FINE_STEP_HZ, mhz, MHZ
import tkinter as tk
from tkinter import font as tkfont
from PIL import Image, ImageDraw, ImageFont, ImageTk

W, H = 1080, 410
PANEL = '#17191d'
EDGE = '#343941'
BUTTON = '#363b43'
BUTTON_HOVER = '#484f59'
BUTTON_DOWN = '#688aa9'
TEXT = '#d9e0e7'
MUTED = '#99a5b0'

# Display framebuffer: logical pixels, RGB565 storage, PC rendering via Pillow.
TFT_WIDTH, TFT_HEIGHT = 284, 76


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def to_rgb(color):
    """Convert an RGB565 integer to an RGB888 tuple (quantized to 565)."""
    if isinstance(color, tuple):
        color = rgb565(*color)
    return (((color >> 11) & 31) * 255 // 31,
            ((color >> 5) & 63) * 255 // 63,
            (color & 31) * 255 // 31)


# Fonts are true pixel masks with a shared baseline. Terminus BDF files are
# loaded when present in ./fonts/ (next to this script). No glyph is resized.
# Fallback fonts are rasterized at their native size with a common baseline.
from pathlib import Path

FONT_PRESETS = {
    'tiny':  (6, 10),
    'small': (6, 12),
    'soft':  (8, 14),
    'main':  (8, 16),
    'large': (10, 18),
    'xl':    (10, 20),
}

class BitmapFont:
    def __init__(self, name, width, height):
        self.name, self.width, self.height = name, width, height
        self.glyphs = {}
        self.advance = width
        self.source = 'fallback'
        if not self._load_terminus_bdf():
            self._build_fallback()

    def _load_terminus_bdf(self):
        # BDF is a plain-text bitmap font format. Source archive from:
        # https://terminus-font.sourceforge.net/
        folder = Path(__file__).resolve().parent / 'fonts'
        if not folder.is_dir():
            return False
        candidates = []
        for path in folder.glob('*.bdf'):
            try:
                lines = path.read_text(encoding='latin-1').splitlines()
                fontbox = next(x for x in lines if x.startswith('FONTBOUNDINGBOX '))
                parts = fontbox.split()
                fw, fh = int(parts[1]), int(parts[2])
                if fw != self.width or fh != self.height:
                    continue
                glyphs = {}
                code = None
                dwidth = fw
                bbx = None
                bitmap = []
                in_bitmap = False
                for line in lines:
                    if line.startswith('STARTCHAR '):
                        code, bbx, bitmap, dwidth, in_bitmap = None, None, [], fw, False
                    elif line.startswith('ENCODING '):
                        code = int(line.split()[1])
                    elif line.startswith('DWIDTH '):
                        dwidth = int(line.split()[1])
                    elif line.startswith('BBX '):
                        bbx = tuple(map(int,line.split()[1:5]))
                    elif line == 'BITMAP':
                        in_bitmap = True
                    elif line == 'ENDCHAR':
                        if code is not None and 32 <= code <= 126 and bbx:
                            glyphs[chr(code)] = (bbx, bitmap[:], dwidth)
                        in_bitmap = False
                    elif in_bitmap:
                        bitmap.append(line.strip())
                if all(c in glyphs for c in '0123456789.MHz?'):
                    candidates.append((path, glyphs, max(0,-int(parts[4]))))
            except (ValueError, StopIteration, OSError):
                continue
        if not candidates:
            return False
        path, glyphs, descent = sorted(candidates, key=lambda item: ('bold' in item[0].name.lower(), item[0].name.lower()))[0]
        self.source = 'Terminus BDF: ' + path.name
        for char, (bbx, bitmap, adv) in glyphs.items():
            gw, gh, gx, gy = bbx
            mask = Image.new('1', (self.width, self.height), 0)
            # BDF BBX y is measured upward from baseline.
            top = self.height - descent - gy - gh
            for row, bits in enumerate(bitmap[:gh]):
                value = int(bits, 16)
                nbits = len(bits)*4
                for col in range(gw):
                    if value & (1 << (nbits-1-col)):
                        px, py = gx+col, top+row
                        if 0 <= px < self.width and 0 <= py < self.height:
                            mask.putpixel((px,py),1)
            self.glyphs[char] = (mask, adv)
        return True

    def _build_fallback(self):
        # Unlike the old version, use one baseline for ALL characters, no
        # per-character cropping and no per-character scaling.
        try:
            source = ImageFont.truetype('DejaVuSansMono.ttf', self.height)
        except OSError:
            source = ImageFont.load_default()
        ascent, descent = source.getmetrics() if hasattr(source,'getmetrics') else (self.height-2,2)
        for i in range(32,127):
            char = chr(i)
            mask = Image.new('L',(self.width,self.height),0)
            d = ImageDraw.Draw(mask)
            d.text((0, self.height - descent), char, font=source,
                   anchor='ls', fill=255)
            self.glyphs[char] = (mask.point(lambda v: 255 if v>=100 else 0,mode='1'),self.width)

    def measure(self, value):
        return sum(self.glyphs.get(c,self.glyphs['?'])[1] for c in str(value))

    def draw(self,target,x,y,value,color):
        x,y=int(x),int(y)
        for char in str(value):
            glyph,advance=self.glyphs.get(char,self.glyphs['?'])
            target.paste(to_rgb(color),(x,y),glyph)
            x+=advance
        return x

BITMAP_FONTS = {name:BitmapFont(name,*dims) for name,dims in FONT_PRESETS.items()}


# Display styling (RGB565). None means retain the normal colour/background.
HIGHLIGHT_DIGITS = True
DEFAULT_SCHEME = "cyberpunk"
SCHEME_NAMES = tuple(COLOR_SCHEMES)

def scheme_colors(name):
    return {k: rgb565(*bytes.fromhex(v.lstrip("#"))) for k,v in COLOR_SCHEMES[name].items()}

HIGHLIGHT_FOREGROUND = "inverse"
HIGHLIGHT_BACKGROUND = "inverse"
HIGHLIGHT_UNDERLINE = False
HIGHLIGHT_UNDERLINE_COLOR = "inverse"
FINE_HIGHLIGHT_DIGITS = 2  # reserved for future fine-trim mode
STATUS_TEXT = 'POW: H'
TRIM_POPUP_RECT = (126, 34, 104, 30) # x, y, width, height
MAIN_WIDTH = 256
SOFTKEY_Y = 64
STATUS_RECT = (0, 0, MAIN_WIDTH-48, 12)
POWER_INDICATOR_RADIUS = 4
MEMORY_MARKER_HEIGHT = 9
# Illustrative UK amateur memories (Hz): 2 m and 70 cm.
MEMORY_FREQUENCIES = (144_300_000, 144_800_000, 145_200_000,
                      145_500_000, 145_800_000, 432_200_000,
                      433_400_000, 433_450_000, 433_500_000, 433_550_000)
OVERVIEW_RECT = (8, 38, MAIN_WIDTH-16, 6)
RULER_RECT = (8, 47, MAIN_WIDTH-16, 13)
KNOB_LABEL = 'FREQ'
KNOB_RADIUS = 6
STEP_SHORT_LABELS = ('10M', '1M', '100k', '10k', '1k', '100')
SOFTKEY_LABELS = ('MENU', 'SPLIT', 'RIT/XIT', 'TURN OFF')

# Hand-defined 5x7 glyphs for the ruler, independent of TrueType fallback.
RULER_GLYPHS = {
 '0': (14,17,19,21,25,17,14), '1': (4,12,4,4,4,4,14),
 '2': (14,17,1,2,4,8,31), '3': (30,1,1,14,1,1,30),
 '4': (2,6,10,18,31,2,2), '5': (31,16,16,30,1,1,30),
 '6': (14,16,16,30,17,17,14), '7': (31,1,2,4,8,8,8),
 '8': (14,17,17,14,17,17,14), '9': (14,17,17,15,1,1,14),
 '.': (0,0,0,0,0,12,12), 'M': (17,27,21,21,17,17,17),
 'A': (14,17,17,31,17,17,17), 'E': (31,16,16,30,16,16,31),
 'F': (31,16,16,30,16,16,16), 'G': (14,17,16,23,17,17,14),
 'H': (17,17,17,31,17,17,17), 'I': (14,4,4,4,4,4,14),
 'N': (17,25,25,21,19,19,17), 'O': (14,17,17,17,17,17,14),
 'P': (30,17,17,30,16,16,16), 'Q': (14,17,17,17,21,18,13),
 'R': (30,17,17,30,20,18,17), 'S': (15,16,16,14,1,1,30),
 'T': (31,4,4,4,4,4,4), 'U': (17,17,17,17,17,17,14),
 'W': (17,17,17,21,21,27,17), 'Y': (17,17,10,4,4,4,4),
 'z': (0,0,31,2,4,8,31), 'k': (16,16,18,20,24,20,18), ':': (0,12,12,0,12,12,0),
 'B': (30,17,17,30,17,17,30), 'Z': (31,1,2,4,8,16,31),
 ' ': (0,0,0,0,0,0,0), '?': (14,17,1,2,4,0,4),
}

def format_frequency(hz):
    whole, fraction = divmod(hz, MHZ)
    return f'{whole}.{fraction//1000:03d} {fraction%1000:03d} MHz'

def format_edge(hz):
    khz = (hz + 500)//1000
    return f'{khz//1000}.{khz%1000:03d}M'

def highlight_indices(text, step, count=1):
    # Only exact powers of ten have an unambiguous digit position.
    if step < 1: return set()
    power = 0
    while step > 1 and step % 10 == 0:
        step //= 10
        power += 1
    digits = [i for i,c in enumerate(text) if c.isdigit()]
    if step != 1 or power >= len(digits): return set()
    end = len(digits)-power
    return set(digits[max(0,end-count):end])

def aa_width(font, text, tracking=0):
    return sum(font.GLYPHS[ord(c)][4] for c in text) + max(0,len(text)-1)*tracking


def memory_softkey_layout(group_label):
    """Choose widths from the full label, before any truncation."""
    return (0, 65, 155, 219, 284) if len(group_label) > 5 else (0, 71, 142, 213, 284)


def fit_softkey_label(label, width):
    """Keep two pixels of padding inside each side of the button."""
    if aa_width(aa_softkey, label) <= width:
        return label
    while label and aa_width(aa_softkey, label + '..') > width:
        label = label[:-1]
    return label.rstrip() + '..'


def draw_aa(fb, font, x, baseline, text, fg, bg, tracking=0):
    """Render packed 2bpp coverage with a common baseline and RGB565 palette."""
    palette = [rgb565(*( (b*(3-i)+f*i+1)//3 for f,b in zip(to_rgb(fg),to_rgb(bg))))
               for i in range(4)]
    for char in text:
        off, cp, w, h, advance, xo, yo = font.GLYPHS[ord(char)]
        for row in range(h):
            for col in range(w):
                i = row*w+col
                coverage = (font.BITMAP[off+(i>>2)] >> (6-2*(i&3))) & 3
                if coverage:
                    fb.pixel(x+xo+col, baseline+yo+row, palette[coverage])
        x += advance + tracking
    return x - tracking


def draw_frequency(fb, x, baseline, hz, step, count=1, colors=None, dim=False):
    colors = colors or scheme_colors(DEFAULT_SCHEME)
    text, units = format_frequency(hz).rsplit(" ", 1)
    indices = highlight_indices(text, step, count) if HIGHLIGHT_DIGITS and not dim else set()
    if dim:
        colors = dict(colors, frequency=rgb565(*( (f+b*2)//3 for f,b in zip(to_rgb(colors["frequency"]),to_rgb(colors["background"])) )))
    for i, char in enumerate(text):
        width = 9 if char == " " else aa_width(aa_main, char)
        fg, bg = colors["frequency"], colors["background"]
        if i in indices:
            if HIGHLIGHT_BACKGROUND is not None:
                bg = colors["frequency"] if HIGHLIGHT_BACKGROUND == "inverse" else HIGHLIGHT_BACKGROUND
                fb.rect(x,baseline-22,x+width-1,baseline,bg,fill=True)
            if HIGHLIGHT_FOREGROUND is not None: fg = colors["background"] if HIGHLIGHT_FOREGROUND == "inverse" else HIGHLIGHT_FOREGROUND
        draw_aa(fb, aa_main, x, baseline, char, fg, bg)
        if i in indices and HIGHLIGHT_UNDERLINE:
            fb.line(x,baseline,x+width-1,baseline,colors["accent"] if HIGHLIGHT_UNDERLINE_COLOR == "inverse" else HIGHLIGHT_UNDERLINE_COLOR)
        x += width
    draw_aa(fb, aa_units, x + 9, baseline, units, colors["frequency"], colors["background"])

def split_icon(fb, x, y, mode, fg, bg):
    # Supersampled outline coverage, quantized to RGB565.
    separation = 7 if mode == "linked" else 12
    centers = (x+5, x+5+separation)
    for py in range(y, y+11):
        for px in range(x, x+23):
            n = sum(any(3.5 <= math.hypot(px+(a+.5)/4-c, py+(b+.5)/4-(y+5.5)) <= 5 for c in centers)
                    for a in range(4) for b in range(4))
            if n: fb.pixel(px, py, rgb565(*((f*n+b*(16-n)+8)//16 for f,b in zip(to_rgb(fg),to_rgb(bg)))))


def delta_label(delta):
    return f"{delta/1000:+.3f} kHz" if abs(delta)<1_000_000 else f"{delta/1_000_000:+.6f} MHz"


def draw_ruler_label(fb,x,y,text,color):
    for char in text:
        for row,bits in enumerate(RULER_GLYPHS.get(char, RULER_GLYPHS['?'])):
            for col in range(5):
                if bits & (16 >> col): fb.pixel(x+col,y+row,color)
        x += 6

class TFTBuffer:
    """Native-resolution, RGB565-quantized display drawing surface.

    Methods use integer pixel coordinates. Rectangles have inclusive endpoints.
    Nothing is sent to the PC canvas until Panel.refresh_tft() is called.
    """
    def __init__(self, width=TFT_WIDTH, height=TFT_HEIGHT):
        self.width, self.height = width, height
        self.image = Image.new('RGB', (width, height), (0, 0, 0))
        self.pen = ImageDraw.Draw(self.image)

    def clear(self, color=0):
        self.pen.rectangle((0, 0, self.width - 1, self.height - 1), fill=to_rgb(color))

    def pixel(self, x, y, color):
        if 0 <= x < self.width and 0 <= y < self.height:
            self.pen.point((int(x), int(y)), fill=to_rgb(color))

    def line(self, x1, y1, x2, y2, color, width=1):
        self.pen.line((x1, y1, x2, y2), fill=to_rgb(color), width=max(1, int(width)))

    def rect(self, x1, y1, x2, y2, color, fill=False, width=1):
        self.pen.rectangle((x1, y1, x2, y2),
                           fill=to_rgb(color) if fill else None,
                           outline=None if fill else to_rgb(color),
                           width=max(1, int(width)))

    def circle(self, cx, cy, radius, color, fill=False, width=1):
        bounds=(cx-radius, cy-radius, cx+radius, cy+radius)
        self.pen.ellipse(bounds, fill=to_rgb(color) if fill else None,
                         outline=None if fill else to_rgb(color),
                         width=max(1, int(width)))

    def text(self, x, y, value, color, size=12, font_path=None, font=None):
        """Draw crisp 1-bit proportional bitmap text; font names in FONT_PRESETS."""
        if font is None:
            font = min(FONT_PRESETS, key=lambda n: abs(FONT_PRESETS[n][1] - size))
        return BITMAP_FONTS[font].draw(self.image, x, y, value, color)

    def text_width(self, value, font='small'):
        return BITMAP_FONTS[font].measure(value)


def compact_text(fb, font, text, right, baseline, fg, bg, width, height=30):
    native=aa_width(font,text)
    if not native: return
    temp=TFTBuffer(native,32); temp.clear(bg)
    draw_aa(temp,font,0,24,text,fg,bg)
    image=temp.image.resize((min(native,width),height),Image.Resampling.BOX)
    image=image.point(lambda v:v)  # Quantize blended pixels back to RGB565.
    image.putdata([to_rgb(rgb565(*pixel)) for pixel in (image.get_flattened_data() if hasattr(image, "get_flattened_data") else image.getdata())])
    fb.image.paste(image,(right-image.width,baseline-round(24*height/32)))


def draw_memory_main(fb,st,bank,c):
    r=bank.match(st)
    label=f"#{r.number:03d}" if r else "#---"
    bg=c['background']; fg=c['frequency']
    fb.rect(8,16,48,36,c['scale_border'])
    draw_aa(fb,aa_softkey,8+(41-aa_width(aa_softkey,label))//2,31,label,c['banner_text'],bg)
    if r and r.description.strip() and not st.line_tx:
        text=r.description.rstrip()
        draw_aa(fb,aa_main,250-aa_width(aa_main,text),36,text,fg,bg)
    else:
        text=format_frequency(st.effective_frequency_hz).rsplit(' ',1)[0]
        units='MHz'; ux=250-aa_width(aa_units,units)
        draw_aa(fb,aa_units,ux,36,units,fg,bg)
        compact_text(fb,aa_narrow or aa_main,text,ux-5,36,fg,bg,ux-5-54,32)


def draw_group_wheel(fb,bank,index,c,options):
    bg=c['scale_bg']; hi=c['frequency']
    fb.rect(27,2,226,63,bg,fill=True)
    fb.rect(27,2,226,63,c['accent'])
    fb.rect(33,20,220,45,hi,fill=True)
    # Crop to actual ink bounds before scaling, not the font's padded cell.
    for offset,top,height in ((-1,5,13),(0,22,22),(1,48,13)):
        pos=index+offset
        if not 0 <= pos < len(options): continue
        text=bank.label(options[pos]).rstrip()
        if not text: continue
        fg=c['background'] if offset==0 else c['secondary_text']
        bb=hi if offset==0 else bg
        native=aa_width(aa_main,text)
        temp=TFTBuffer(native+8,40); temp.clear(bb)
        draw_aa(temp,aa_main,4,27,text,fg,bb)
        from PIL import ImageChops
        bounds=ImageChops.difference(temp.image,Image.new('RGB',temp.image.size,to_rgb(bb))).getbbox()
        if bounds is None: continue
        image=temp.image.crop(bounds)
        image=image.resize((min(image.width,180),height),Image.Resampling.BOX)
        image.putdata([to_rgb(rgb565(*pixel)) for pixel in (image.get_flattened_data() if hasattr(image, "get_flattened_data") else image.getdata())])
        fb.image.paste(image,(217-image.width,top))


class Panel(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title('Front Panel — Input Prototype')
        self.geometry('1100x480')
        self.minsize(720, 350)
        self.configure(bg='#101215')
        self.canvas = tk.Canvas(self, bg='#101215', highlightthickness=0)
        self.canvas.pack(fill='both', expand=True)
        self.canvas.bind('<Configure>', lambda e: self.draw() if hasattr(self, "tft") else None)
        self.canvas.bind('<Motion>', self.motion)
        self.canvas.bind('<ButtonPress-1>', self.mouse_down)
        self.canvas.bind('<ButtonRelease-1>', self.mouse_up)
        self.bind_all('<MouseWheel>', self.wheel)
        self.bind_all('<Button-4>', lambda e: self.wheel_linux(e, 1))
        self.bind_all('<Button-5>', lambda e: self.wheel_linux(e, -1))
        self.bind_all('<KeyPress>', self.key_down)
        self.bind_all('<KeyRelease>', self.key_up)
        self.tuning = TuningController()
        self.trim_return_mode = "normal"
        self.scheme_name = DEFAULT_SCHEME
        self.memory_scheme = MEMORY_DEFAULT_SCHEME
        self.memory_view = False
        self.memory = MemoryBank()
        self.group_index = None
        self.group_options = []
        self.menu_timer = None
        self.show_pixel_grid = False
        self.font_demo_index = 0
        self.tft = TFTBuffer()
        self.tft_photo = None
        self.tft_dirty = True
        self.pressed = set()
        self.demo_tft()
        self.key_held = {}
        self.hover = None
        self.mouse_button = None
        self.encoder_angle = 0
        self.encoder_count = 0
        self.last_event = 'Ready — press a key or click a button'
        self.event_number = 0
        self.draw()

    def scale_info(self):
        cw, ch = self.canvas.winfo_width(), self.canvas.winfo_height()
        s = min(cw / W, ch / H)
        return s, (cw - W*s)/2, (ch - H*s)/2

    def logical(self, x, y):
        s, ox, oy = self.scale_info()
        return (x-ox)/s, (y-oy)/s

    def rect(self, x1,y1,x2,y2, **kw):
        s,ox,oy = self.scale_info()
        return self.canvas.create_rectangle(ox+x1*s,oy+y1*s,ox+x2*s,oy+y2*s,**kw)

    def oval(self, x1,y1,x2,y2, **kw):
        s,ox,oy = self.scale_info()
        return self.canvas.create_oval(ox+x1*s,oy+y1*s,ox+x2*s,oy+y2*s,**kw)

    def line(self, coords, **kw):
        s,ox,oy = self.scale_info()
        xy=[]
        for i, val in enumerate(coords):
            xy.append((ox if i%2==0 else oy) + val*s)
        return self.canvas.create_line(*xy,**kw)

    def text(self,x,y,txt,size=14,color=TEXT,weight='normal',**kw):
        s,ox,oy = self.scale_info()
        return self.canvas.create_text(ox+x*s,oy+y*s,text=txt,
            font=('DejaVu Sans',max(7,round(size*s)),weight),fill=color,**kw)

    def demo_tft(self):
        """Native 284x76 display with an overview and a zoomable band ruler."""
        fb = self.tft
        st = self.tuning.state
        colors = scheme_colors(self.memory_scheme if self.memory_view else self.scheme_name)
        bg = colors['background']
        white = colors['secondary_text']
        muted = colors['secondary_text']
        green = colors['tuning_marker']
        band_color = colors['scale_highlight']
        outline = colors['scale_border']
        fb.clear(bg)
        sx, sy, sw, sh = STATUS_RECT
        fb.rect(sx, sy, sx+sw-1, sy+sh-1, colors["banner_bg"], fill=True)
        status = "POW: " + st.power_level + (" LINE: TX" if st.line_tx else " LINE: RX")
        draw_aa(fb, aa_small, sx+(sw-aa_width(aa_small, status))//2,
                sy+(sh+10)//2, status, colors["banner_text"], colors["banner_bg"])
        # RF output state, independent of the configured power level.
        indicator_x = sx + sw + 8
        power_color = colors["power_status_on" if st.output_on else "power_status_off"]
        fb.circle(indicator_x, sy + sh//2, POWER_INDICATOR_RADIUS, power_color, fill=True)
        draw_aa(fb, aa_small, indicator_x + 8, sy+(sh+10)//2,
                "ON" if st.output_on else "OFF", colors["secondary_text"], bg)
        step = FINE_STEP_HZ if st.fine_mode else ZOOM_LEVELS[st.zoom_level][1]
        if self.memory_view:
            draw_memory_main(fb,st,self.memory,colors)
        else:
            draw_frequency(fb, 2, 36, st.effective_frequency_hz, 0 if st.line_tx else step,
                       count=FINE_HIGHLIGHT_DIGITS if st.fine_mode else 1, colors=colors, dim=st.trim_mode or st.split_edit)
        # Independent context-sensitive encoder area.
        fb.rect(MAIN_WIDTH, 0, fb.width-1, SOFTKEY_Y-1, bg, fill=True)
        fb.line(MAIN_WIDTH, 0, MAIN_WIDTH, SOFTKEY_Y-1, band_color)
        cx = (MAIN_WIDTH+1+fb.width)//2
        def centered_small(label, y, color=white):
            draw_ruler_label(fb, cx-(6*len(label)-1)//2, y, label, color)
        centered_small("MEM" if self.memory_view else KNOB_LABEL, 3)
        cy = 22
        fb.circle(cx, cy, KNOB_RADIUS, colors["knob_bg"], fill=True)
        angle = math.radians(getattr(self, 'encoder_angle', 0)-90)
        fb.line(cx, cy, cx+round(KNOB_RADIUS*math.cos(angle)),
                cy+round(KNOB_RADIUS*math.sin(angle)), colors["knob_marker"])
        if self.memory_view:
            centered_small("BTN:",36,muted)
            centered_small("ZOOM",47,white)
        elif st.split_edit:
            centered_small("STEP", 36, muted)
            centered_small("1Hz" if st.candidate_fine else STEP_SHORT_LABELS[st.candidate_zoom], 47, white)
        elif st.trim_mode:
            centered_small('TRIM', 36, muted)
            centered_small('100', 47, white)
            centered_small('Hz', 55, white)
        elif st.fine_mode:
            centered_small('STEP', 36, muted)
            centered_small('1Hz', 47, white)
        else:
            centered_small('STEP', 36, muted)
            centered_small(STEP_SHORT_LABELS[st.zoom_level], 47, white)

        x, y, w, h = RULER_RECT
        ox, oy, ow, oh = OVERVIEW_RECT
        for name, (rx, ry, rw, rh) in (
                ('RULER_RECT', RULER_RECT), ('OVERVIEW_RECT', OVERVIEW_RECT)):
            if not (0 <= rx < fb.width and 0 <= ry < fb.height and
                    rw >= 2 and rh >= 2 and rx + rw <= fb.width and
                    ry + rh <= fb.height):
                raise ValueError(f'{name} must fit within the TFT dimensions')

        # Overview: always the full configured view limits, irrespective of zoom.
        fb.rect(ox, oy, ox + ow - 1, oy + oh - 1, colors["scale_bg"], fill=True)
        if st.zoom_level > 0:
            left, right = self.tuning.edges
            total = VIEW_MAX - VIEW_MIN
            xa = ox + round((left - VIEW_MIN) * (ow - 1) / total)
            xb = ox + round((right - VIEW_MIN) * (ow - 1) / total)
            xa = max(ox, min(ox + ow - 1, xa))
            xb = max(ox, min(ox + ow - 1, xb))
            # A one-pixel outline is visible even for extremely narrow spans.
            fb.rect(xa, oy - 1, max(xa, xb), oy + oh,
                    outline, fill=False)

        # Miniature tuning cursor: mapped to the FULL viewing range, not
        # the zoomed ruler. Draw it at every zoom level (including level 0).
        # Keep it inside the overview strip so it does not obscure the outline.
        overview_cursor = ox + round(
            (st.frequency_hz - VIEW_MIN) * (ow - 1) / (VIEW_MAX - VIEW_MIN)
        )
        overview_cursor = max(ox, min(ox + ow - 1, overview_cursor))
        fb.line(overview_cursor, oy, overview_cursor, oy + oh - 1, green)

        # Main zoomed ruler, with unavailable regions shaded dark.
        left, right = self.tuning.edges
        fb.rect(x, y, x + w - 1, y + h - 1,
                colors["scale_bg"], fill=True)
        for lo, hi in BANDS:
            a, b = max(lo, left), min(hi, right)
            if a <= b:
                xa = x + round((a - left) * (w - 1) / st.visible_span_hz)
                xb = x + round((b - left) * (w - 1) / st.visible_span_hz)
                fb.rect(xa, y + 1, xb, y + h - 2, band_color, fill=True)
        fb.rect(x, y, x + w - 1, y + h - 1, outline)
        cursor = x + round((st.frequency_hz - left) * (w - 1) / st.visible_span_hz)
        cursor = max(x, min(x + w - 1, cursor))
        labels_y = y + (h-7)//2
        left_label, right_label = format_edge(left), format_edge(right)
        draw_ruler_label(fb,x+3,labels_y,left_label,colors["scale_text"])
        draw_ruler_label(fb,x+w-3-(6*len(right_label)-1),labels_y,right_label,colors["scale_text"])
        # Memory markers are only drawn in the main ruler.
        marker_height = min(MEMORY_MARKER_HEIGHT, h-2)
        marker_y = y + (h-marker_height)//2
        for frequency in (r.rx for r in (self.memory.eligible() if self.memory_view else self.memory.records.values())):
            if left <= frequency <= right:
                mx = x + round((frequency-left)*(w-1)/st.visible_span_hz)
                fb.line(mx, marker_y, mx, marker_y+marker_height-1, colors["memory_marker"])
        # Cursor takes priority where it crosses a label or memory marker.
        fb.line(cursor, y, cursor, y+h-1, green)
        if self.memory_view and self.group_index is not None:
            draw_group_wheel(fb,self.memory,self.group_index,colors,self.group_options)
        elif st.split_edit:
            px, py, pw, ph = 3, 14, 250, 50
            popup_bg = colors["scale_bg"]
            fb.rect(px,py,px+pw-1,py+ph-1,popup_bg,fill=True)
            fb.rect(px,py,px+pw-1,py+ph-1,colors["button_indicator_bg"])
            title = "TX SPLIT FREQ / MODE"
            draw_aa(fb,aa_softkey,px+(pw-aa_width(aa_softkey,title))//2,py+15,title,white,popup_bg)
            number = format_frequency(st.candidate_tx_hz)
            candidate_step = 1 if st.candidate_fine else ZOOM_LEVELS[st.candidate_zoom][1]
            # Compact popup frequency with the active digit highlighted.
            indices = set() if st.line_tx else highlight_indices(number,candidate_step,2 if st.candidate_fine else 1)
            xx = px+(pw-aa_width(aa_units,number))//2
            for j,ch in enumerate(number):
                ww=aa_width(aa_units,ch)
                fg,bb=colors["frequency"],popup_bg
                if j in indices:
                    fg,bb=popup_bg,fg
                    fb.rect(xx,py+18,xx+ww-1,py+31,bb,fill=True)
                draw_aa(fb,aa_units,xx,py+31,ch,fg,bb)
                xx+=ww
            if st.line_tx:
                warning = "TX ACTIVE - WAIT FOR RX"
                draw_aa(fb, aa_softkey, px+(pw-aa_width(aa_softkey,warning))//2,
                        py+46, warning, colors["tx_wait_text"], popup_bg)
            else:
                mode = st.candidate_mode.upper()
                delta = delta_label(st.candidate_tx_hz-st.frequency_hz)
                # Delta glyph drawn separately because the supplied fonts are ASCII.
                total=aa_width(aa_softkey,mode)+12+aa_width(aa_softkey,delta)
                if total>pw-4: mode="INDEP" if mode=="INDEPENDENT" else mode
                total=aa_width(aa_softkey,mode)+12+aa_width(aa_softkey,delta)
                xx=px+(pw-total)//2
                xx=draw_aa(fb,aa_softkey,xx,py+46,mode,white,popup_bg)+3
                fb.line(xx,py+45,xx+3,py+38,white); fb.line(xx+3,py+38,xx+6,py+45,white); fb.line(xx,py+45,xx+6,py+45,white)
                draw_aa(fb,aa_softkey,xx+9,py+46,delta,white,popup_bg)
        elif st.trim_mode:
            px, py, pw, ph = TRIM_POPUP_RECT
            popup_bg = colors["scale_bg"]
            fb.rect(px, py, px+pw-1, py+ph-1, popup_bg, fill=True)
            fb.rect(px, py, px+pw-1, py+ph-1, colors["button_indicator_bg"])
            title = "TX TRIM" if st.adjustment_mode == "xit" else "RX TRIM"
            draw_aa(fb, aa_small, px+(pw-aa_width(aa_small,title))//2, py+12,
                    title, colors["button_indicator_bg"], popup_bg)
            value = getattr(st, st.adjustment_mode+"_hz")
            number = f"{value:+,}".replace(",", " ")
            # Compact existing 12px font fits signed 10 000 Hz in the popup.
            label = number + " Hz"
            draw_aa(fb, aa_units, px+(pw-aa_width(aa_units,label))//2, py+26,
                    label, colors["frequency"], popup_bg)
        edges = (0, 71, 142, 213, fb.width)
        if self.memory_view:
            group = self.memory.label(self.memory.filter).rstrip() if self.memory.filter != "ALL" else "GROUP"
            if self.group_index is not None:
                group = "OK"
            edges = memory_softkey_layout(group)
        elif st.trim_mode:
            edges = (0, 71, 136, 213, fb.width)
        for i,label in enumerate(SOFTKEY_LABELS):
            if i == 3 and not st.output_on: label = "TURN ON"
            if st.trim_mode:
                label = ("MENU", "DONE", "RIT/XIT", "ZERO")[i]
            if st.split_edit:
                label = ("BACK", "OK", "FINE", "MODE")[i]
            if self.memory_view:
                label=("MENU",group,"EDIT" if self.memory.match(st) else "SAVE..","TURN OFF" if st.output_on else "TURN ON")[i]
                if self.group_index is not None and i<2: label=("CANCEL","OK")[i]
            a,b = edges[i], edges[i+1]
            if self.memory_view and i == 1:
                label = fit_softkey_label(label, b-a-7)
            active = ((i == 1 and not st.line_tx) or (i == 2 and st.candidate_fine)) if st.split_edit else False
            if self.memory_view: active = i==1 and (self.group_index is not None or self.memory.filter!="ALL")
            button_bg = colors["button_indicator_bg" if active else "button_bg"]
            button_fg = colors["button_indicator_text" if active else "button_text"]
            fb.rect(a+1,SOFTKEY_Y,b-2,fb.height-1,button_bg,fill=True)
            label_right = b
            if not self.memory_view and not st.split_edit and i == 2:
                if st.trim_mode:
                    # Two independently highlighted trim selectors, native glyphs.
                    widths = [aa_width(aa_softkey, t) + 11 for t in ("RIT", "XIT")]
                    xx = a + (b-a-sum(widths)-2)//2
                    for mode, ww in zip(("rit", "xit"), widths):
                        selected = st.adjustment_mode == mode
                        fg = colors["button_indicator_text" if selected else "button_text"]
                        bb = colors["button_indicator_bg" if selected else "button_bg"]
                        tw = aa_width(aa_softkey, mode.upper())
                        if selected:
                            fb.rect(xx, SOFTKEY_Y+1, xx+tw, fb.height-2, bb, fill=True)
                        draw_aa(fb, aa_softkey, xx, SOFTKEY_Y+11, mode.upper(), fg, bb)
                        ix = xx+tw+2
                        fb.rect(ix, SOFTKEY_Y+2, ix+7, SOFTKEY_Y+9,
                                colors["button_indicator_bg" if selected else "button_text"],
                                fill=bool(getattr(st, mode+"_hz")), width=1)
                        xx += ww+2
                    continue
                if st.rit_hz or st.xit_hz:
                    ix = b-21
                    for j, offset in enumerate((st.rit_hz, st.xit_hz)):
                        bx = ix+j*10
                        fb.rect(bx, SOFTKEY_Y+2, bx+7, SOFTKEY_Y+9,
                                button_fg, fill=bool(offset))
                    label_right = ix-1
            icon_mode = st.candidate_mode if st.split_edit else ("off" if st.trim_mode else st.split_mode)
            if not self.memory_view and i == 1 and (st.split_edit or icon_mode != "off"):
                label_right = b-25
                if icon_mode != "off":
                    split_icon(fb,b-25,SOFTKEY_Y,icon_mode,button_fg,button_bg)
            draw_aa(fb, aa_softkey, a+(label_right-a-aa_width(aa_softkey,label))//2,
                    SOFTKEY_Y+(fb.height-SOFTKEY_Y+11)//2,label,button_fg,button_bg)
        self.tft_dirty = True

    def save_screenshot(self):
        """Save the native framebuffer, without the window or grid overlay."""
        path = Path(__file__).resolve().parent / "tft_render.png"
        try:
            self.tft.image.save(path, format="PNG")
        except OSError as exc:
            self.report(f"SCREENSHOT FAILED: {exc}")
            return
        self.report("SCREENSHOT SAVED: tft_render.png (284x76)")

    def refresh_tft(self):
        """Call after changing the framebuffer to update the PC display."""
        self.tft_dirty = True
        self.draw()

    def draw_tft(self):
        """Fit the exact 284:76 image into the display opening, nearest-neighbour."""
        s, ox, oy = self.scale_info()
        self.rect(91, 49, 735, 251, fill='#0c0f13', outline='#49535d',
                  width=max(1, 5*s))
        # Keep an integer number of screen pixels per simulated TFT pixel.
        available_w = (727 - 99) * s
        available_h = (243 - 57) * s
        factor = max(1, int(min(available_w / self.tft.width,
                                available_h / self.tft.height)))
        if (self.tft_dirty or getattr(self, '_tft_factor', None) != factor
                or getattr(self, '_grid_cached', None) != self.show_pixel_grid):
            resized = self.tft.image.resize((self.tft.width*factor,
                                             self.tft.height*factor),
                                            Image.Resampling.NEAREST)
            if self.show_pixel_grid and factor >= 2:
                overlay = ImageDraw.Draw(resized)
                grid_color = (46, 58, 67)
                for gx in range(factor, resized.width, factor):
                    overlay.line((gx, 0, gx, resized.height-1), fill=grid_color)
                for gy in range(factor, resized.height, factor):
                    overlay.line((0, gy, resized.width-1, gy), fill=grid_color)
            self.tft_photo = ImageTk.PhotoImage(resized, master=self)
            self._grid_cached = self.show_pixel_grid
            self._tft_factor = factor
            self.tft_dirty = False
        cx = ox + 413*s
        cy = oy + 150*s
        self.canvas.create_image(cx, cy, image=self.tft_photo, anchor='center')

    def controls(self):
        # Display area, four soft-buttons, encoder and two auxiliary buttons.
        regions={}
        for i in range(4):
            x=111+i*154
            regions[f'SW{i+1}']=('circle',x+39,307,31)
        regions['SW5']=('circle',824,307,31)
        regions['SW6']=('circle',941,307,31)
        regions['ENCODER']=('circle',880,149,67)
        return regions

    def hit(self,x,y):
        for name,(shape,cx,cy,r) in self.controls().items():
            if (x-cx)**2+(y-cy)**2 <= r*r:
                return name
        return None

    def draw(self):
        c=self.canvas
        c.delete('all')
        s,ox,oy=self.scale_info()
        self.rect(2,2,W-2,370,fill=PANEL,outline='#525861',width=max(1,2*s))
        self.rect(91,49,735,251,fill='#0c0f13',outline='#49535d',width=max(1,5*s))
        self.draw_tft()
        self.text(880,56,'ENCODER',size=12,color=MUTED,weight='bold')
        for name,(shape,x,y,r) in self.controls().items():
            if name=='ENCODER':
                self.oval(x-r-5,y-r-5,x+r+5,y+r+5,fill='#0b0d10',outline='#4b535c',width=max(1,3*s))
                self.oval(x-r,y-r,x+r,y+r,fill=(BUTTON_DOWN if 'SW7' in self.pressed else ('#596d7f' if self.hover==name else '#343941')),outline='#69727c',width=max(1,2*s))
                self.oval(x-r+12,y-r+12,x+r-12,y+r-12,fill=('#425b70' if 'SW7' in self.pressed else '#292e35'),outline=('#c4dff3' if 'SW7' in self.pressed else '#555d66'),width=max(1,s))
                angle=math.radians(self.encoder_angle-90)
                self.line([x+math.cos(angle)*36,y+math.sin(angle)*36,
                           x+math.cos(angle)*52,y+math.sin(angle)*52],fill='#b2d6ef',width=max(2,5*s),capstyle='round')
            else:
                down=name in self.pressed
                fill=BUTTON_DOWN if down else (BUTTON_HOVER if self.hover==name else BUTTON)
                self.oval(x-r-3,y-r-3,x+r+3,y+r+3,fill='#0a0d11',outline='#20272f',width=max(1,2*s))
                self.oval(x-r,y-r,x+r,y+r,fill=fill,outline=('#c4dff3' if down else '#727a84'),width=max(1,2*s))
                if down:
                    self.oval(x-r+6,y-r+6,x+r-6,y+r-6,outline='#a7d1ef',width=max(1,s))
                self.text(x,y+51,name,size=12,color=('#d3ebff' if down else MUTED),weight='bold')
        self.text(880,244,'SWENC' if 'SW7' in self.pressed else 'PUSH: SWENC',size=11,color=('#d3ebff' if 'SW7' in self.pressed else MUTED),weight='bold')
        #  self.text(413,280,'SOFT BUTTONS',size=11,color='#7d8994')
        #  self.text(883,366,'SW5 / SW6',size=11,color='#7d8994')
        self.rect(2,379,W-2,408,fill='#252a31',outline='#3a424b')
        self.text(16,393,self.last_event,size=12,color='#cbe4f6',anchor='w')
        self.text(W-16,393,f'TFT: 284x76 @ {getattr(self, "_tft_factor", 1)}x  |  Grid: {"ON" if self.show_pixel_grid else "OFF"}  |  Encoder: {self.encoder_count:+d}',size=11,color='#a9b7c4',anchor='e')

    def report(self, message):
        self.event_number += 1
        self.last_event = f'#{self.event_number}   {message}'
        self.draw()

    def flip_view(self):
        self.menu_timer=None
        if 'SW1' not in self.pressed: return
        self.memory_view=not self.memory_view
        self.group_index=None
        self.tuning.state.adjustment_mode='normal'
        self.demo_tft()
        self.report('MEMORY VIEW' if self.memory_view else 'FREQUENCY VIEW')

    def press(self,name):
        if name and name != 'ENCODER' and name not in self.pressed:
            self.pressed.add(name)
            st = self.tuning.state
            if name=='SW1' and not st.split_edit and self.group_index is None:
                self.menu_timer=self.after(MENU_HOLD_MS,self.flip_view)
            if self.memory_view:
                message=f'{name} PRESSED'
                if self.group_index is not None:
                    if name=='SW1': self.group_index=None
                    elif name=='SW2' and not st.line_tx:
                        choice=self.group_options[self.group_index]
                        if choice=='+ NEW': message='NEW: GROUP — text entry integration pending'
                        else: self.memory.filter=choice
                        self.group_index=None
                elif name=='SW2' and not st.line_tx:
                    self.group_options=self.memory.options()
                    self.group_index=self.group_options.index(self.memory.filter) if self.memory.filter in self.group_options else 0
                elif name=='SW3' and not st.line_tx:
                    message='EDIT / SAVE — workflow pending'
                elif name=='SW4': self.tuning.toggle_output()
                elif name in ('SW5','SW6'): self.tuning.zoom(-1 if name=='SW5' else 1)
                self.demo_tft(); self.report(message); return
            if st.split_edit:
                if name == 'SW1': self.tuning.cancel_split()
                elif name == 'SW2': self.tuning.commit_split()
                elif name == 'SW3' and not st.line_tx: st.candidate_fine = not st.candidate_fine
                elif name == 'SW4': self.tuning.cycle_split()
                elif name in ('SW5','SW6'):
                    if st.candidate_fine:
                        if {'SW5','SW6'} <= self.pressed: self.tuning.reset_fine_digits()
                    else: self.tuning.zoom(-1 if name=='SW5' else 1)
            elif st.trim_mode and name == 'SW2':
                st.adjustment_mode = self.trim_return_mode
            elif st.trim_mode and name == 'SW4':
                self.tuning.adjust_trim(reset=True)
            elif name == 'SW2': self.tuning.begin_split()
            elif name in ('SW5','SW6'):
                if st.trim_mode:
                    self.tuning.adjust_trim(-100 if name == 'SW5' else 100,
                                            reset={'SW5','SW6'} <= self.pressed)
                elif not st.line_tx:
                    if st.fine_mode:
                        if {'SW5','SW6'} <= self.pressed:
                            self.tuning.reset_fine_digits()
                        elif name == 'SW5':
                            st.adjustment_mode = 'normal'
                    elif name == 'SW6' and st.zoom_level == len(ZOOM_LEVELS)-1:
                        st.adjustment_mode = 'fine'
                    else:
                        self.tuning.zoom(-1 if name=='SW5' else 1)
            elif name == 'SW3' and not st.line_tx:
                if st.trim_mode:
                    st.adjustment_mode = 'rit' if st.adjustment_mode == 'xit' else 'xit'
                else:
                    self.trim_return_mode = st.adjustment_mode
                    st.adjustment_mode = 'rit'
            elif name == 'SW4': self.tuning.toggle_output()
            if name in ('SW1','SW2','SW3','SW4','SW5','SW6'): self.demo_tft()
            self.report(f'{name} PRESSED')

    def release(self,name):
        if name=="SW1" and self.menu_timer is not None:
            self.after_cancel(self.menu_timer); self.menu_timer=None
        if name in self.pressed:
            self.pressed.remove(name)
            self.report(f'{name} RELEASED')

    def rotate(self, direction, count=1):
        direction=1 if direction>0 else -1
        count=max(1,int(count))
        self.encoder_count += direction*count
        self.encoder_angle=(self.encoder_angle+direction*18*count)%360
        if self.memory_view:
            if not self.tuning.state.line_tx:
                if self.group_index is not None:
                    self.group_index=max(0,min(len(self.group_options)-1,self.group_index+direction*count))
                else: self.memory.navigate(self.tuning,direction,count)
        elif self.tuning.state.trim_mode and not self.tuning.state.split_edit:
            held = self.pressed & {'SW5','SW6'}
            self.tuning.adjust_trim(direction*count*(100 if held else 1),
                                    reset=len(held)==2)
        else:
            self.tuning.tune(direction,count)
        self.demo_tft()
        self.report(f'ENCODER {"CLOCKWISE" if direction>0 else "ANTICLOCKWISE"}  ({count} detent{"s" if count!=1 else ""})')

    def motion(self,event):
        new=self.hit(*self.logical(event.x,event.y))
        if new != self.hover:
            self.hover=new
            self.draw()

    def mouse_down(self,event):
        name=self.hit(*self.logical(event.x,event.y))
        self.mouse_button=name
        if name=='ENCODER':
            self.press('SW7')
        else:
            self.press(name)

    def mouse_up(self,event):
        if self.mouse_button:
            action = 'SW7' if self.mouse_button=='ENCODER' else self.mouse_button
            if action not in self.key_held.values():
                self.release(action)
        self.mouse_button=None

    def wheel(self,event):
        if event.delta:
            # Windows usually reports 120 units per notch; macOS can report smaller values.
            count=max(1,round(abs(event.delta)/120))
            self.rotate(1 if event.delta>0 else -1,count)

    def wheel_linux(self,event,direction):
        self.rotate(direction)

    @staticmethod
    def key_action(event):
        key=event.keysym.lower()
        if key in ('1','2','3','4','5','6','7'):
            return 'SW'+key
        if key in ('comma','less','left'):
            return 'SW5'
        if key in ('period','greater','right'):
            return 'SW6'
        if key in ('space','return','kp_enter'): return 'SW7'
        if key=='g': return 'GRID'
        if key=='f': return 'FONT'
        if key=='c': return 'SCHEME'
        if key=='l': return 'LINE'
        if key=='s': return 'SCREENSHOT'
        if key=='up': return 'CW'
        if key=='down': return 'CCW'
        return None

    def key_down(self,event):
        key=event.keycode
        action=self.key_action(event)
        if not action or key in self.key_held:
            return
        self.key_held[key]=action
        if action=='GRID':
            self.show_pixel_grid = not self.show_pixel_grid
            self.report(f'PIXEL GRID {"ON" if self.show_pixel_grid else "OFF"}')
        elif action=='LINE':
            self.tuning.toggle_line()
            self.demo_tft()
            self.report('LINE: TX' if self.tuning.state.line_tx else 'LINE: RX')
        elif action=='SCREENSHOT':
            self.save_screenshot()
        elif action=='SCHEME':
            attr="memory_scheme" if self.memory_view else "scheme_name"
            setattr(self,attr,SCHEME_NAMES[(SCHEME_NAMES.index(getattr(self,attr))+1)%len(SCHEME_NAMES)])
            self.demo_tft()
            self.report(f'COLOUR SCHEME: {getattr(self,attr)} (C to cycle)')
        elif action=='FONT':
            self.font_demo_index += 1
            self.demo_tft()
            self.report('FONT: Inconsolata Bold 22 / Smallwide 10')
        elif action=='CW': self.rotate(1)
        elif action=='CCW': self.rotate(-1)
        else: self.press(action)

    def key_up(self,event):
        action=self.key_held.pop(event.keycode,None)
        if action and action.startswith('SW'):
            # If multiple keys map to one button, keep it pressed until both are released.
            mouse_action = 'SW7' if self.mouse_button=='ENCODER' else self.mouse_button
            if action not in self.key_held.values() and mouse_action!=action:
                self.release(action)

if __name__=='__main__':
    app=Panel()
    app.mainloop()
