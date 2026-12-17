"""284x76 configuration UI. Place beside the existing panel mockups and aa_fonts.
C/G/S: theme/grid/screenshot; L: simulate TX; SW5/6: page or digit step.
Calibration editors are provisional numeric stand-ins for dedicated hardware screens.
DONE commits a single setting; CANCEL discards its draft. EXIT leaves committed settings.
"""
import math
from pathlib import Path
from config_engine import ConfigEngine, FieldType
from freq_view_mem_view_mockup import Panel,TFTBuffer,draw_aa,aa_width,scheme_colors
from aa_fonts import barlow_semicondensed_medium_15 as rowfont
from aa_fonts import smallwide_10 as statusfont

class ConfigScreen:
    def __init__(self,engine=None):
        self.engine=engine or ConfigEngine();self.index=0;self.step=1;self.message='';self.exited=False
    def rows(self):return self.engine.visible()
    def current(self):return self.rows()[self.index]
    def restore(self,id):
        rows=self.rows();self.index=next((i for i,d in enumerate(rows) if d.id==id),min(self.index,len(rows)-1))
    def steps(self):
        d=self.engine.editing
        if not d or d.options:return []
        # Decimal places in stored units; ppm has three fractional digits,
        # MHz has six. Include leading zeroes so every place is selectable.
        maximum=max(abs(d.minValue),abs(d.maxValue))
        return [10**i for i in range(len(str(maximum))-1,-1,-1)]
    def rotate(self,n):
        e=self.engine
        if self.message or self.exited or e.pending:return
        if e.editing:e.adjust(n,self.step)
        else:self.index=max(0,min(len(self.rows())-1,self.index+n))
    def aux(self,n):
        if self.message or self.exited or self.engine.pending:return
        if self.engine.editing:
            steps=self.steps()
            if steps:self.step=steps[max(0,min(len(steps)-1,steps.index(self.step)+n))]
            else:self.rotate(n)
        else:self.rotate(n*3)
    def buttons(self):
        e=self.engine
        if self.exited:return ('EXIT','','','')
        if self.message:return ('BACK','','','')
        if e.pending:return ('BACK','CONFIRM','','')
        if e.editing:return ('CANCEL','DONE' if e.enabled(e.editing) else '','','')
        d=self.current();return ('EXIT',('SELECT' if d.type==FieldType.CFG_ACTION else 'EDIT') if e.enabled(d) else '','','')
    def press(self,n):
        e=self.engine
        if self.exited:return
        if self.message:
            if n==1:self.message=''
            return
        if e.pending or e.editing:
            d=e.pending or e.editing
            if n==1:e.cancel()
            elif n==2:
                error=e.confirm() if e.pending else e.commit()
                if error:self.message=error
                self.restore(d.id)
            return
        if n==1:self.exited=True
        elif n==2:
            d=self.current()
            if e.begin(d):
                steps=self.steps();self.step=min(steps,key=lambda v:abs(v-d.step)) if steps else d.step

def render(fb,s,scheme='cyberpunk',angle=0):
    c=scheme_colors(scheme);e=s.engine;bg=c['background'];focus=c.get('field_focused',c['frequency']);idle=c.get('field_idle',c['secondary_text']);dim=c.get('field_dimmed',c['scale_border']);border=c.get('field_focus_border',c['accent']);editbg=c.get('field_edit_bg',c['scale_bg']);inv=c.get('field_digit_bg',focus);invtext=c.get('field_digit_text',bg)
    fb.clear(bg)
    def text(font,x,y,t,fg,back=bg):
        t=''.join(ch if ord(ch) in font.GLYPHS else 'x' if ch=='×' else '?' for ch in t)
        draw_aa(fb,font,x,y,t,fg,back)
    def width(font,t):return aa_width(font,''.join(ch if ord(ch) in font.GLYPHS else 'x' if ch=='×' else '?' for ch in t))
    def center(font,x,w,y,t,fg,back=bg):text(font,x+(w-width(font,t))//2,y,t,fg,back)
    fb.rect(1,0,251,11,c['banner_bg'],True);text(statusfont,4,10,'CONFIGURATION',c['banner_text'],c['banner_bg'])
    rows=s.rows(); d=e.editing
    for j in (-1,0,1):
        i=s.index+j
        if not 0<=i<len(rows):continue
        item=rows[i]; y=14+(j+1)*16; selected=j==0; back=editbg if selected else bg
        if selected:fb.rect(2,y,247,y+15,back,True);fb.rect(2,y,247,y+15,border)
        fg=focus if selected else dim if d else idle
        if not e.enabled(item) and item.type!=FieldType.CFG_READONLY:fg=dim
        text(rowfont,6,y+13,item.label,fg,back)
        value=e.display(item,draft=bool(d))
        if selected and d and not d.options:
            if d.type==FieldType.CFG_FREQ:
                whole,frac=value.split('.');value=whole.zfill(len(str(d.maxValue//1_000_000)))+'.'+frac
            elif d.type==FieldType.CFG_CUSTOM:
                sign=value[0];whole,rest=value[1:].split('.',1);value=sign+whole.zfill(len(str(max(abs(d.minValue),abs(d.maxValue))//1000)))+'.'+rest
            else:
                raw=str(abs(e.draft)); padded=raw.zfill(len(str(max(abs(d.minValue),abs(d.maxValue)))))
                value=value.replace(raw,padded,1)
        if selected and d and d.options:
            fb.rect(140,y+2,244,y+13,inv,True);back=inv;fg=invtext
        x=244-width(rowfont,value)
        text(rowfont,x,y+13,value,fg,back)
        if selected and d and not d.options:
            digits=[k for k,ch in enumerate(value) if ch.isdigit()]
            place=len(str(s.step))-1
            if place<len(digits):
                k=digits[-1-place]; xx=x+width(rowfont,value[:k]); ww=width(rowfont,value[k])
                fb.rect(xx,y+2,xx+ww-1,y+13,inv,True)
                text(rowfont,xx,y+13,value[k],invtext,inv)
    # Scrollbar uses the full visible descriptor list, not the constant table.
    fb.rect(250,14,251,61,c['scale_bg'],True); h=max(5,48*3//len(rows)); y=14+round((48-h)*s.index/max(1,len(rows)-1));fb.rect(250,y,251,y+h-1,idle,True)
    fb.line(255,0,255,62,c['scale_border']);side='SEL'
    if d and d.type==FieldType.CFG_FREQ:side='FREQ'
    elif d and d.type==FieldType.CFG_CUSTOM:side='CAL'
    elif d and not d.options:side='#'
    # Native 5x7 sidebar font, including L and C absent from older ruler tables.
    from freq_view_mem_view_mockup import draw_ruler_label
    def small(t,y,fg):
        x=270-(len(t)*6-1)//2
        for ch in t:
            if ch=='L':fb.line(x,y,x,y+6,fg);fb.line(x,y+6,x+4,y+6,fg)
            elif ch=='K':fb.line(x,y,x,y+6,fg);fb.line(x,y+3,x+4,y,fg);fb.line(x,y+3,x+4,y+6,fg)
            elif ch=='C':fb.line(x+1,y,x+4,y,fg);fb.line(x,y+1,x,y+5,fg);fb.line(x+1,y+6,x+4,y+6,fg)
            else:draw_ruler_label(fb,x,y,ch.upper(),fg)
            x+=6
    small(side,3,c['secondary_text']);fb.circle(270,22,6,c['knob_bg'],True);a=math.radians(angle-90);fb.line(270,22,270+round(5*math.cos(a)),22+round(5*math.sin(a)),c['knob_marker'],2)
    if d and s.steps():
        # Draw arrows directly, avoiding missing glyphs in the sidebar font.
        for x,sign in ((263,-1),(277,1)):
            fb.line(x-sign*3,40,x+sign*2,44,focus);fb.line(x+sign*2,44,x-sign*3,48,focus)
    elif not d:small('PAGE',40,idle)
    if e.tx:small('TX',55,c['tx'])
    if s.message or e.pending or s.exited:
        msg=s.message or (e.pending.confirmText if e.pending else 'CONFIGURATION CLOSED')
        fb.rect(8,19,275,55,editbg,True);fb.rect(8,19,275,55,border)
        center(rowfont,8,268,41,msg,focus,editbg)
    for i,label in enumerate(s.buttons()):
        x=i*71; active=i==1 and bool(label);back=c['button_indicator_bg'] if active else c['button_bg'];fg=c['button_indicator_text'] if active else c['button_text'];fb.rect(x+1,64,x+69,75,back,True);center(rowfont,x,71,75,label,fg,back)

class ConfigPanel(Panel):
    def __init__(self):
        self.config_screen=ConfigScreen();super().__init__();self.title('Configuration prototype');self.canvas.focus_set()
    def demo_tft(self):render(self.tft,self.config_screen,self.scheme_name,getattr(self,'encoder_angle',0));self.tft_dirty=True
    def press(self,name):
        if not name or name in self.pressed:return
        self.pressed.add(name)
        if name in ('SW5','SW6'):self.config_screen.aux(-1 if name=='SW5' else 1)
        elif name in ('SW1','SW2','SW3','SW4','SW7'):self.config_screen.press(2 if name=='SW7' else int(name[-1]))
        self.demo_tft();self.report(name)
    def release(self,name):self.pressed.discard(name);self.draw()
    def rotate(self,direction,count=1):
        self.encoder_count+=direction*count;self.encoder_angle=(self.encoder_angle+direction*count*15)%360;self.config_screen.rotate(direction*count);self.demo_tft();self.report('Encoder')
    def key_down(self,event):
        action=self.key_action(event)
        if action=='LINE':
            if event.keycode not in self.key_held:
                self.key_held[event.keycode]=action;e=self.config_screen.engine;e.tx=not e.tx;self.demo_tft();self.report('LINE: TX' if e.tx else 'LINE: RX')
            return
        if action=='FONT':return
        super().key_down(event)
    def save_screenshot(self):
        try:
            p=Path(__file__).resolve().parent/'tft_render.png';self.tft.image.save(p);self.report(f'Saved {p}')
        except OSError as exc:self.report(f'Screenshot failed: {exc}')
if __name__=='__main__':ConfigPanel().mainloop()
