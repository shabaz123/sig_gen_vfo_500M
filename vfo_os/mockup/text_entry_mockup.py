#!/usr/bin/env python3
"""Standalone fixed-width text entry prototype; Pillow and Tkinter.
Keys 1–6: SW1–SW6; arrows left/right: cursor; up/down or wheel: drum.
SW1: cancel; SW2: short clear / long delete; SW3: save; SW4: character set.
SW5/SW6 at an edge scroll the visible window over a larger edit buffer.
SW5 + SW6: clear field and return to first character.
C: theme; G: grid; S: native screenshot; encoder push: no action.
"""
import math
from pathlib import Path
import tkinter as tk
from PIL import Image, ImageDraw, ImageTk
from aa_fonts import inconsolata_bold_22 as aa_main, smallwide_10 as aa_small
from aa_fonts import barlow_semicondensed_medium_15 as aa_softkey
from color_schemes import COLOR_SCHEMES

FIELD_LENGTH = 10  # 1–15 characters; 28-pixel pitch at length 10
TEXT_SHIFT_LIMIT = 9  # Extra character positions on each side.
TEXT_DEL_ACTION_PERIOD = 1000  # Milliseconds; long press fires once.
FIELD_TITLE = "MEM 123: DESCRIPTION"
INITIAL_TEXT = "GB3"
ALPHABET = " ABCDEFGHIJKLMNOPQRSTUVWXYZ"
NUMERIC = " 0123456789"
SYMBOLS = " .-/#_+*():,!?&=@"
CHARSETS = (ALPHABET, NUMERIC, SYMBOLS)
DEFAULT_SCHEME = "cyberpunk"
SCHEME_NAMES = tuple(COLOR_SCHEMES)
SOFTKEY_Y = 64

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


def scheme_colors(name):
    return {k: rgb565(*bytes.fromhex(v.lstrip("#"))) for k,v in COLOR_SCHEMES[name].items()}

def aa_width(font, text, tracking=0):
    return sum(font.GLYPHS[ord(c)][4] for c in text) + max(0,len(text)-1)*tracking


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


class TextEntry:
    def __init__(self, length=FIELD_LENGTH, initial=INITIAL_TEXT):
        if not 1 <= length <= 15:
            raise ValueError("Field length must be 1–15")
        self.length = length
        self.saved = initial.upper()[:length].ljust(length)
        if any(c not in ''.join(CHARSETS) for c in self.saved):
            raise ValueError("Unsupported initial character")
        self.reset()

    def reset(self):
        self.buffer = [' '] * TEXT_SHIFT_LIMIT + list(self.saved) + [' '] * TEXT_SHIFT_LIMIT
        self.window_start = TEXT_SHIFT_LIMIT
        self.mode = 0
        self.cursor = min(len(self.saved.rstrip()), self.length-1)

    @property
    def chars(self):
        """Visible window only; off-screen characters remain in buffer."""
        return self.buffer[self.window_start:self.window_start+self.length]

    def select_existing(self):
        c = self.chars[self.cursor]
        if c != ' ':
            self.mode = next(i for i, cs in enumerate(CHARSETS) if c in cs)

    def move(self, direction):
        target = max(0, min(self.length-1, self.cursor+direction))
        if target != self.cursor:
            self.cursor = target
            self.select_existing()
        else:
            # Moving beyond either edge pans the window, not the cursor.
            self.window_start = max(0, min(2*TEXT_SHIFT_LIMIT, self.window_start+direction))
            self.select_existing()

    def cycle(self):
        self.mode = (self.mode+1)%len(CHARSETS)
        self.buffer[self.window_start+self.cursor] = ' '  # Start each character set at space.

    def rotate(self, direction, count=1):
        cs = CHARSETS[self.mode]
        c = self.chars[self.cursor]
        i = cs.index(c) if c in cs else 0
        self.buffer[self.window_start+self.cursor] = cs[(i+direction*count)%len(cs)]

    def delete(self):
        self.buffer[self.window_start+self.cursor] = ' '

    def delete_shift(self):
        """Delete within the visible window; never pull in hidden characters."""
        pos = self.window_start+self.cursor
        end = self.window_start+self.length
        self.buffer[pos:end] = self.buffer[pos+1:end] + [' ']
        self.select_existing()

    def clear(self):
        """Clear the edit buffer, preserving the character set and saved value."""
        self.buffer = [' '] * (self.length+2*TEXT_SHIFT_LIMIT)
        self.window_start = TEXT_SHIFT_LIMIT
        self.cursor = 0

    def save(self):
        self.saved = ''.join(self.chars)
        # Keep fixed-width storage; discard hidden text after DONE.
        self.buffer = [' '] * TEXT_SHIFT_LIMIT + list(self.saved) + [' '] * TEXT_SHIFT_LIMIT
        self.window_start = TEXT_SHIFT_LIMIT
        return self.saved.rstrip()

    def cancel(self):
        self.reset()


def drum_neighbor(fb, x, y, char, fg, bg):
    # Vertically compress the original glyph coverage, retaining its width.
    # No gradient or additional shading; the same 2bpp palette is used.
    if char == ' ': return
    temp = TFTBuffer(18, 32)
    temp.clear(bg)
    draw_aa(temp, aa_main, 0, 24, char, fg, bg)
    crop = temp.image.resize((18, 14), Image.Resampling.NEAREST)
    fb.image.paste(crop, (x,y))


# Native 17x11 delete icon, sampled from the reference pixel design.
# Coverage values match the 2bpp font palette, but no font is used.
DELETE_ICON = (
    "33333333333333333",
    "30000000000000003",
    "30000310001300003",
    "30000131013100003",
    "30000013131000003",
    "30000001310000003",
    "30000013131000003",
    "30000131013100003",
    "30000310001300003",
    "30000000000000003",
    "33333333333333333",
)


def draw_delete_icon(fb, x, y, fg, bg):
    palette = [rgb565(*((b*(3-i)+f*i+1)//3
                       for f,b in zip(to_rgb(fg),to_rgb(bg))))
               for i in range(4)]
    for row, pattern in enumerate(DELETE_ICON):
        for col, coverage in enumerate(pattern):
            fb.pixel(x+col, y+row, palette[int(coverage)])


def render_entry(fb, entry, scheme=DEFAULT_SCHEME):
    c = scheme_colors(scheme)
    bg = c['background']
    fb.clear(bg)
    fb.rect(0,0,283,11,c['banner_bg'],fill=True)
    draw_aa(fb,aa_small,281-aa_width(aa_small,FIELD_TITLE),11,FIELD_TITLE,c['banner_text'],c['banner_bg'])

    pitch = min(30, 284//entry.length)
    start = (284-pitch*entry.length)//2
    for i,char in enumerate(entry.chars):
        x = start+i*pitch+(pitch-18)//2
        if i != entry.cursor:
            if char == ' ':
                fb.line(x+3,48,x+14,48,c['secondary_text'])
            else:
                draw_aa(fb,aa_main,x,44,char,c['frequency'],bg)
            continue
        # Drum overlays the status banner, as on the physical display.
        left = start+i*pitch+1
        right = start+(i+1)*pitch-2
        drum_bg = c['scale_highlight']
        fb.rect(left,0,right,61,drum_bg,fill=True)
        fb.rect(left,17,right,47,c['frequency'],fill=True)
        draw_aa(fb,aa_main,x,44,char,c['background'],c['frequency'])
        cs = CHARSETS[entry.mode]
        idx = cs.index(char) if char in cs else 0
        drum_neighbor(fb,x,1,cs[(idx-1)%len(cs)],c['secondary_text'],drum_bg)
        drum_neighbor(fb,x,48,cs[(idx+1)%len(cs)],c['secondary_text'],drum_bg)
    for i,label in enumerate(('CANCEL','', 'DONE','')):
        a,b=i*71,(i+1)*71
        fb.rect(a+1,64,b-2,75,c['button_bg'],fill=True)
        if i==1:
            draw_delete_icon(fb,a+(71-17)//2,SOFTKEY_Y,c['button_text'],c['button_bg'])
        elif i==3:
            for j,txt in enumerate(('AB','12',':/')):
                l=a+1+j*23; r=min(b-2,l+22)
                active=j==entry.mode
                bcol=c['button_indicator_bg' if active else 'button_bg']
                fcol=c['button_indicator_text' if active else 'button_text']
                fb.rect(l,64,r,75,bcol,fill=True)
                draw_aa(fb,aa_softkey,l+(r-l+1-aa_width(aa_softkey,txt))//2,75,txt,fcol,bcol)
        else:
            draw_aa(fb,aa_softkey,a+(71-aa_width(aa_softkey,label))//2,75,label,c['button_text'],c['button_bg'])

class Panel(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title('Front Panel — Text Entry Prototype')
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
        self.entry = TextEntry()
        self.scheme_name = DEFAULT_SCHEME
        self.show_pixel_grid = False
        self.tft = TFTBuffer()
        self.tft_photo = None
        self.tft_dirty = True
        self.pressed = set()
        self.delete_timer = None
        self.delete_long_fired = False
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
        render_entry(self.tft,self.entry,self.scheme_name)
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

    def press(self,name):
        if not name or name == 'ENCODER' or name in self.pressed: return
        self.pressed.add(name)
        message = f'{name} PRESSED'
        if name in ('SW1', 'SW3') and 'SW2' in self.pressed:
            if self.delete_timer is not None:
                self.after_cancel(self.delete_timer)
                self.delete_timer = None
            self.delete_long_fired = True
        if name == 'SW1': self.entry.cancel(); message = 'CANCEL — restored saved field'
        elif name == 'SW2':
            self.delete_long_fired = False
            self.delete_timer = self.after(TEXT_DEL_ACTION_PERIOD, self.long_delete)
        elif name == 'SW3': message = f'SAVED: {self.entry.save()!r}'
        elif name == 'SW4': self.entry.cycle()
        elif name in ('SW5', 'SW6'):
            if {'SW5', 'SW6'} <= self.pressed:
                self.entry.clear()
                message = 'FIELD CLEARED'
            else:
                self.entry.move(-1 if name == 'SW5' else 1)
        self.demo_tft()
        self.report(message)

    def long_delete(self):
        self.delete_timer = None
        if 'SW2' in self.pressed and not self.delete_long_fired:
            self.delete_long_fired = True
            self.entry.delete_shift()
            self.demo_tft()
            self.report('DELETE — shifted visible characters left')

    def release(self,name):
        if name in self.pressed:
            self.pressed.remove(name)
            if name == 'SW2':
                if self.delete_timer is not None:
                    self.after_cancel(self.delete_timer)
                    self.delete_timer = None
                if not self.delete_long_fired:
                    self.entry.delete()
                    self.demo_tft()
                    self.report('CHARACTER CLEARED')
                    return
            self.report(f'{name} RELEASED')

    def rotate(self,direction,count=1):
        direction = 1 if direction>0 else -1
        count = max(1,int(count))
        self.encoder_count += direction*count
        self.encoder_angle = (self.encoder_angle+direction*18*count)%360
        self.entry.rotate(direction,count)
        self.demo_tft()
        self.report(f'CHARACTER: {self.entry.chars[self.entry.cursor]!r}')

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
        if key=='c': return 'SCHEME'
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
        elif action=='SCREENSHOT':
            self.save_screenshot()
        elif action=='SCHEME':
            self.scheme_name = SCHEME_NAMES[(SCHEME_NAMES.index(self.scheme_name)+1)%len(SCHEME_NAMES)]
            self.demo_tft()
            self.report(f'COLOUR SCHEME: {self.scheme_name} (C to cycle)')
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
