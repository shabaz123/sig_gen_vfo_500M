"""Encoder-selectable menu artwork prototype, 284 x 76 RGB565.
No menu actions yet. C/G/S retain the panel's theme/grid/screenshot controls.
Artwork is vector geometry sampled at 8x, then reduced to four coverage
levels. Three opaque shades per icon are derived from the current theme.
The native bitmap fonts used for the status and softkeys are never rescaled.
"""
import math
from functools import lru_cache
from pathlib import Path
from PIL import Image, ImageDraw
from freq_view_mem_view_mockup import (Panel, TFTBuffer, scheme_colors,
    rgb565, to_rgb, draw_aa, aa_width, aa_softkey)
from aa_fonts import smallwide_10 as status_font

S = 8
# x, y, width, height; all coordinates are native TFT pixels.
ICONS = {
    'G+': (7,17,24,19), 'G-': (36,17,24,19),
    'M++': (66,17,45,19), 'M+': (7,39,26,19),
    'M-': (36,39,26,19), 'copy': (68,39,19,19),
    'edit': (94,39,19,19), 'mixer': (117,22,30,32),
    'palette': (151,22,32,32), 'spectrum': (187,22,32,32),
    'settings': (223,22,30,32),
}

# Clockwise order starts at M+, then follows the requested menu sequence.
MENU_ORDER = ('M+', 'G+', 'M-', 'G-', 'M++', 'copy', 'edit',
              'mixer', 'palette', 'spectrum', 'settings')
TITLES = {
    'G+': 'GROUP: CREATE', 'G-': 'GROUP: DELETE',
    'M+': 'MEMORY: CREATE ENTRY', 'M-': 'MEMORY: DELETE',
    'M++': 'MEMORY: CREATE MULTIPLE', 'copy': 'MEMORY: COPY',
    'edit': 'MEMORY: EDIT', 'mixer': 'IF PROFILE MANAGER',
    'palette': 'COLOUR SCHEME EDITOR', 'spectrum': 'SPECTRUM VIEW',
    'settings': 'SETTINGS',
}

def next_selection(selected, direction, count=1):
    return MENU_ORDER[max(0, min(len(MENU_ORDER)-1,
                      MENU_ORDER.index(selected)+direction*count))]

def focus_outline(fb, name, c):
    x,y,w,h = ICONS[name]
    l,t,r,b = x-2,y-2,x+w+1,y+h+1
    color = c['scale_border']
    # Large icons have open sides, as in the reference mixer outline.
    # Draw before artwork, and never over another icon's bounding box.
    for yy in range(t,b+1):
        for xx in range(l,r+1):
            if not (xx in (l,r) or yy in (t,b)): continue
            if name in ('mixer','palette','spectrum','settings') and yy not in (t,b) and t+7 < yy < b-7: continue
            if any(n != name and X <= xx < X+W and Y <= yy < Y+H
                   for n,(X,Y,W,H) in ICONS.items()): continue
            fb.line(xx,yy,xx,yy,color)

def mix(a,b,t):
    return tuple(round(x+(y-x)*t) for x,y in zip(a,b))

def icon_palette(c,selected=False):
    bg=to_rgb(c['background']); base=to_rgb(c['frequency' if selected else 'accent'])
    return (bg,mix(bg,base,.48),base,mix(base,to_rgb(c['button_text']),.42))

class Art:
    def __init__(self,w,h):
        self.w=w;self.h=h;self.im=Image.new('L',(w*S,h*S));self.d=ImageDraw.Draw(self.im)
    def pts(self,p):return [(round(x*S),round(y*S)) for x,y in p]
    def poly(self,p,k=2):self.d.polygon(self.pts(p),fill=k)
    def line(self,p,width=2,k=2):
        pts=self.pts(p);self.d.line(pts,fill=k,width=round(width*S),joint='curve')
        r=width*S/2
        for x,y in (pts[0],pts[-1]):self.d.ellipse((x-r,y-r,x+r,y+r),fill=k)
    def ellipse(self,b,k=2):self.d.ellipse(tuple(round(x*S) for x in b),fill=k)
    def rect(self,b,k=2,r=0):
        b=tuple(round(x*S) for x in b)
        if r:self.d.rounded_rectangle(b,radius=round(r*S),fill=k)
        else:self.d.rectangle(b,fill=k)
    def ring(self,b,width,k=2):
        self.ellipse(b,k);x,y,X,Y=b;self.ellipse((x+width,y+width,X-width,Y-width),0)
    def stroke(self,p,width=3):
        self.line([(x,y+.65) for x,y in p],width,1);self.line(p,width,2)
        self.line([(x,y-.65) for x,y in p],.65,3)

# Letter icons use purpose-built bold geometric strokes, not scaled fonts.
def lettering(a,name):
    double=name=='M++'; start=4 if double else 2
    if name[0]=='G':
        a.stroke([(start+9,4),(start+5,3),(start+2,5),(start+1,9),(start+2,13),(start+5,15),(start+10,14),(start+10,10),(start+6,10)],3)
    else:
        a.stroke([(start+1,15),(start+1,4),(start+6,10),(start+11,4),(start+11,15)],3)
    for x in ([24,35] if double else [21] if name[0]=='M' else [19]):
        a.stroke([(x-3,9),(x+3,9)],2.7)
        if name.endswith('+'):a.stroke([(x,6),(x,12)],2.7)

@lru_cache(maxsize=None)
def artwork(name):
    _,_,w,h=ICONS[name];a=Art(w,h)
    if name[0] in 'GM':lettering(a,name)
    elif name=='copy':
        a.rect((6,1,17,13),1,2);a.rect((6,1,17,12),2,2);a.rect((8,3,15,10),0,1)
        a.rect((1,6,12,18),1,2);a.rect((1,5,12,17),2,2);a.rect((3.5,7.5,9.5,14.5),0,1);a.line([(3,6),(9,6)],.7,3)
    elif name=='edit':
        a.poly([(1,17),(3,11),(13,1),(18,6),(8,16)],1)
        a.poly([(1,16),(3,10),(13,0),(18,5),(8,15)],2)
        a.poly([(4,10),(12,2),(15,5),(7,13)],3);a.poly([(1,16),(3,11),(6,14)],3);a.line([(11,3),(15,7)],1.3,0)
    elif name=='mixer':
        a.ring((1,1,29,29),3.6,2)
        a.line([(6,6),(24,24)],3.5,2);a.line([(24,6),(6,24)],3.5,2)
        a.line([(6,5),(23,22)],.9,3);a.line([(23,5),(6,22)],.9,3)
        # highlight arc on upper left rim
        a.d.arc((2*S,2*S,28*S,28*S),195,280,fill=3,width=S)
    elif name=='palette':
        a.ellipse((0,1,28,28),2);a.ellipse((3,4,25,25),0)
        a.ellipse((19,16,30,29),0)
        for x,y in [(8,10),(15,7),(21,11),(7,17),(12,23)]:
            a.ellipse((x-2.6,y-2.6,x+2.6,y+2.6),2);a.ellipse((x-1.7,y-1.8,x-.1,y-.2),3)
        a.d.arc((1*S,2*S,27*S,27*S),190,290,fill=3,width=S)
        # Dark clearance separates the brush from the palette rim and paint wells.
        a.line([(17,26),(21,20),(30,8)],5.8,0)
        a.poly([(14,29),(17,22),(20,20),(23,23),(20,27)],2)
        a.line([(21,20),(30,8)],3.2,2);a.line([(22,19),(30,8)],.8,3)
    elif name=='spectrum':
        p=[(1,27),(4,26),(6,19),(8,26),(11,25),(15,5),(18,25),(21,26),(24,14),(27,26),(30,27)]
        a.poly(p+[(30,29),(1,29)],1);a.line([(1,29),(30,29)],1,1)
        a.line(p,2.4,2);a.line([(x,y-.45) for x,y in p],.8,3)
    elif name=='settings':
        p=[];cx=15;cy=15
        for i in range(8):
            for j,r in [(-.5,10.5),(-.30,10.5),(-.25,14),(.25,14),(.30,10.5),(.5,10.5)]:
                t=(i+j)*math.tau/8;p.append((cx+r*math.cos(t),cy+r*math.sin(t)))
        a.poly([(x,y+1) for x,y in p],1);a.poly(p,2);a.line(p+[p[0]],.8,3)
        a.ellipse((8,8,22,22),1);a.ellipse((9,9,21,21),0)
    return a.im

@lru_cache(maxsize=128)
def icon_image(name,palette):
    mask=artwork(name);w,h=ICONS[name][2:];out=Image.new('RGB',(w,h));pix=mask.load();dst=out.load()
    for y in range(h):
        for x in range(w):
            counts=[0]*4
            for yy in range(y*S,(y+1)*S):
                for xx in range(x*S,(x+1)*S):counts[pix[xx,yy]]+=1
            coverage=1-counts[0]/(S*S)
            if coverage:
                fg=tuple(sum(counts[k]*palette[k][i] for k in range(1,4))/sum(counts[1:]) for i in range(3))
                col=mix(palette[0],fg,round(coverage*3)/3)
            else:col=palette[0]
            dst[x,y]=to_rgb(rgb565(*col))
    return out

def render(fb,scheme='cyberpunk',selected='M+',angle=0):
    c=scheme_colors(scheme);bg=c['background'];fb.clear(bg)
    fb.rect(1,0,253,13,c['banner_bg'],True)
    draw_aa(fb,status_font,4,11,TITLES[selected],c['banner_text'],c['banner_bg'])
    focus_outline(fb,selected,c)
    for name,(x,y,w,h) in ICONS.items():
        fb.image.paste(icon_image(name,icon_palette(c,name==selected)),(x,y))
    fb.line(256,0,256,63,c['scale_border'])
    draw_aa(fb,status_font,257+(27-aa_width(status_font,'SEL'))//2,11,'SEL',c['secondary_text'],bg)
    fb.circle(270,22,7,c['knob_bg'],True)
    theta=math.radians(angle-135)
    fb.line(270,22,270+round(5*math.cos(theta)),22+round(5*math.sin(theta)),c['knob_marker'],3)
    for i,label in enumerate(('EXIT','FREQ VIEW','SELECT','')):
        x=i*71;active=i==2;b=c.get('button_indicator_bg',c['accent']) if active else c['button_bg'];f=c.get('button_indicator_text',bg) if active else c['button_text']
        fb.rect(x+1,64,x+69,75,b,True);draw_aa(fb,aa_softkey,x+(71-aa_width(aa_softkey,label))//2,75,label,f,b)

class MenuPanel(Panel):
    def __init__(self):
        self.selected='M+'
        super().__init__();self.title('Menu navigation prototype')
        self.after_idle(self.canvas.focus_set)
    def demo_tft(self):render(self.tft,self.scheme_name,self.selected,getattr(self,"encoder_angle",0));self.tft_dirty=True
    def press(self,name):
        if not name or name in self.pressed: return
        self.pressed.add(name)
        if name in ('SW5','SW6'):
            self.rotate(-1 if name=='SW5' else 1)
        else:
            message={'SW1':'EXIT (integration pending)',
                     'SW2':'FREQ VIEW (integration pending)',
                     'SW3':'SELECT: '+TITLES[self.selected],
                     'SW7':'SELECT: '+TITLES[self.selected]}.get(name,name)
            self.report(message)
    def release(self,name):
        self.pressed.discard(name)
        self.draw()
    def rotate(self,direction,count=1):
        self.selected=next_selection(self.selected,direction,count)
        self.encoder_count+=direction*count
        self.encoder_angle=(self.encoder_angle+direction*count*18)%360
        self.demo_tft();self.report(TITLES[self.selected])
    def key_down(self,event):
        if self.key_action(event) not in ('LINE','FONT'):super().key_down(event)
    def save_screenshot(self):
        try:self.tft.image.save(Path(__file__).resolve().with_name('tft_render.png'),format='PNG');self.report('Screenshot saved')
        except OSError as e:self.report(str(e))

if __name__=='__main__':MenuPanel().mainloop()
