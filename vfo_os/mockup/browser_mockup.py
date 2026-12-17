"""Mode-driven memory browser. All storage is RAM-only in this prototype.
Integration: EDIT/COPY dispatch to mem_save_edit_screen_mockup.py with the
selected record; COPY uses SAVE semantics and a new free memory number.
Group modes can reuse the browser shell; their record adapter is not implemented.
"""
from dataclasses import dataclass, replace
import re
import random
import tkinter as tk
from tkinter import ttk
from pathlib import Path
from io import BytesIO
import tempfile
from freq_view_mem_view_mockup import (Panel, TFTBuffer, draw_aa, aa_width,
    scheme_colors, draw_ruler_label, SCHEME_NAMES)
from aa_fonts import barlow_semicondensed_medium_15 as rowfont
from aa_fonts import barlow_semicondensed_medium_15 as softfont
from aa_fonts import inconsolata_70_bold_22 as largefont
from memory_model import Memory, MemoryBank

BROWSER_MEM_DEL='BROWSER_MEM_DEL'
BROWSER_MEM_EDIT='BROWSER_MEM_EDIT'
BROWSER_MEM_COPY='BROWSER_MEM_COPY'
BROWSER_GROUP_DEL='BROWSER_GROUP_DEL'
MODES=(BROWSER_MEM_DEL,BROWSER_MEM_EDIT,BROWSER_MEM_COPY,BROWSER_GROUP_DEL)
FIELDS=('MEM#','GROUP','RX FREQ')
MEM_LIMIT=(0,799)
FREQ_LIMIT=(127,509) # MHz, configurable for future hardware

def natural(s):
    return tuple((0,int(p)) if p.isdigit() else (1,p.casefold()) for p in re.split(r'(\d+)',s) if p)

def clamp(v,lo,hi): return max(lo,min(hi,v))

@dataclass(frozen=True)
class Filters:
    mem: tuple=MEM_LIMIT
    group: object='ALL'
    freq: tuple=FREQ_LIMIT

class Browser:
    def __init__(self,mode=BROWSER_MEM_DEL,bank=None):
        self.mode=mode; self.bank=bank if bank is not None else sample_bank()
        self.applied=Filters(); self.working=self.applied; self.draft=None
        self.screen='list'; self.field=0; self.endpoint=0; self.column=0
        self.sort_column=0; self.descending=False; self.sort_desc=False
        self.confirmation=None; self.checked=set(); self.index=0; self.message=''; self.exited=False
    @property
    def multi(self): return self.mode==BROWSER_MEM_DEL
    def groups(self):
        return ['ALL']+sorted(self.bank.groups,key=lambda k:(natural(self.bank.groups[k]),k))+['UNGROUPED']
    def group_label(self,g): return self.bank.groups[g] if isinstance(g,int) else g
    def matches(self,f):
        return [r for r in self.bank.records.values() if f.mem[0]<=r.number<=f.mem[1]
            and f.freq[0]*1000000<=r.rx<(f.freq[1]+1)*1000000
            and (f.group=='ALL' or (f.group=='UNGROUPED' and not r.groups) or
                 (isinstance(f.group,int) and r.groups & (1<<f.group)))]
    def rows(self):
        key=(lambda r:r.number,lambda r:natural(r.description.strip()),lambda r:r.rx)[self.sort_column]
        return sorted(self.matches(self.applied),key=lambda r:(key(r),r.number),reverse=self.descending)
    def current(self):
        rows=self.rows(); return rows[clamp(self.index,0,len(rows)-1)] if rows else None
    def restore(self,number):
        rows=self.rows(); self.index=next((i for i,r in enumerate(rows) if r.number==number),clamp(self.index,0,max(0,len(rows)-1)))
    def active_filters(self):
        return self.draft if self.screen=='draft' else self.working if self.screen=='filter' else self.applied
    def rotate(self,d,count=1,held=False):
        if self.exited or self.mode==BROWSER_GROUP_DEL:return
        n=d*count
        if self.screen=='sort': self.sort_desc=d<0
        elif self.screen=='list': self.index=clamp(self.index+n,0,max(0,len(self.rows())-1))
        elif self.screen=='filter': self.field=clamp(self.field+n,0,2)
        elif self.screen=='draft':
            if self.field==1:
                options=self.groups(); i=options.index(self.draft.group); self.draft=replace(self.draft,group=options[clamp(i+n,0,len(options)-1)])
            else:self.adjust(n*(100 if held else 1))
    def adjust(self,n):
        attr,limits=('mem',MEM_LIMIT) if self.field==0 else ('freq',FREQ_LIMIT)
        lo,hi=getattr(self.draft,attr)
        if self.endpoint==0:lo=clamp(lo+n,limits[0],hi)
        else:hi=clamp(hi+n,lo,limits[1])
        self.draft=replace(self.draft,**{attr:(lo,hi)})
    def aux(self,d):
        if self.screen=='list':
            self.screen='sort'; self.column=clamp(self.sort_column+d,0,2); self.sort_desc=self.descending
        elif self.screen=='sort': self.column=clamp(self.column+d,0,2)
        elif self.screen=='draft' and self.field!=1:self.adjust(d*100)
    def clear(self,all_fields=False):
        if self.screen!='filter':return
        if all_fields:self.working=Filters()
        else:
            attr=('mem','group','freq')[self.field]; self.working=replace(self.working,**{attr:getattr(Filters(),attr)})
    def buttons(self):
        if self.exited or self.mode==BROWSER_GROUP_DEL:return ('','','','')
        if self.screen=='confirm':return ('CANCEL','CONFIRM','','')
        if self.screen=='sort':return ('CANCEL','','','SORT')
        if self.screen=='filter':return ('CANCEL','CLEAR','MODIFY','DONE')
        if self.screen=='draft':return ('CANCEL','','SET','')
        r=self.current()
        if self.multi:return ('EXIT',('UNCHECK' if r and r.number in self.checked else 'CHECK') if r else '', 'DELETE' if self.checked else '', 'FILTER')
        return ('EXIT','EDIT' if r and self.mode==BROWSER_MEM_EDIT else '', 'COPY' if r and self.mode==BROWSER_MEM_COPY else '', 'FILTER')
    def action(self,b):
        self.message=''
        if self.exited or self.mode==BROWSER_GROUP_DEL:return
        if self.screen=='confirm':
            if b==1 or b==2:
                if b==2:self.confirmation.commit()
                self.confirmation=None; self.screen='list'
            return
        if self.screen=='sort':
            if b==1:self.screen='list'
            elif b==4:
                r=self.current(); self.sort_column=self.column; self.descending=self.sort_desc; self.screen='list'; self.restore(r.number if r else None)
            return
        if self.screen=='filter':
            if b==1:self.screen='list'; self.working=self.applied
            elif b==2:self.clear()
            elif b==3:self.draft=self.working; self.endpoint=0; self.screen='draft'
            elif b==4:
                r=self.current()
                if self.working!=self.applied:self.checked.clear()
                self.applied=self.working; self.screen='list'; self.restore(r.number if r else None)
            return
        if self.screen=='draft':
            if b==1:self.draft=None; self.screen='filter'
            elif b==2 and self.field!=1:self.endpoint=1-self.endpoint
            elif b==3:self.working=self.draft; self.draft=None; self.screen='filter'
            return
        r=self.current()
        if b==1:self.exited=True; self.message='Exited — choose mode to restart'
        elif b==4:self.working=self.applied; self.field=0; self.screen='filter'
        elif self.multi and b==2 and r:self.checked.symmetric_difference_update({r.number})
        elif self.multi and b==3 and self.checked:
            ids=frozenset(self.checked)
            records=[self.bank.records[n] for n in sorted(ids)]
            self.confirmation=DeleteConfirmation('MEMORY','MEMORIES',len(records),
                f'#{records[0].number:03d} {records[0].description.rstrip()}'.rstrip(),
                lambda: self.delete(ids))
            self.screen='confirm'
        elif r and ((b==2 and self.mode==BROWSER_MEM_EDIT) or (b==3 and self.mode==BROWSER_MEM_COPY)):
            self.message=f'Integration: {self.mode} #{r.number:03d} -> memory SAVE/EDIT screen'
    def delete(self,ids=None):
        for n in (self.checked if ids is None else ids):self.bank.records.pop(n,None)
        self.checked.clear(); self.restore(None)

@dataclass(frozen=True)
class DeleteConfirmation:
    singular: str
    plural: str
    count: int
    single_label: str
    commit: object

    @property
    def title(self):
        return 'DELETE '+(self.singular if self.count==1 else self.plural)+'?'

    @property
    def detail(self):
        return self.single_label if self.count==1 else f'{self.count} {self.plural}'


def render_confirmation(fb, confirmation, c):
    # Dim the existing browser using RGB565-quantized colours, then draw
    # the modal overlay. The same renderer accepts group confirmations.
    from freq_view_mem_view_mockup import rgb565, to_rgb
    pixels=fb.image.get_flattened_data() if hasattr(fb.image,'get_flattened_data') else fb.image.getdata()
    fb.image.putdata([to_rgb(rgb565(*(v*45//100 for v in pixel))) for pixel in pixels])
    bg=c['field_edit_bg']; fg=c['field_focused']
    fb.rect(40,16,215,60,bg,True)
    fb.rect(40,16,215,60,c['field_focus_border'])
    def centered(font,s,y,color):
        draw_aa(fb,font,40+(176-aa_width(font,s))//2,y,s,color,bg)
    centered(softfont,confirmation.title,30,c['field_focus_border'])
    centered(largefont,confirmation.detail,53,fg)
    fb.rect(0,64,283,75,c['background'],True)
    for i,label in enumerate(('CANCEL','CONFIRM')):
        back=c['button_indicator_bg'] if i else c['button_bg']
        color=c['button_indicator_text'] if i else c['button_text']
        fb.rect(i*71+1,64,i*71+69,75,back,True)
        draw_aa(fb,softfont,i*71+(71-aa_width(softfont,label))//2,75,label,color,back)


def sample_bank():
    bank=MemoryBank(); bank.groups.update({3:'BOBS GROUP',4:'GENERAL'})
    rng=random.Random(225)
    for n in rng.sample(range(800),800):
        if len(bank.records)>=234:break
        if n in bank.records or n in (9,10,17):continue
        hz=rng.choice((145,433,225))*1000000+rng.randrange(0,1000)*1000
        bank.records[n]=Memory(n,hz,hz,f'{rng.choice(("IGLOOS","BADGER","LOCAL","BEACON"))}{n:03d}',groups=rng.randrange(0,32))
    bank.records[9]=Memory(9,145700000,145700000,"IGLOOS16")
    bank.records[10]=Memory(10,145650000,145650000,"2M REPEAT",groups=1)
    bank.records[17]=Memory(17,133500000,133500000,"LOCAL",groups=4)
    return bank

def render(fb,b,scheme='cyberpunk',angle=0):
    if b.screen=='confirm':
        # Render the underlying list without changing live modal state.
        import copy
        underlying=copy.copy(b); underlying.screen='list'
        render(fb,underlying,scheme,angle)
        render_confirmation(fb,b.confirmation,scheme_colors(scheme))
        return
    c=scheme_colors(scheme); bg=c['background']; idle=c['field_idle']; focus=c['field_focused']; dim=c['field_dimmed']; border=c['field_focus_border']; editbg=c['field_edit_bg']; accent=c['accent']; fb.clear(bg)
    def text(font,x,y,s,fg,back=bg):draw_aa(fb,font,x,y,s,fg,back)
    def center(font,x,w,y,s,fg,back=bg):text(font,x+(w-aa_width(font,s))//2,y,s,fg,back)
    def right(font,x,y,s,fg,back=bg):text(font,x-aa_width(font,s),y,s,fg,back)
    def fit(font,s,w):
        if aa_width(font,s)<=w:return s
        while s and aa_width(font,s+'..')>w:s=s[:-1]
        return s+'..'
    def box(x,y,x2,y2):fb.rect(x,y,x2,y2,border)
    def tick(x,y,checked,fg):
        fb.rect(x,y,x+10,y+10,fg)
        if checked:fb.line(x+2,y+5,x+4,y+8,c['power_status_on'],2);fb.line(x+4,y+8,x+8,y+2,c['power_status_on'],2)
    title={BROWSER_MEM_DEL:'SELECT MEM TO DEL',BROWSER_MEM_EDIT:'MEMORY EDIT',BROWSER_MEM_COPY:'MEMORY COPY',BROWSER_GROUP_DEL:'GROUP MODE'}[b.mode]
    count=len(b.matches(b.active_filters())); status=f'{count} MATCH'
    if b.screen=='filter':title='SELECT FILTER'
    elif b.screen=='draft':title='FILTER BY '+('MEM#','GROUP','FREQ')[b.field]
    elif b.multi and b.checked:status=f'{len(b.checked)} CHECKED'
    fb.rect(1,0,254,13,c['banner_bg'],True)
    text(softfont,4,12,title,c['banner_text'],c['banner_bg']);right(softfont,252,12,status,c['banner_text'],c['banner_bg'])
    fb.line(256,0,256,63,c['scale_border'])
    side='SEL'
    if b.exited or b.mode==BROWSER_GROUP_DEL:center(softfont,0,256,40,'EXITED' if b.exited else 'NOT IMPLEMENTED',idle)
    elif b.screen in ('list','sort'):
        rows=b.rows(); start=b.index-1; cols=(16,57,180) if b.multi else (4,46,180)
        if not rows:center(softfont,0,256,40,'NO MATCHING MEMORIES',idle)
        for j in range(3):
            i=start+j
            if not 0<=i<len(rows):continue
            r=rows[i]; y=14+j*16; selected=j==1 and b.screen=='list'
            back=editbg if selected else bg
            if selected:fb.rect(1,y,254,y+15,back,True);box(1,y,254,y+15)
            if b.multi:tick(3,y+2,r.number in b.checked,focus if selected else idle)
            vals=(f'#{r.number:03d}',r.description.rstrip(),f'{r.rx//1000000:03d}.{r.rx%1000000//1000:03d} {r.rx%1000:03d}')
            for k,(x,s) in enumerate(zip(cols,vals)):
                fg=focus if selected or (b.screen=='sort' and b.column==k) else idle
                text(rowfont,x,y+13,s,fg,back)
        if b.screen=='sort':
            bounds=( (15,56,179,254) if b.multi else (2,45,179,254));box(bounds[b.column],14,bounds[b.column+1]-1,62)
    else:
        f=b.active_filters(); values=('ANY' if f.mem==MEM_LIMIT and not(b.screen=='draft' and b.field==0) else f'{f.mem[0]:03d} - {f.mem[1]:03d}',b.group_label(f.group),'ANY' if f.freq==FREQ_LIMIT and not(b.screen=='draft' and b.field==2) else f'{f.freq[0]:03d} - {f.freq[1]:03d} MHz')
        for i,label in enumerate(FIELDS):
            y=14+i*16; active=i==b.field
            text(softfont,5,y+12,label,focus if active else dim)
            if b.screen=='filter' and active:box(2,y,57,y+15)
            if b.screen=='draft' and active and i==1:continue
            if b.screen=='draft' and active:
                box(61,y,220,y+15); a,z=values[i].split(' - ');text(softfont,65,y+12,a,focus if b.endpoint==0 else dim);text(softfont,99,y+12,'-',dim);text(softfont,114,y+12,z,focus if b.endpoint==1 else dim)
            elif not(b.screen=='draft' and b.field==1):text(softfont,65,y+12,values[i],idle)
        if b.screen=='draft' and b.field==1:
            opts=b.groups(); p=opts.index(f.group); x=62; fb.rect(x,15,220,62,editbg,True);box(x,15,220,62)
            for j in (-1,0,1):
                if 0<=p+j<len(opts):
                    s=b.group_label(opts[p+j]); tmp=TFTBuffer(155,24);tmp.clear(editbg);textfn=draw_aa; textfn(tmp,largefont,2,21,s,focus if j==0 else dim,editbg)
                    if j==0:fb.image.paste(tmp.image,(64,27))
                    elif j<0:fb.image.paste(tmp.image.crop((0,13,155,24)),(64,16))
                    else:fb.image.paste(tmp.image.crop((0,0,155,11)),(64,51))
        if b.screen=='draft' and b.field!=1:side='#' if b.field==0 else 'FREQ'
    def sidebar(s,y):
        x=270-(len(s)*6-1)//2
        for ch in s:
            if ch=='L':
                # Shared ruler font does not define L.
                fb.line(x,y,x,y+6,c['secondary_text']);fb.line(x,y+6,x+4,y+6,c['secondary_text'])
            else:draw_ruler_label(fb,x,y,ch,c['secondary_text'])
            x+=6
    if side=='#':center(softfont,257,27,10,'#',c['secondary_text'])
    else:sidebar(side,3)
    import math
    fb.circle(270,22,6,c['knob_bg'],True);a=math.radians(angle-90);fb.line(270,22,270+round(5*math.cos(a)),22+round(5*math.sin(a)),c['knob_marker'],2)
    if b.screen in ('list','sort'):
        fb.circle(263,42,3,idle,True);fb.circle(277,42,3,idle,True);fb.line(263,47,263,50,idle);fb.line(263,50,277,50,idle);fb.line(277,50,277,47,idle);sidebar('SORT',54)
    elif b.screen=='draft' and b.field!=1:sidebar('STEP',36);sidebar('100',47)
    for i,s in enumerate(b.buttons()):
        x=i*71; active=(b.screen=='filter' and i==2 or b.screen=='draft' and i==2 or b.screen=='sort' and i==3 or b.screen=='list' and ((b.multi and i==2 and bool(b.checked)) or (not b.multi and bool(s) and i in (1,2))))
        back=c['button_indicator_bg'] if active else c['button_bg'];fg=c['button_indicator_text'] if active else c['button_text'];fb.rect(x+1,64,x+69,75,back,True);center(softfont,x,71,75,s,fg,back)
    if b.screen=='draft' and b.field!=1:
        for j in range(2):fb.rect(84+j*39,66,90+j*39,72,accent if j==b.endpoint else idle,j==b.endpoint)
    if b.screen=='sort':
        for j in range(2):
            x=160+j*34; fg=accent if j==int(b.sort_desc) else idle
            fb.pen.polygon([(x-7,73 if j==0 else 66),(x+7,73 if j==0 else 66),(x,66 if j==0 else 73)],fill=__import__('freq_view_mem_view_mockup').to_rgb(fg))

class BrowserPanel(Panel):
    def __init__(self):
        self.browser=Browser(); self.clear_timer=None; self.clear_long=False
        super().__init__();self.title('Memory browser prototype')
        bar=ttk.Frame(self);bar.pack(side='top',fill='x',before=self.canvas)
        ttk.Label(bar,text='Operating mode:').pack(side='left',padx=8)
        self.mode_var=tk.StringVar(value=self.browser.mode)
        combo=ttk.Combobox(bar,textvariable=self.mode_var,values=MODES,state='readonly',width=28);combo.pack(side='left');combo.bind('<<ComboboxSelected>>',lambda e:self.reset())
        ttk.Button(bar,text='Reset / launch',command=self.reset).pack(side='left',padx=8)
    def reset(self):
        if self.clear_timer:self.after_cancel(self.clear_timer);self.clear_timer=None
        self.browser=Browser(self.mode_var.get());self.pressed.clear();self.key_held.clear();self.canvas.focus_set();self.demo_tft();self.report('Browser reset')
    def demo_tft(self):render(self.tft,self.browser,self.scheme_name,getattr(self,'encoder_angle',0));self.tft_dirty=True
    def press(self,name):
        if not name or name in self.pressed:return
        self.pressed.add(name);b=self.browser
        if name in ('SW5','SW6'):b.aux(-1 if name=='SW5' else 1)
        elif name=='SW2' and b.screen=='filter':
            self.clear_long=False;self.clear_timer=self.after(1000,self.long_clear)
        elif name=='SW3' and b.screen=='sort':b.sort_desc=not b.sort_desc
        elif name in ('SW1','SW2','SW3','SW4'):
            b.action(int(name[-1]))
        self.demo_tft();self.report(b.message or name)
    def long_clear(self):
        self.clear_timer=None;self.clear_long=True;self.browser.clear(True);self.demo_tft();self.report('All working filters cleared')
    def release(self,name):
        self.pressed.discard(name)
        if name=='SW2' and self.clear_timer:
            self.after_cancel(self.clear_timer);self.clear_timer=None;self.browser.clear();self.demo_tft()
        self.draw()
    def rotate(self,direction,count=1):
        self.encoder_count+=direction*count;self.encoder_angle=(self.encoder_angle+direction*count*15)%360
        self.browser.rotate(direction,count,bool(self.pressed & {'SW5','SW6'}));self.demo_tft();self.report('Encoder')
    def key_down(self,event):
        if isinstance(event.widget,ttk.Combobox):return
        if self.key_action(event) in ('LINE','FONT'):return
        super().key_down(event)
    def save_screenshot(self):
        buf=BytesIO();self.tft.image.save(buf,format='PNG')
        for folder in (Path(__file__).resolve().parent,Path(tempfile.gettempdir())):
            try:
                path=folder/'tft_render.png';path.write_bytes(buf.getvalue());self.report(f'Saved {path}');return
            except OSError:pass
        self.report('Screenshot failed')

if __name__=='__main__':BrowserPanel().mainloop()
