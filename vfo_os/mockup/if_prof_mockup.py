"""IF profile manager, RAM-only. Menu integration: instantiate ProfilePanel.
Production name entry: reuse text_entry_mockup.py (10 characters).
RF range is shared by RX/TX: one lookup range per profile. Conversion settings
are independent. VFO limits below are provisional hardware configuration.
"""
from dataclasses import dataclass, field
from copy import deepcopy
import math,re
from pathlib import Path
from tkinter import simpledialog
from freq_view_mem_view_mockup import Panel,TFTBuffer,draw_aa,aa_width,scheme_colors,aa_softkey
from aa_fonts import smallwide_10 as status_font, inconsolata_70_bold_22 as wheel_font
from group_del_screen import draw_right_arrow

M=1_000_000
RF_MIN,RF_MAX=127*M,509*M
VFO_MIN,VFO_MAX=1,999_999_000
MODES=('HI-SIDE','LO-SIDE','DIRECT','REV-TUNE')
MAX_PROFILES=16

def natural(s):return tuple((0,int(p)) if p.isdigit() else (1,p.casefold()) for p in re.split(r'(\d+)',s) if p)
def clamp(v,a,b):return max(a,min(b,v))
def mhz(v,dp=1):
    sign='-' if v<0 else '';v=abs(v);unit=10**(6-dp);v=(v+unit//2)//unit
    return f'{sign}{v//10**dp}.{v%10**dp:0{dp}d}'
@dataclass
class Conversion:
    mode:str='HI-SIDE'
    if_hz:int=10_700_000
@dataclass
class Profile:
    name:str
    low:int=127*M
    high:int=148*M
    rx:Conversion=field(default_factory=Conversion)
    tx:Conversion=field(default_factory=Conversion)

def vfo(r,c):
    return {'HI-SIDE':r+c.if_hz,'LO-SIDE':r-c.if_hz,'DIRECT':r,'REV-TUNE':c.if_hz-r}[c.mode]
def limits(lo,hi,mode):
    a,b={'HI-SIDE':(VFO_MIN-lo,VFO_MAX-hi),'LO-SIDE':(hi-VFO_MAX,lo-VFO_MIN),'REV-TUNE':(VFO_MIN+hi,VFO_MAX+lo),'DIRECT':(-999_999_000,999_999_000)}[mode]
    return max(-999_999_000,((a+999)//1000)*1000),min(999_999_000,(b//1000)*1000)

def valid_range(p,c):
    return p.low < p.high and all(max(1,VFO_MIN)<=vfo(r,c)<=VFO_MAX for r in (p.low,p.high))

class Manager:
    def __init__(self):
        self.profiles=[Profile('DEFAULT',RF_MIN,RF_MAX),Profile('MYRADIO'),Profile('UHF RADIO',430*M,440*M)]
        self.index=0;self.screen='manager';self.draft=None;self.side='rx';self.focus=0;self.digit=1;self.message=();self.snapshot=None
    def options(self):return [self.profiles[0]]+sorted(self.profiles[1:],key=lambda p:natural(p.name))+([None] if len(self.profiles)<MAX_PROFILES else [])
    def selected(self):return self.options()[self.index]
    def lookup(self,hz):return next((p for p in self.options()[1:] if p and p.low<=hz<=p.high),self.profiles[0])
    def fields(self):return (['low','high'] if self.draft.name!='DEFAULT' else [])+(['if_hz'] if self.conv.mode!='DIRECT' else [])+['mode']
    @property
    def conv(self):return getattr(self.draft,self.side)
    @property
    def key(self):return self.fields()[self.focus]
    def begin(self,p):
        self.original=p;self.draft=deepcopy(p);self.side='rx';self.focus=0;self.screen='review'
    def create(self,name):
        name=name.strip().upper()
        if not name or len(name)>10 or name in ('DEFAULT','NEW','+NEW','+ NEW') or any(p.name.casefold()==name.casefold() for p in self.profiles):
            self.message=('INVALID PROFILE NAME',);self.screen='error_manager';return
        self.begin(Profile(name));self.original=None
    def rotate(self,d,count=1):
        n=d*count
        if self.screen=='manager':self.index=clamp(self.index+n,0,len(self.options())-1)
        elif self.screen=='review':self.focus=clamp(self.focus+n,0,len(self.fields())-1)
        elif self.screen=='field':
            k=self.key
            if k=='mode':
                self.conv.mode=MODES[clamp(MODES.index(self.conv.mode)+n,0,3)];self.focus=len(self.fields())-1
            elif k=='if_hz':
                a,b=limits(self.draft.low,self.draft.high,self.conv.mode)
                if a<=b:self.conv.if_hz=clamp(self.conv.if_hz+n*self.steps()[self.digit],a,b)
            else:
                p=self.draft;lo,hi=(RF_MIN,p.high) if k=='low' else (p.low,RF_MAX)
                setattr(p,k,clamp(getattr(p,k)+n*self.steps()[self.digit],lo,hi))
    def steps(self):return [100*M,10*M,M,100_000,10_000,1000] if self.key=='if_hz' else [100*M,10*M,M,100_000]
    def validate(self):
        p=self.draft
        if p.low >= p.high:return ('INVALID RF RANGE',)
        for side in ('rx','tx'):
            if not valid_range(p,getattr(p,side)):return (side.upper()+' VFO OUT OF RANGE',)
        if p.name!='DEFAULT':
            for q in self.profiles[1:]:
                if q is not self.original and max(p.low,q.low)<min(p.high,q.high):return ('RANGE CONFLICT WITH',q.name)
        return ()
    def action(self,n):
        s=self.screen
        if s=='manager':
            if n==1:self.screen='exit'
            elif n==2 and self.selected() not in (None,self.profiles[0]):self.screen='delete'
            elif n==3:
                if self.selected() is None:return 'name'
                self.begin(self.selected())
        elif s=='review':
            if n==1:self.screen='manager'
            elif n==2:self.snapshot=deepcopy(self.draft);self.digit=2;self.screen='field'
            elif n==3:
                self.message=self.validate();self.screen='error_review' if self.message else 'save'
            elif n==4:self.side='tx' if self.side=='rx' else 'rx';self.focus=0
        elif s=='field':
            if n==1:
                k=self.key;self.draft=self.snapshot;self.focus=self.fields().index(k);self.screen='review'
            elif n==2:self.screen='review'
            elif n in (5,6):
                if self.key=='mode':self.rotate(n-5 or -1)
                else:self.digit=clamp(self.digit+(1 if n==6 else -1),0,len(self.steps())-1)
        elif s in ('save','delete'):
            if n==1:self.screen='review' if s=='save' else 'manager'
            elif n==2:
                if s=='delete':self.profiles.remove(self.selected());self.index=clamp(self.index,0,len(self.options())-1)
                else:
                    if self.original is None:self.profiles.append(self.draft)
                    else:self.profiles[self.profiles.index(self.original)]=self.draft
                    self.index=self.options().index(self.draft)
                self.screen='manager'
        elif s.startswith('error') and n==1:self.screen=s.split('_')[1]

# Native glyphs only; mixer and arrows are pixel graphics.
def render(fb,m,scheme='cyberpunk',angle=0):
    c=scheme_colors(scheme);bg=c['background'];idle=c.get('field_idle',c['secondary_text']);dim=c.get('field_dimmed',idle);fg=c['frequency'];accent=c['accent'];eb=c.get('field_edit_bg',bg)
    fb.clear(bg)
    def text(x,y,s,color=idle,font=aa_softkey,back=bg):draw_aa(fb,font,x,y,s,color,back)
    def center(x,w,y,s,color=idle,font=aa_softkey,back=bg):text(x+(w-aa_width(font,s))//2,y,s,color,font,back)
    def keys(labels,active=-1):
        fb.rect(0,64,283,75,bg,True)
        for i,s in enumerate(labels):
            x=i*71;b=c['button_indicator_bg'] if i==active else c['button_bg'];f=c['button_indicator_text'] if i==active else c['button_text'];fb.rect(x+1,64,x+69,75,b,True);center(x,71,75,s,f,aa_softkey,b)
    def banner(s):fb.rect(0,0,253,13,c['banner_bg'],True);text(2,11,s,c['banner_text'],status_font,c['banner_bg'])
    def sidebar(label,step=None):
        fb.line(256,0,256,63,c['scale_border']);center(257,27,11,label,c['secondary_text'],status_font);fb.circle(270,22,6,c['knob_bg'],True);a=math.radians(angle-90);fb.line(270,22,270+round(5*math.cos(a)),22+round(5*math.sin(a)),c['knob_marker'],2)
        if step:center(257,27,42,'STEP',idle,status_font);center(257,27,55,step,fg,status_font)
    def popup(lines):
        fb.rect(5,17,250,61,eb,True);fb.rect(5,17,250,61,accent)
        for y,s in zip(([42] if len(lines)==1 else [34,51]),lines):center(6,244,y,s,fg if y==34 else c['button_text'],aa_softkey,eb)
    if m.screen in ('manager','delete','error_manager'):
        banner('IF PROFILE MANAGER');sidebar('SEL');text(5,44,'PROFILE NAME',c['button_text']);fb.rect(126,17,249,61,eb,True);fb.rect(126,17,249,61,accent)
        opts=m.options()
        for j in (-1,0,1):
            if 0<=m.index+j<len(opts):
                p=opts[m.index+j];s=p.name if p else '+ NEW';tmp=TFTBuffer(122,19);tmp.clear(eb);draw_aa(tmp,wheel_font,(122-aa_width(wheel_font,s))//2,19,s,fg if j==0 else dim,eb)
                if j==0:fb.image.paste(tmp.image,(127,30))
                elif j<0:fb.image.paste(tmp.image.crop((0,10,122,19)),(127,19))
                else:fb.image.paste(tmp.image.crop((0,0,122,9)),(127,51))
        keys(('BACK','DELETE' if m.selected() not in (None,m.profiles[0]) else '', 'CREATE' if m.selected() is None else 'EDIT',''),2)
        if m.screen=='delete':popup((f'DELETE {m.selected().name}?','DEFAULT PROFILE WILL APPLY'));keys(('BACK','CONFIRM','',''),1)
        elif m.screen=='error_manager':popup(m.message);keys(('BACK','','',''))
        return
    if m.draft is None:return
    p=m.draft;cv=m.conv;editing=m.screen=='field';k=m.key
    banner('DEFAULT (FALLBACK) EDIT' if p.name=='DEFAULT' else 'IF PROFILE: '+p.name)
    step=None
    if editing and k!='mode':
        v=m.steps()[m.digit];step=f'{v//M}M' if v>=M else f'{v//1000}k'
    sidebar('FREQ' if step else 'SEL',step)
    def field(x,y,s,key):
        w=aa_width(aa_softkey,s);active=k==key;back=eb if active else bg
        if active:fb.rect(x-2,y-12,x+w+1,y+2,eb,True);fb.rect(x-2,y-12,x+w+1,y+2,accent)
        text(x,y,s,fg if active else dim if editing else idle,aa_softkey,back)
        if active and editing and key!='mode':
            positions=[i for i,ch in enumerate(s) if ch.isdigit()];i=positions[min(m.digit,len(positions)-1)];xx=x+aa_width(aa_softkey,s[:i]);ww=aa_width(aa_softkey,s[i]);fb.rect(xx,y-11,xx+ww-1,y,fg,True);text(xx,y,s[i],bg,aa_softkey,fg)
    if p.name=='DEFAULT':
        label=m.side.upper()+' ANY';text(113-aa_width(aa_softkey,label),30,label,idle)
    else:
        text(2,30,m.side.upper(),idle);field(26,30,mhz(p.low),'low');text(66,30,'-');field(75,30,mhz(p.high),'high')
    # mixer, with reversed horizontal signal arrows for TX
    fb.circle(139,25,10,idle);fb.line(132,18,146,32,idle,2);fb.line(132,32,146,18,idle,2)
    for x in (115,150):
        if m.side=='rx':draw_right_arrow(fb,x,20,idle,bg)
        else:
            tmp=TFTBuffer(13,11);tmp.clear(bg);draw_right_arrow(tmp,0,0,idle,bg);from PIL import Image;fb.image.paste(tmp.image.transpose(Image.Transpose.FLIP_LEFT_RIGHT),(x,20))
    fb.line(139,46,139,36,idle,2);fb.line(135,40,139,36,idle,2);fb.line(143,40,139,36,idle,2)
    if cv.mode=='DIRECT':text(169,30,'BASEBAND',idle)
    else:text(166,30,'IF');field(185,30,mhz(cv.if_hz,3),'if_hz')
    field(166,46,cv.mode,'mode')
    if p.name=='DEFAULT':s={'HI-SIDE':f'VFO {m.side.upper()} + {mhz(cv.if_hz,3)}','LO-SIDE':f'VFO {m.side.upper()} - {mhz(cv.if_hz,3)}','DIRECT':f'VFO = {m.side.upper()}','REV-TUNE':f'VFO {mhz(cv.if_hz,3)} - {m.side.upper()}'}[cv.mode]
    else:s=f'VFO {mhz(vfo(p.low,cv))} - {mhz(vfo(p.high,cv))}'
    if not valid_range(p,cv):s='VFO: INVALID'
    center(0,255,61,s,c['button_text'] if valid_range(p,cv) else accent)
    if editing:keys(('CANCEL','DONE','',''),1)
    else:
        keys(('CANCEL','EDIT','SAVE',''),2 if not m.validate() else -1)
        for i,s in enumerate(('RX','TX')):
            x=214+i*35;b=c['button_indicator_bg'] if s.lower()==m.side else c['button_bg'];f=c['button_indicator_text'] if s.lower()==m.side else c['button_text'];fb.rect(x,64,x+33,75,b,True);center(x,34,75,s,f,aa_softkey,b)
    if m.screen=='save':popup((f'SAVE {p.name}?','SAVE RX AND TX SETTINGS'));keys(('BACK','CONFIRM','',''),1)
    elif m.screen=='error_review':popup(m.message);keys(('BACK','','',''))

class ProfilePanel(Panel):
    def __init__(self):self.model=Manager();self.dialog=False;super().__init__();self.title('IF Profile Manager prototype')
    def demo_tft(self):render(self.tft,self.model,self.scheme_name,getattr(self,'encoder_angle',0));self.tft_dirty=True
    def press(self,name):
        if self.dialog or not name or name in self.pressed:return
        self.pressed.add(name)
        if name in ('SW1','SW2','SW3','SW4','SW5','SW6'):
            result=self.model.action(int(name[-1]))
            if result=='name':self.after_idle(self.name_dialog)
        if self.model.screen=='exit':self.destroy();return
        self.demo_tft();self.report(name)
    def name_dialog(self):
        self.dialog=True
        try:
            s=simpledialog.askstring('Profile name','Up to 10 characters:',parent=self)
            if s is not None:self.model.create(s)
        finally:self.dialog=False;self.pressed.clear();self.key_held.clear();self.focus_force();self.demo_tft();self.report('Profile name')
    def release(self,name):self.pressed.discard(name);self.draw()
    def rotate(self,direction,count=1):
        if self.dialog:return
        self.encoder_count+=direction*count;self.encoder_angle=(self.encoder_angle+direction*count*18)%360;self.model.rotate(direction,count);self.demo_tft();self.report('Encoder')
    def key_down(self,event):
        if not self.dialog and self.key_action(event) not in ('LINE','FONT'):super().key_down(event)
    def key_up(self,event):
        if not self.dialog:super().key_up(event)
    def save_screenshot(self):
        try:self.tft.image.save(Path(__file__).resolve().with_name('tft_render.png'),format='PNG');self.report('Screenshot saved')
        except OSError as e:self.report(str(e))
if __name__=='__main__':ProfilePanel().mainloop()
