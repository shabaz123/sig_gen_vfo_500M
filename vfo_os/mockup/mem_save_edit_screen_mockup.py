"""Two-page memory editor prototype. Run with --edit for the EDIT entry point.
Uses the existing panel shell and native RGB565 drawing primitives.
No VFO changes on commit. Integration: after EDIT changes radio settings,
return to memory view with #--- until the user navigates away and recalls it.
Description-only edits retain the match; group-only edits do not change RF settings.
Text entry integration: see text_entry_mockup.py (10-character padded fields).
The desktop text prompt is only a stand-in for that existing TFT screen.
"""
import argparse
import math
import random
import re
from dataclasses import replace
import tkinter as tk
from tkinter import simpledialog
from PIL import Image, ImageChops
from pathlib import Path
from io import BytesIO
import tempfile
from freq_view_mem_view_mockup import RULER_GLYPHS
RULER_GLYPHS.setdefault("L", (16,16,16,16,16,16,31))
RULER_GLYPHS.setdefault("H", (17,17,17,31,17,17,17))
from aa_fonts import inconsolata_70_bold_22 as native_narrow
from freq_view_mem_view_mockup import (Panel, TFTBuffer, aa_main, aa_small, aa_units,
    aa_softkey, aa_narrow, aa_width, draw_aa, scheme_colors, split_icon,
    draw_ruler_label, to_rgb, rgb565, format_frequency, compact_text)
from memory_model import Memory, MemoryBank
from memory_words import MEMORY_WORDS
from tuning_model import TuningController, ZOOM_LEVELS, NEAREST_ROUND_STEP

AUTO_DESCRIPTION = True
STEPS = tuple(step for _,step in ZOOM_LEVELS) + (10, 1)
NEW = '+ NEW'
LABELS = dict(number='#', description='DESC', groups='GRP', rx='RX', tx='TX', rit='RIT', xit='XIT', power='PWR', split='SPLIT')
TITLES = dict(number='EDIT MEMORY # 0-799', description='EDIT DESCRIPTION', groups='SELECT GROUPS', rx='EDIT RX FREQ', tx='EDIT TX FREQ', rit='EDIT RIT', xit='EDIT XIT', power='EDIT POWER', split='EDIT SPLIT')

class Editor:
    def __init__(self, bank, vfo, edit_number=None, auto_description=AUTO_DESCRIPTION):
        self.bank, self.vfo = bank, vfo
        self.is_edit = edit_number is not None
        self.groups = dict(bank.groups)
        self.page, self.positions = 0, [1,3]
        self.editing = None
        self.closed = False
        self.message = ''
        self.step_index = 5
        if self.is_edit:
            self.record = bank.records[edit_number]
        else:
            number = next((i for i in range(800) if i not in bank.records),0)
            used = {r.description.strip() for r in bank.records.values()}
            desc = ''
            if auto_description:
                choices = [f'{w}{n:02d}' for w in MEMORY_WORDS for n in range(100) if f'{w}{n:02d}' not in used]
                desc = random.choice(choices) if choices else ''
            self.record = Memory(number,vfo.frequency_hz,vfo.tx_frequency_hz,desc,vfo.rit_hz,vfo.xit_hz,vfo.power_level,vfo.split_mode,1<<bank.filter if isinstance(bank.filter,int) and bank.filter in self.groups else 0)
        self.group_pos = 0
        self.rebuild_groups()
        self.group_pos = next((i for i,g in enumerate(self.wheel) if isinstance(g,int) and self.record.groups & (1<<g)),0)
        if not self.is_edit and bank.filter in self.wheel: self.group_pos=self.wheel.index(bank.filter)

    def rebuild_groups(self):
        def key(i):
            return tuple((0,int(p)) if p.isdigit() else (1,p.casefold()) for p in re.split(r'(\d+)',self.groups[i]) if p),i
        self.wheel = sorted(self.groups,key=key) + ([NEW] if len(self.groups)<32 else [])
        self.group_pos = min(self.group_pos,len(self.wheel)-1)

    def fields(self):
        if self.page==0: return ['number','description','groups']
        return ['tx','split','power','rx','rit','xit','tx']

    @property
    def focus(self): return self.fields()[self.positions[self.page]]
    @property
    def occupied(self): return self.record.number in self.bank.records and not self.is_edit
    @property
    def group(self): return self.wheel[self.group_pos]
    def update(self,**kw): self.record=replace(self.record,**kw)
    @property
    def empty_group_focus(self):
        return not self.editing and self.focus=='groups' and not self.groups
    def begin(self, creating=False):
        if self.closed or (self.focus=='number' and self.is_edit) or (self.focus=='tx' and self.record.split=='off'): return
        if self.empty_group_focus and not creating: return
        self.editing=self.focus
        self.last_checked=self.last_unchecked=None
        self.snapshot=(self.record,dict(self.groups),self.group_pos)
        self.saved_tx=self.record.tx
    def done(self):
        if self.editing=='groups' and self.groups:
            checked=[g for g in self.wheel if isinstance(g,int) and self.record.groups & (1<<g)]
            if checked:
                target=self.last_checked if self.last_checked in checked else checked[0]
            else:
                target=self.last_unchecked if self.last_unchecked in self.groups else self.wheel[0]
            self.group_pos=self.wheel.index(target)
        self.editing=None
    def cancel(self):
        if self.editing:
            self.record,self.groups,self.group_pos=self.snapshot
            self.rebuild_groups(); self.editing=None
        else: self.closed=True; self.message='CANCELLED — nothing saved'
    def commit(self):
        if self.closed or self.editing: return
        # In firmware commit both tables together to emulated NVRAM only here.
        self.bank.records[self.record.number]=self.record
        self.bank.groups=dict(self.groups)
        self.closed=True; self.message=f'SAVED #{self.record.number:03d} — VFO unchanged'
    def rotate(self,d,count=1):
        if self.closed: return
        f=self.editing; r=self.record
        if not f:
            lo=1 if self.page==0 and self.is_edit else 0
            self.positions[self.page]=max(lo,min(len(self.fields())-1,self.positions[self.page]+d*count)); return
        if f=='number': self.update(number=max(0,min(799,r.number+d*count)))
        elif f=='groups': self.group_pos=max(0,min(len(self.wheel)-1,self.group_pos+d*count))
        elif f=='power': self.update(power='LMH'[max(0,min(2,'LMH'.index(r.power)+d*count))])
        elif f=='split':
            modes=('off','independent','linked')
            self.split(modes[max(0,min(2,modes.index(r.split)+d*count))])
        elif f in ('rit','xit'): self.update(**{f:max(-10000,min(10000,getattr(r,f)+d*count))})
        elif f in ('rx','tx'):
            step=STEPS[self.step_index]; value=getattr(r,f)
            for _ in range(count):
                target=((value//step+1)*step if d>0 else ((value-1)//step)*step) if NEAREST_ROUND_STEP else value+d*step
                value=TuningController().allowed(target,d)
            self.update(**{f:value})
            if f=='rx' and r.split=='off': self.update(tx=value)
    def auxiliary(self,d):
        if self.editing=='number': self.rotate(d,100)
        elif self.editing in ('rx','tx'): self.step_index=max(0,min(len(STEPS)-1,self.step_index+d))
        elif self.editing in ('rit','xit'): self.rotate(d,100)
        elif self.editing in ('power','split'): self.rotate(d)
    def split(self,mode):
        if self.editing!='split': return
        if mode=='off':
            if self.record.split!='off': self.saved_tx=self.record.tx
            self.update(split=mode,tx=self.record.rx)
        else: self.update(split=mode,tx=self.saved_tx)
    def toggle_group(self):
        if isinstance(self.group,int):
            g=self.group
            self.update(groups=self.record.groups ^ (1<<g))
            if self.record.groups & (1<<g): self.last_checked=g
            else: self.last_unchecked=g
    def create_group(self,name):
        name=name.strip().upper()
        if len(self.groups)>=32 or not name or len(name)>10 or re.sub(r'[ +_-]','',name) in {'ALL','NEW','UNGROUPED','NONE','NOGROUPS'} or name in {v.strip().upper() for v in self.groups.values()} or any(ord(c)<32 or ord(c)>126 for c in name):
            raise ValueError('Invalid, reserved or duplicate group name')
        i=next(i for i in range(32) if i not in self.groups)
        self.groups[i]=name; self.update(groups=self.record.groups | (1<<i)); self.rebuild_groups(); self.group_pos=self.wheel.index(i); self.last_checked=i
    def buttons(self):
        if self.closed: return ('','','','')
        if self.empty_group_focus: return ('CANCEL','','CREATE','PAGE')
        if not self.editing:
            label='' if self.focus=='tx' and self.record.split=='off' else 'EDIT '+LABELS[self.focus]
            return ('CANCEL',label,'OVERWR' if self.occupied else 'SAVE','PAGE')
        if self.editing=='groups': return ('CANCEL','DONE','CREATE' if self.group==NEW else 'UNCHECK' if self.record.groups & (1<<self.group) else 'CHECK','')
        return ('CANCEL','DONE','','')

def centered_split(fb, left, width, y, mode, fg, bg):
    # split_icon uses a 23px canvas; linked ink is 5px narrower.
    separation = 7 if mode == 'linked' else 12
    x = left + (width - (10 + separation)) // 2
    split_icon(fb, x, y, mode, fg, bg)


def render(fb,e,scheme='cyberpunk',angle=0):
    c=scheme_colors(scheme); bg=c['background']; fb.clear(bg)
    r=e.record; focus=e.focus; edit=e.editing
    def text(font,x,y,s,fg,bb=bg): draw_aa(fb,font,x,y,s,fg,bb)
    def color(f): return c['field_focused'] if f==focus else c['field_dimmed' if edit else 'field_idle']
    def box(f,x,y,x2,y2):
        if f==focus:
            if edit: fb.rect(x,y,x2,y2,c['field_edit_bg'],fill=True)
            fb.rect(x,y,x2,y2,c['field_focus_border'])
        return c['field_edit_bg'] if f==focus and edit else bg
    def centered(font,x,w,y,s,fg,bb=bg): text(font,x+(w-aa_width(font,s))//2,y,s,fg,bb)
    def fit(font,s,w):
        if aa_width(font,s)<=w:return s
        while s and aa_width(font,s+'..')>w:s=s[:-1]
        return s+'..'
    fb.rect(0,0,255,13,c['banner_bg'],fill=True)
    title=(TITLES[edit] if edit else ('EDIT' if e.is_edit else 'SAVE')+': REVIEW FIELDS')
    if edit=='groups': title+=f' ({r.groups.bit_count()})'
    text(aa_small,3,11,fit(aa_small,title,249),c['banner_text'],c['banner_bg'])
    if e.page==0:
        bb=box('number',5,16,50,34)
        text(aa_softkey,7,30,'#',color('number'),bb)
        if edit=='number': fb.rect(17,18,47,32,c['field_digit_bg'],fill=True)
        centered(aa_softkey,17,31,30,f'{r.number:03d}',c['field_digit_text'] if edit=='number' else color('number'),c['field_digit_bg'] if edit=='number' else bb)
        if e.occupied: text(aa_softkey,55,30,'IN USE',c['accent'])
        group_width=aa_width(native_narrow,'M'*10)+20
        gx=255-group_width
        bb=box('description',5,36,gx-4,62)
        # Native narrow glyphs, shared baseline; no resampling.
        desc=TFTBuffer(111,23); desc.clear(bb)
        draw_aa(desc,native_narrow,0,21,r.description.rstrip() or '----------',color('description'),bb)
        fb.image.paste(desc.image,(8,38))
        # Reserve the exact ten-character advance plus checkbox and padding.
        group_width=aa_width(native_narrow,'M'*10)+20
        gx=255-group_width
        bb=box('groups',gx,15,255,62)
        # Interior y=16..61: 11 + 1 + 22 + 1 + 11 rows.
        # Render the full glyph cell once per row, then clip to the ink half.
        for offset,top,source_y,height in ((-1,16,11,11),(0,28,0,22),(1,51,0,11)):
            i=e.group_pos+offset
            if not 0<=i<len(e.wheel): continue
            g=e.wheel[i]; name=e.groups[g] if isinstance(g,int) else g
            if not e.groups and focus!='groups': name='NO GROUPS'
            fg=color('groups') if offset==0 else c['field_dimmed']
            row=TFTBuffer(group_width-1,22); row.clear(bb)
            if isinstance(g,int):
                row.rect(1,5,11,15,fg)
                if r.groups & (1<<g):
                    tick=c['power_status_on'] if edit=='groups' and offset==0 else fg
                    row.line(3,10,6,13,tick); row.line(6,13,10,7,tick)
            draw_aa(row,native_narrow,17,20,name,fg,bb)
            fb.image.paste(row.image.crop((0,source_y,row.width,source_y+height)),(gx+1,top))
    else:
        bb=box('power',2,16,30,39); centered(aa_units,2,29,33,r.power,color('power'),bb)
        bb=box('split',2,40,30,63)
        if r.split!='off': centered_split(fb,2,29,46,r.split,color('split'),bb)
        else:
            glyphs=[aa_softkey.GLYPHS[ord(ch)] for ch in 'NSP']
            top=min(g[6] for g in glyphs); bottom=max(g[6]+g[3] for g in glyphs)
            centered(aa_softkey,2,29,40+(24-(bottom-top))//2-top,'NSP',color('split'),bb)
        for f,y in [('rx',15),('tx',39)]:
            bb=box(f,32,y,205,y+24); hz=getattr(r,f); whole,frac=divmod(hz,1000000); s=f'{whole}.{frac//1000:03d} {frac%1000:03d}'
            font=native_narrow
            widths=[aa_width(font,ch) for ch in s]
            total=sum(widths)+aa_width(aa_units,'MHz')+5; x=33+(178-total)//2
            digit_indices=[i for i,ch in enumerate(s) if ch.isdigit()]; selected=digit_indices[-1-int(math.log10(STEPS[e.step_index]))] if edit==f else -1
            for i,ch in enumerate(s):
                w=widths[i]; fg=color(f); cb=bb
                if i==selected: cb=c['field_digit_bg']; fg=c['field_digit_text']; fb.rect(x,y+1,x+w-1,y+23,cb,fill=True)
                draw_aa(fb,font,x,y+21,ch,fg,cb); x+=w
            text(aa_units,x+5,y+21,'MHz',color(f),bb)
        for f,y in [('rit',15),('xit',39)]:
            bb=box(f,207,y,254,y+24); centered(aa_softkey,207,48,y+21,f'{getattr(r,f):+d}',color(f),bb)
    fb.line(256,0,256,63,c['scale_border']); label={'number':'#','rx':'FREQ','tx':'FREQ','rit':'TRIM','xit':'TRIM'}.get(edit,'SEL')
    def sidebar(label,y):
        if label=='#':
            centered(aa_softkey,257,27,y+9,label,c['secondary_text'])
        else:
            draw_ruler_label(fb,270-(6*len(label)-1)//2,y,label,c['secondary_text'])
    sidebar(label,3)
    fb.circle(270,22,6,c['knob_bg'],fill=True); a=math.radians(angle-90); fb.line(270,22,270+round(6*math.cos(a)),22+round(6*math.sin(a)),c['knob_marker'])
    step=''
    if edit in ('number','rit','xit'): step='100'
    elif edit in ('rx','tx'):
        hz=STEPS[e.step_index]
        step=f'{hz//1000000}M' if hz>=1000000 else f'{hz//1000}k' if hz>=1000 else f'{hz}Hz'
    if step:
        sidebar('STEP',36)
        if len(step)>4 and step.endswith('Hz'):
            sidebar(step[:-2],47); sidebar('Hz',55)
        else: sidebar(step,47)
    for i,s in enumerate(e.buttons()):
        edges=(0,65,149,213,284); x=edges[i]; w=edges[i+1]-x; active=bool(edit and i==1)
        bb=c['button_indicator_bg'] if active else c['button_bg']; fg=c['button_indicator_text'] if active else c['button_text']; fb.rect(x+1,64,x+w-2,75,bb,fill=True)
        if s=='PAGE':
            tw=aa_width(aa_softkey,s); start=x+(w-(tw+5+17))//2
            text(aa_softkey,start,75,s,fg,bb)
            for j in range(2):
                xx=start+tw+5+j*10
                fb.rect(xx,66,xx+6,72,c['accent'] if e.page==j else fg,fill=e.page==j)
        elif s: centered(aa_softkey,x,w,75,fit(aa_softkey,s,w-4),fg,bb)

class MemoryPanel(Panel):
    def __init__(self,edit=False,blank=False,group=None,empty_groups=False):
        bank=MemoryBank(); bank.groups[4]='GENERAL'; bank.records[10]=Memory(10,225123010,225124010,'LARRY05539',-10000,0,'H','independent',8)
        if empty_groups:
            bank.groups.clear()
            bank.records={i:replace(r,groups=0) for i,r in bank.records.items()}
        if group is not None: bank.filter=group
        vfo=TuningController().state; vfo.tx_frequency_hz=225124010; vfo.split_mode='independent'; vfo.rit_hz=-10000
        self.editor=Editor(bank,vfo,10 if edit else None,not blank)
        self.prompt_active=False
        super().__init__(); self.title('Memory SAVE / EDIT prototype')
    def save_screenshot(self):
        # Encode in memory first; use a binary stream for Windows paths.
        data=BytesIO(); self.tft.image.save(data,format='PNG')
        path=Path(__file__).resolve().parent / 'tft_render.png'
        try:
            path.write_bytes(data.getvalue())
        except OSError:
            path=Path(tempfile.gettempdir()) / 'tft_render.png'
            try: path.write_bytes(data.getvalue())
            except OSError as exc:
                self.report(f'SCREENSHOT FAILED: {exc}'); return
        self.report(f'SCREENSHOT SAVED: {path}')

    def demo_tft(self): render(self.tft,self.editor,self.scheme_name,getattr(self,'encoder_angle',0)); self.tft_dirty=True
    def key_down(self,event):
        if not self.prompt_active: super().key_down(event)
    def key_up(self,event):
        if not self.prompt_active: super().key_up(event)
    def prompt(self,group=False,first_group=False):
        e=self.editor
        try:
            value=simpledialog.askstring('NEW: GROUP' if group else 'EDIT DESCRIPTION',
                'Group name (10 characters)' if group else 'Description (10 characters)',
                initialvalue='' if group else e.record.description.rstrip(),parent=self)
            if group:
                if value is not None:
                    try: e.create_group(value)
                    except ValueError as exc: e.message=str(exc)
                if first_group and not e.groups: e.cancel()
            elif value is None: e.cancel()
            elif len(value.upper())<=10 and all(32<=ord(ch)<=126 for ch in value):
                e.update(description=value.upper()); e.done()
            else: e.cancel(); e.message='Invalid description'
        finally:
            self.prompt_active=False
            self.pressed.clear(); self.key_held.clear(); self.mouse_button=None
            self.focus_set(); self.demo_tft(); self.report(e.message or 'TEXT ENTRY COMPLETE'); e.message=''
    def queue_prompt(self,group=False,first_group=False):
        self.prompt_active=True
        self.after_idle(lambda: self.prompt(group,first_group))
    def press(self,name):
        if self.prompt_active or not name or name in self.pressed:return
        self.pressed.add(name); e=self.editor
        if not e.closed:
            if name=='SW1': e.cancel()
            elif name=='SW2':
                if e.editing:e.done()
                else:
                    e.begin()
                    if e.editing=='description': self.queue_prompt()
            elif name=='SW3':
                if e.empty_group_focus:
                    e.begin(creating=True); self.queue_prompt(True,True)
                elif not e.editing:e.commit()
                elif e.editing=='groups':
                    if e.group==NEW: self.queue_prompt(True)
                    else:e.toggle_group()
            elif name=='SW4':
                if not e.editing:e.page=1-e.page
            elif name in ('SW5','SW6'):
                if e.editing in ('rit','xit') and {'SW5','SW6'} <= self.pressed:
                    e.update(**{e.editing:0})
                else: e.auxiliary(-1 if name=='SW5' else 1)
        self.demo_tft(); self.report(e.message or name); e.message=''
    def rotate(self,direction,count=1):
        if self.prompt_active:return
        self.encoder_count+=direction*count; self.encoder_angle=(self.encoder_angle+direction*18*count)%360
        e=self.editor; held=self.pressed & {'SW5','SW6'}
        if e.editing in ('rit','xit') and held:
            if len(held)==2: e.update(**{e.editing:0})
            else: e.rotate(direction,count*100)
        else: e.rotate(direction,count)
        self.demo_tft(); self.report('ENCODER')

if __name__=='__main__':
    p=argparse.ArgumentParser(); p.add_argument('--edit',action='store_true'); p.add_argument('--blank',action='store_true'); p.add_argument('--group',type=int,choices=range(5)); p.add_argument('--empty-groups',action='store_true'); args=p.parse_args(); MemoryPanel(args.edit,args.blank,args.group,args.empty_groups).mainloop()
