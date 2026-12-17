"""Menu -> create multiple memories. RAM-only prototype; never changes VFO.
Production integration: DESC invokes text_entry_mockup.py; GROUP reuses the
browser_mockup.py filter group wheel (without ALL). Commit the entire batch
only after confirmation; persist through the eventual flash storage layer.
"""
from dataclasses import dataclass, replace
import re, math, tempfile
from pathlib import Path
from io import BytesIO
from tkinter import simpledialog
from freq_view_mem_view_mockup import (Panel,TFTBuffer,draw_aa,aa_width,aa_main,aa_units,aa_softkey,scheme_colors,draw_ruler_label,draw_frequency,split_icon,rgb565,to_rgb)
from browser_mockup import rowfont, largefont, natural
from memory_model import Memory, MemoryBank
from tuning_model import BANDS, NEAREST_ROUND_STEP

STEPS=(10000000,1000000,100000,10000,1000,100,10,1)
FIELDS=(('number','group','description','desc_inc','power'),('rx','rx_inc','offset'))
LABELS=dict(number='EDIT #',group='EDIT GRP',description='EDIT DESC',desc_inc='EDIT INC',power='EDIT POW',rx='EDIT RX',rx_inc='EDIT INC',offset='EDIT TX')
TITLES=dict(number='START MEM #',group='SELECT GROUP',description='EDIT DESCRIPTION',desc_inc='SET DESCRIPTION INCREMENT',power='SET POWER',rx='START RX FREQ',rx_inc='SET RX INCREMENT',offset='SET TX OFFSET')
LIMIT=99_999_999

def generate_description(base_desc, desc_inc, index):
    """Direct indexed generation; ValueError represents pseudocode ERROR."""
    if not 0<=desc_inc<=99 or not 0<=index<=98 or len(base_desc)>10: raise ValueError('DESC TOO LONG!' if len(base_desc)>10 else 'INVALID DESCRIPTION INDEX')
    if desc_inc==0:return base_desc
    m=re.search(r'[0-9]+$',base_desc)
    prefix=base_desc[:m.start()] if m else base_desc
    suffix=m.group() if m else '1'
    result=prefix+str(int(suffix)+index*desc_inc).zfill(len(suffix))
    if len(result)>10:raise ValueError('DESC TOO LONG!')
    return result

def clamp(v,a,b):return max(a,min(b,v))
def allowed(v):return any(a<=v<=b for a,b in BANDS)
def freq(v):
    a,b=divmod(abs(v),1000000);return f'{a:03d}.{b//1000:03d} {b%1000:03d}'
def signed(v):return ('+' if v>=0 else '-')+' '+freq(v)

@dataclass
class Settings:
    number: object=None
    group: object=None
    description: str='XYZ 01'
    desc_inc: int=1
    power: str='H'
    rx: int=225123000
    rx_inc: int=10000
    offset: int=0

class Creator:
    def __init__(self,bank=None):
        self.bank=bank if bank is not None else MemoryBank();self.settings=Settings();self.page=0;self.focus=[2,0];self.edit=None;self.draft=None;self.step=0;self.field_steps={'rx':0,'rx_inc':STEPS.index(1000),'offset':STEPS.index(1000)};self.screen='fields';self.quantity=1;self.message='';self.created=[]
    @property
    def field(self):return FIELDS[self.page][self.focus[self.page]]
    def groups(self):return [None]+sorted(self.bank.groups,key=lambda k:natural(self.bank.groups[k]))
    def group_label(self,k):return 'UNGROUPED' if k is None else self.bank.groups[k]
    def plan(self):
        s=self.settings
        names=[generate_description(s.description,s.desc_inc,i) for i in range(self.quantity)]
        # ANY chooses free slots; explicit start searches forward, never overwrites.
        slots=[n for n in range(s.number if s.number is not None else 0,800) if n not in self.bank.records]
        if len(slots)<self.quantity:raise ValueError('NOT ENOUGH FREE MEM!')
        records=[]
        for i,name in enumerate(names):
            rx=s.rx+i*s.rx_inc;tx=rx+s.offset
            if not allowed(rx) or not allowed(tx):raise ValueError('FREQ OUT OF RANGE!')
            records.append(Memory(slots[i],rx,tx,name,power=s.power,split='linked' if s.offset else 'off',groups=0 if s.group is None else 1<<s.group))
        return records
    def error(self):
        try:self.plan();return ''
        except ValueError as e:return str(e)
    def begin(self):self.edit=self.field;self.draft=replace(self.settings);self.step=self.field_steps.get(self.edit,0)
    def rotate(self,d,count=1,held=False):
        n=d*count
        if self.screen=='review':self.quantity=clamp(self.quantity+n,1,99);return
        if self.screen!='fields':return
        if not self.edit:self.focus[self.page]=clamp(self.focus[self.page]+n,0,len(FIELDS[self.page])-1);return
        f=self.edit;s=self.draft;v=getattr(s,f)
        if f=='number':v=clamp((-1 if v is None else v)+n*(100 if held else 1),-1,799);v=None if v==-1 else v
        elif f=='group':opts=self.groups();v=opts[clamp(opts.index(v)+n,0,len(opts)-1)]
        elif f=='power':opts='LMH';v=opts[clamp(opts.index(v)+n,0,2)]
        elif f=='desc_inc':v=clamp(v+n,1,10)
        elif f in ('rx','rx_inc','offset'):
            step=STEPS[self.step]
            for _ in range(count):
                target=((v//step+1)*step if d>0 else ((v-1)//step)*step) if NEAREST_ROUND_STEP else v+d*step
                if f=='rx':
                    target=clamp(target,BANDS[0][0],BANDS[-1][1])
                    if not allowed(target):target=next((a for a,b in BANDS if a>target),BANDS[-1][1]) if d>0 else next((b for a,b in reversed(BANDS) if b<target),BANDS[0][0])
                else:target=clamp(target,-LIMIT,LIMIT)
                v=target
        setattr(s,f,v)
    def aux(self,d):
        if self.edit in ('rx','rx_inc','offset'):
            self.step=clamp(self.step+d,0,len(STEPS)-1)
            self.field_steps[self.edit]=self.step
        elif self.edit=='number':self.rotate(d,100)
        elif self.edit in ('power','desc_inc','group'):self.rotate(d)
    def buttons(self):
        if self.screen=='confirm':return ('BACK','CONFIRM','','')
        if self.screen=='review':return ('BACK','','' if self.error() else f'CREATE {self.quantity}','')
        if self.screen=='done':return ('EXIT','','','')
        if self.edit:return ('CANCEL','SET','','')
        return ('CANCEL',LABELS[self.field],'REVIEW','PAGE')
    def action(self,b):
        self.message=''
        if self.screen=='confirm':
            if b==1:self.screen='review'
            elif b==2:
                try:records=self.plan()
                except ValueError as e:self.message=str(e);self.screen='review';return
                self.bank.records.update({r.number:r for r in records});self.created=records;self.screen='done'
            return
        if self.screen=='review':
            if b==1:self.screen='fields'
            elif b==3 and not self.error():self.screen='confirm'
            return
        if self.screen=='done':return
        if self.edit:
            if b==2:self.settings=self.draft
            if b in (1,2):self.edit=None;self.draft=None
        elif b==1:self.screen='done'
        elif b==2:self.begin()
        elif b==3:self.quantity=1;self.screen='review'
        elif b==4:self.page=1-self.page

def render(fb,m,scheme='cyberpunk',angle=0):
    c=scheme_colors(scheme);bg=c['background'];idle=c['field_idle'];dim=c['field_dimmed'];focus=c['field_focused'];border=c['field_focus_border'];eb=c['field_edit_bg'];fb.clear(bg)
    def text(x,y,s,fg=idle,font=rowfont,back=bg):draw_aa(fb,font,x,y,s,fg,back)
    def center(x,w,y,s,fg=idle,font=rowfont,back=bg):text(x+(w-aa_width(font,s))//2,y,s,fg,font,back)
    def box(x,y,r,b):fb.rect(x,y,r,b,eb,True);fb.rect(x,y,r,b,border)
    def fit(s,w,font=rowfont):
        if aa_width(font,s)<=w:return s
        while s and aa_width(font,s+'..')>w:s=s[:-1]
        return s+'..'
    s=m.draft if m.edit else m.settings;side='SEL';step='';title='MEMORY: CREATE MULTIPLE'
    if m.edit:title=TITLES[m.edit]
    if m.screen=='review':title='MEMORY: REVIEW QUANTITY'
    fb.rect(1,0,254,13,c['banner_bg'],True);text(4,12,title,c['banner_text'],back=c['banner_bg']);fb.line(256,0,256,63,c['scale_border'])
    if m.screen in ('review','confirm'):
        side='QTY';box(3,17,29,33);text(7,30,str(m.quantity),focus,back=eb)
        try:first=generate_description(s.description,s.desc_inc,0);last=generate_description(s.description,s.desc_inc,m.quantity-1)
        except ValueError:first=s.description;last='ERROR'
        center(34,220,30,fit(first+' - '+last,218))
        for y,label,a,b in ((45,'RX',s.rx,s.rx+(m.quantity-1)*s.rx_inc),(61,'TX',s.rx+s.offset,s.rx+s.offset+(m.quantity-1)*s.rx_inc)):
            if label=='TX' and not s.offset:
                text(31,y,'TX SAME AS RX',dim)
            else:
                text(31,y,label,dim);text(57,y,freq(a)+'-'+freq(b))
        text(5,45,s.power,dim)
        if s.offset:split_icon(fb,4,49,'linked',dim,bg)
        err=m.error()
        if err:box(55,37,231,61);center(55,177,53,err,border,back=eb)
        if m.screen=='confirm':box(39,19,216,62);center(39,178,44,f'CREATE {m.quantity} MEM?',border,back=eb)
    elif m.screen=='done':center(0,256,40,f'{len(m.created)} MEM CREATED' if m.created else 'CANCELLED')
    else:
        items=[('number','MEM#','ANY' if s.number is None else f'{s.number:03d}',5,65,14,55,122),('group','GROUP',m.group_label(s.group),5,65,30,55,254),('description','DESC',s.description,5,65,46,55,167),('power','POW',s.power,197,235,14,233,253),('desc_inc','DESC INC',str(s.desc_inc),170,235,46,233,253)] if m.page==0 else [('rx','RX',freq(s.rx)+' MHz',5,65,14,55,254),('rx_inc','RX INC',signed(s.rx_inc)+' MHz',5,65,30,55,254),('offset','TX',signed(s.offset)+' MHz',5,65,46,55,254)]
        for f,label,val,x,vx,y,l,r in items:
            active=f==(m.edit or m.field);fg=focus if active else dim if m.edit else idle
            if active and not m.edit:box(x-2,y,l,y+15)
            if active and m.edit and m.page==0:box(vx-2,y,r,y+15)
            text(x,y+13,label,fg,back=eb if active and not m.edit else bg)
            text(vx,y+13,fit(val,r-vx-1),fg if m.edit else idle,back=eb if active and m.edit and m.page==0 else bg)
        if m.page==1 and s.offset:split_icon(fb,32,48,'linked',idle,bg)
        if m.edit=='group':
            opts=m.groups();i=opts.index(s.group);box(63,15,254,62)
            for j in (-1,0,1):
                if 0<=i+j<len(opts):
                    tmp=TFTBuffer(188,24);tmp.clear(eb);name=m.group_label(opts[i+j]);draw_aa(tmp,largefont,2,22,name,focus if j==0 else dim,eb)
                    if j==0:fb.image.paste(tmp.image,(65,27))
                    elif j<0:fb.image.paste(tmp.image.crop((0,13,188,24)),(65,16))
                    else:fb.image.paste(tmp.image.crop((0,0,188,11)),(65,51))
        if m.edit in ('rx','rx_inc','offset'):
            side={'rx':'FREQ','rx_inc':'INC','offset':'OFST'}[m.edit];hz=STEPS[m.step];step=f'{hz//1000000}M' if hz>=1000000 else f'{hz//1000}k' if hz>=1000 else str(hz)
            v=getattr(s,m.edit);y={'rx':15,'rx_inc':24,'offset':34}[m.edit]
            # Native glyphs, including sign and MHz, must fit before sidebar.
            # Signed values have only two whole-MHz digits (limit < 100 MHz).
            digits=freq(v) if m.edit=='rx' else ('+' if v>=0 else '-')+freq(v)[1:]
            widths=[9 if ch==' ' else aa_width(aa_main,ch) for ch in digits]
            total=sum(widths)+9+aa_width(aa_units,'MHz')
            left=2;right=254;box(left,y,right,y+27)
            x=left+(right-left+1-total)//2;baseline=y+24
            positions=[i for i,ch in enumerate(digits) if ch.isdigit()]
            power=len(str(hz))-1
            selected=positions[-1-power] if power<len(positions) else -1
            for i,(ch,w) in enumerate(zip(digits,widths)):
                fg,back=focus,eb
                if i==selected:
                    fg,back=eb,focus
                    fb.rect(x,baseline-22,x+w-1,baseline,back,True)
                text(x,baseline,ch,fg,aa_main,back);x+=w
            text(x+9,baseline,'MHz',focus,aa_units,eb)
        elif m.edit=='number':side='#';step='100'
        elif m.edit=='desc_inc':side='INC'
    def sidebar(s,y):
        x=270-(len(s)*6-1)//2
        for ch in s:
            if ch=='L':fb.line(x,y,x,y+6,c['secondary_text']);fb.line(x,y+6,x+4,y+6,c['secondary_text'])
            elif ch=='C':
                for j,bits in enumerate((14,17,16,16,16,17,14)):
                    for k in range(5):
                        if bits&(16>>k):fb.pixel(x+k,y+j,c['secondary_text'])
            elif ch=='S':
                for j,bits in enumerate((15,16,16,14,1,1,30)):
                    for k in range(5):
                        if bits&(16>>k):fb.pixel(x+k,y+j,c['secondary_text'])
            else:draw_ruler_label(fb,x,y,ch,c['secondary_text'])
            x+=6
    if side=='#':center(257,27,10,'#',c['secondary_text'])
    else:sidebar(side,3)
    fb.circle(270,22,6,c['knob_bg'],True);a=math.radians(angle-90);fb.line(270,22,270+round(5*math.cos(a)),22+round(5*math.sin(a)),c['knob_marker'],2)
    if step:sidebar('STEP',36);sidebar(step,47)
    edges=(0,68,146,216,284)
    for i,label in enumerate(m.buttons()):
        x,r=edges[i:i+2];active=bool(label) and ((m.edit and i==1) or (m.screen=='review' and i==2) or (m.screen=='confirm' and i==1));back=c['button_indicator_bg'] if active else c['button_bg'];fg=c['button_indicator_text'] if active else c['button_text'];fb.rect(x+1,64,r-2,75,back,True)
        if label=='PAGE':
            w=aa_width(aa_softkey,label)+21;left=x+(r-x-w)//2;text(left,75,label,fg,aa_softkey,back)
            for j in range(2):q=left+aa_width(aa_softkey,label)+4+j*10;fb.rect(q,66,q+6,72,c['accent'] if j==m.page else idle,j==m.page)
        else:center(x,r-x,75,fit(label,r-x-4,aa_softkey),fg,aa_softkey,back)

class CreatePanel(Panel):
    def __init__(self):self.dialog_active=False;self.creator=Creator();super().__init__();self.title('Memory: Create Multiple')
    def demo_tft(self):render(self.tft,self.creator,self.scheme_name,getattr(self,'encoder_angle',0));self.tft_dirty=True
    def press(self,name):
        if self.dialog_active or not name or name in self.pressed:return
        self.pressed.add(name);m=self.creator
        if name in ('SW5','SW6'):m.aux(-1 if name=='SW5' else 1)
        elif name in ('SW1','SW2','SW3','SW4'):
            if name=='SW2' and m.screen=='fields' and not m.edit and m.field=='description':
                # Desktop stand-in for text_entry_mockup.py. The modal dialog
                # runs a nested event loop; bind_all shortcuts must be suspended.
                self.dialog_active=True
                try:
                    value=simpledialog.askstring('Description','Up to 10 characters:',initialvalue=m.settings.description,parent=self)
                finally:
                    self.key_held.clear()
                    self.pressed.clear()
                    self.dialog_active=False
                if value is not None:
                    value=value.upper().rstrip()
                    if len(value)<=10 and all(ord(ch) in rowfont.GLYPHS for ch in value):m.settings.description=value
                    else:m.message='Invalid description'
                self.pressed.discard(name)
            else:m.action(int(name[-1]))
        self.demo_tft();self.report(m.message or name)
    def release(self,name):self.pressed.discard(name);self.draw()
    def rotate(self,direction,count=1):
        if self.dialog_active:return
        self.encoder_count+=direction*count;self.encoder_angle=(self.encoder_angle+direction*count*18)%360;self.creator.rotate(direction,count,bool(self.pressed & {'SW5','SW6'}));self.demo_tft();self.report('Encoder')
    def key_down(self,event):
        if self.dialog_active or event.widget.winfo_toplevel() != self:return
        if self.key_action(event) not in ('LINE','FONT'):super().key_down(event)
    def key_up(self,event):
        if self.dialog_active or event.widget.winfo_toplevel() != self:return
        super().key_up(event)
    def save_screenshot(self):
        buf=BytesIO();self.tft.image.save(buf,format='PNG')
        for folder in (Path(__file__).resolve().parent,Path(tempfile.gettempdir())):
            try:(folder/'tft_render.png').write_bytes(buf.getvalue());self.report('Screenshot saved');return
            except OSError:pass
        self.report('Screenshot failed')

if __name__=='__main__':CreatePanel().mainloop()
