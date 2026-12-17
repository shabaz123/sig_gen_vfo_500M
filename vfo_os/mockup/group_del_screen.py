"""Menu -> Delete group. Standalone RAM-only mockup.
Production: pass the live MemoryBank; persist both tables together only after
confirmation. Never delete memory records or alter VFO settings.
"""
from dataclasses import replace
import math
import re
from pathlib import Path
from freq_view_mem_view_mockup import (Panel, TFTBuffer, draw_aa, aa_width,
    scheme_colors, rgb565, to_rgb, aa_softkey)
from aa_fonts import inconsolata_70_bold_22 as wheel_font
from aa_fonts import smallwide_10 as status_font
from memory_model import MemoryBank, Memory


def natural(s):
    return tuple((0,int(p)) if p.isdigit() else (1,p.casefold())
                 for p in re.split(r'(\d+)',s) if p)


def sample_bank():
    bank=MemoryBank()
    bank.groups.update({3:'BOBS GROUP',4:'GENERAL',5:'2M CALL',6:'EMPTY'})
    for n in range(100,232):
        bank.records[n]=Memory(n,145500000,145500000,f'LOCAL{n}',
                               groups=8 | (1 if n%2 else 0))
    return bank


class GroupDelete:
    def __init__(self, bank=None):
        self.bank=sample_bank() if bank is None else bank
        self.source=next(iter(self.sources()),None)
        self.dest=None
        self.focus=0
        self.screen='select' if self.source is not None else 'empty'
        self.message=''

    def sources(self):
        return sorted(self.bank.groups,key=lambda k:(natural(self.bank.groups[k]),k))

    def destinations(self):
        return [None]+[k for k in self.sources() if k!=self.source]

    def label(self,k):
        return 'NONE' if k is None else self.bank.groups[k]

    def members(self):
        return [] if self.source is None else [r for r in self.bank.records.values()
                                               if r.groups & (1<<self.source)]

    def rotate(self,d,count=1):
        if self.screen!='select':return
        opts=self.sources() if self.focus==0 else self.destinations()
        old=self.source if self.focus==0 else self.dest
        new=opts[max(0,min(len(opts)-1,opts.index(old)+d*count))]
        if self.focus==0:
            if new!=old:self.source=new;self.dest=None
        else:self.dest=new

    def confirmation(self):
        name=self.label(self.source)
        if not self.members():return (f'DELETE {name}?','GROUP HAS ZERO MEMBERS')
        if self.dest is None:return (f'DELETE {name}','WITH NO ASSIGNMENT?')
        return (f'DELETE {name}?',f'ASSIGN TO {self.label(self.dest)}')

    def commit(self):
        if self.screen!='confirm':return
        source=self.source; dest=self.dest
        if source not in self.bank.groups or dest==source or (dest is not None and dest not in self.bank.groups):
            raise ValueError('Invalid group selection')
        mask=1<<source; target=0 if dest is None else 1<<dest
        updates={r.number:replace(r,groups=(r.groups & ~mask)|target) for r in self.members()}
        self.bank.records.update(updates)
        del self.bank.groups[source]
        if getattr(self.bank,'filter',None)==source:self.bank.filter='ALL'
        self.message=f'Deleted group; updated {len(updates)} memories'
        self.screen='done'

    def action(self,n):
        if self.screen=='select':
            if n==1:self.screen='exit'
            elif n==2:self.focus=1-self.focus
            elif n==3:self.screen='confirm'
        elif self.screen=='confirm':
            if n==1:self.screen='select'
            elif n==2:self.commit()
        elif self.screen in ('empty','done') and n==1:self.screen='exit'


def draw_right_arrow(fb, x, y, color, background):
    """Native 13 x 11 arrow; 2-bit coverage, RGB565 palette.

    Sample the union of three round-ended strokes at 4 x 4 subpixels.
    No font or framebuffer rescaling is involved.
    """
    segments = ((1.5, 5.5, 11.0, 5.5),
                (7.0, 1.5, 11.0, 5.5),
                (7.0, 9.5, 11.0, 5.5))
    fg, bg = to_rgb(color), to_rgb(background)
    palette = [rgb565(*((b*(3-i)+f*i+1)//3 for b,f in zip(bg,fg)))
               for i in range(4)]
    def covered(px, py):
        for ax, ay, bx, by in segments:
            dx, dy = bx-ax, by-ay
            t = max(0.0, min(1.0, ((px-ax)*dx+(py-ay)*dy)/(dx*dx+dy*dy)))
            if (px-ax-t*dx)**2+(py-ay-t*dy)**2 <= 1.15**2:
                return True
        return False
    for row in range(11):
        for col in range(13):
            n = sum(covered(col+(sx+.5)/4, row+(sy+.5)/4)
                    for sy in range(4) for sx in range(4))
            level = (n*3+8)//16
            if level:
                fb.pixel(x+col, y+row, palette[level])


def render(fb,m,scheme='cyberpunk',angle=0):
    c=scheme_colors(scheme);bg=c['background'];idle=c.get('field_idle',c['secondary_text']);dim=c.get('field_dimmed',idle);focus=c.get('field_focused',c['frequency']);border=c.get('field_focus_border',c['accent']);eb=c.get('field_edit_bg',bg)
    fb.clear(bg)
    def text(font,x,y,s,fg,back=bg):draw_aa(fb,font,x,y,s,fg,back)
    def center(font,x,w,y,s,fg,back=bg):text(font,x+(w-aa_width(font,s))//2,y,s,fg,back)
    def keys(labels,active=-1,toggle=False):
        fb.rect(0,64,283,75,bg,True)
        for i,s in enumerate(labels):
            x=i*71;back=c['button_indicator_bg'] if i==active else c['button_bg'];fg=c['button_indicator_text'] if i==active else c['button_text']
            if not s and not(toggle and i==1):continue
            fb.rect(x+1,64,x+69,75,back,True)
            if toggle and i==1:
                for j,q in enumerate((85,119)):fb.rect(q,66,q+10,73,c['accent'] if j==m.focus else fg,j==m.focus)
                draw_right_arrow(fb,100,64,fg,back)
            else:center(aa_softkey,x,71,75,s,fg,back)
    def popup(lines):
        pixels=fb.image.get_flattened_data() if hasattr(fb.image,'get_flattened_data') else fb.image.getdata()
        fb.image.putdata([to_rgb(rgb565(*(v*45//100 for v in p))) for p in pixels])
        fb.rect(7,17,248,60,eb,True);fb.rect(7,17,248,60,border)
        for y,s in zip((34,50) if len(lines)==2 else (44,),lines):center(aa_softkey,8,240,y,s,border,eb)
    if m.screen in ('empty','done','exit'):
        popup(('NO GROUPS TO DELETE' if m.screen=='empty' else 'GROUP DELETED' if m.screen=='done' else 'EXIT',))
        keys(('EXIT','','',''));return
    title='DELETE GROUP' if m.focus==0 else 'ASSIGN TO'
    fb.rect(0,0,253,13,c['banner_bg'],True)
    text(status_font,2,11,title,c['banner_text'],c['banner_bg'])
    count=f'MEMBERS: {len(m.members())}'
    text(status_font,252-aa_width(status_font,count),11,count,c['banner_text'],c['banner_bg'])
    fb.line(256,0,256,63,c['scale_border'])
    # Two native 110-pixel text advances fit in 116-pixel wheels.
    def wheel(x,opts,selected,active):
        w=116; y=17; h=45
        fb.rect(x,y,x+w-1,y+h-1,eb,True);fb.rect(x,y,x+w-1,y+h-1,border if active else idle)
        i=opts.index(selected)
        for j in (-1,0,1):
            if not 0<=i+j<len(opts):continue
            tmp=TFTBuffer(w-2,19);tmp.clear(eb)
            name=m.label(opts[i+j]);center_x=(w-2-aa_width(wheel_font,name))//2
            draw_aa(tmp,wheel_font,center_x,19,name,(focus if active else idle) if j==0 else dim,eb)
            # Native 19-pixel caps; crop adjacent rows, never resize.
            if j==0:fb.image.paste(tmp.image,(x+1,30))
            elif j<0:fb.image.paste(tmp.image.crop((0,10,w-2,19)),(x+1,19))
            else:fb.image.paste(tmp.image.crop((0,0,w-2,9)),(x+1,51))
    wheel(3,m.sources(),m.source,m.focus==0)
    wheel(137,m.destinations(),m.dest,m.focus==1)
    draw_right_arrow(fb,121,34,idle,bg)
    # Native 5x7 sidebar label, including L missing in older panel fonts.
    for i,rows in enumerate(((15,16,16,14,1,1,30),(31,16,16,30,16,16,31),(16,16,16,16,16,16,31))):
        for y,bits in enumerate(rows):
            for x in range(5):
                if bits&(16>>x):fb.pixel(262+i*6+x,3+y,c['secondary_text'])
    fb.circle(270,22,6,c['knob_bg'],True);a=math.radians(angle-90)
    fb.line(270,22,270+round(5*math.cos(a)),22+round(5*math.sin(a)),c['knob_marker'],2)
    keys(('CANCEL','','DEL GRP',''),2,True)
    if m.screen=='confirm':
        popup(m.confirmation());keys(('BACK','CONFIRM','',''),1)


class GroupDeletePanel(Panel):
    def __init__(self,bank=None):
        self.model=GroupDelete(bank);super().__init__();self.title('Delete group prototype')
    def demo_tft(self):
        render(self.tft,self.model,self.scheme_name,getattr(self,'encoder_angle',0));self.tft_dirty=True
    def press(self,name):
        if not name or name in self.pressed:return
        self.pressed.add(name)
        if name in ('SW1','SW2','SW3','SW4'):self.model.action(int(name[-1]))
        if self.model.screen=='exit':self.destroy();return
        self.demo_tft();self.report(self.model.message or name)
    def release(self,name):self.pressed.discard(name);self.draw()
    def rotate(self,direction,count=1):
        if self.model.screen!='select':return
        self.encoder_count+=direction*count;self.encoder_angle=(self.encoder_angle+direction*count*18)%360
        self.model.rotate(direction,count);self.demo_tft();self.report('Encoder')
    def key_down(self,event):
        if self.key_action(event) not in ('LINE','FONT'):super().key_down(event)
    def save_screenshot(self):
        try:
            path=Path(__file__).resolve().with_name('tft_render.png');self.tft.image.save(path,format='PNG');self.report('Screenshot saved')
        except OSError as e:self.report(f'Screenshot failed: {e}')


if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser();p.add_argument('--empty-groups',action='store_true');p.add_argument('--one-group',action='store_true');args=p.parse_args()
    bank=sample_bank()
    if args.empty_groups or args.one_group:
        keep=0 if args.empty_groups else 1<<3
        bank.groups={} if args.empty_groups else {3:'BOBS GROUP'}
        bank.records={n:replace(r,groups=r.groups&keep) for n,r in bank.records.items()}
    GroupDeletePanel(bank).mainloop()
