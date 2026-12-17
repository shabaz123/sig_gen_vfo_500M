"""Standalone Windows ANSI terminal mockup; no dependencies."""
import os, sys, shutil, ctypes

ESC='\x1b['
RESET=ESC+'0m'
REV=ESC+'7m'
BOLD=ESC+'1m'

def enable_ansi():
    if os.name=='nt':
        k=ctypes.windll.kernel32
        h=k.GetStdHandle(-11)
        mode=ctypes.c_uint()
        if k.GetConsoleMode(h,ctypes.byref(mode)):
            k.SetConsoleMode(h,mode.value|4)

def key():
    if os.name=='nt':
        import msvcrt
        c=msvcrt.getwch()
        if c in ('\x00','\xe0'):
            return {'H':'up','P':'down','K':'left','M':'right',';':'f1','<':'f2','=':'f3','>':'f4'}.get(msvcrt.getwch(),'')
        return {'\x1b':'esc','\r':'enter','\t':'f2','\x0c':'redraw','\x03':'esc'}.get(c,c.lower())
    import tty, termios, select
    fd=sys.stdin.fileno(); old=termios.tcgetattr(fd)
    try:
        tty.setraw(fd); c=sys.stdin.read(1)
        if c=='\x1b':
            while select.select([fd],[],[],0.04)[0] and len(c)<8:
                c+=os.read(fd,1).decode(errors='ignore')
        return {'\x1b[A':'up','\x1b[B':'down','\x1b[C':'right','\x1b[D':'left','\x1bOP':'f1','\x1bOQ':'f2','\x1bOR':'f3','\x1b':'esc','\r':'enter','\t':'f2','\x03':'esc'}.get(c,c.lower())
    finally: termios.tcsetattr(fd,termios.TCSADRAIN,old)

class Demo:
    def __init__(self):
        self.groups={'BOBGRP':set(range(12)), 'FREDGRP':set(range(8,25)), '2M CALL':{1,26}, '2M REPEAT':set(range(30,42)), '70CM':{50,51,52}, 'EMPTY':set()}
        self.source='FREDGRP'; self.dest=None; self.pane=0; self.confirm=False; self.message=''; self.running=True
    def sources(self): return sorted(self.groups)
    def destinations(self): return [None]+[g for g in self.sources() if g!=self.source]
    def count(self): return len(self.groups.get(self.source,set()))
    def move(self,d):
        a=self.sources() if self.pane==0 else self.destinations()
        if not a or self.source is None:return
        v=self.source if self.pane==0 else self.dest
        n=a[max(0,min(len(a)-1,a.index(v)+d))]
        if self.pane==0 and n!=self.source: self.source=n; self.dest=None
        elif self.pane==1:self.dest=n
        self.message=''
    def draw(self):
        cols,rows=shutil.get_terminal_size((80,24)); w=min(88,cols-1)
        if w<69 or rows<19:
            sys.stdout.write(ESC+'2J'+ESC+'H'+'Please resize terminal to at least 70 x 19. Esc exits.');sys.stdout.flush();return
        half=(w-9)//2; height=min(11,max(3,rows-16))
        if height%2==0: height-=1
        mid=height//2
        def bar(s):return REV+s.ljust(w)+RESET
        def cell(s,selected):
            s=s[:half].ljust(half)
            return REV+BOLD+s+RESET if selected else s
        def window(a,v):
            if not a:return [False]*height
            pos=a.index(v)
            return [a[j] if 0<=j<len(a) else False for j in range(pos-mid,pos+mid+1)]
        a=window(self.sources(),self.source); b=window(self.destinations(),self.dest)
        def heading(s,active):
            s=s[:half-1]
            text=REV+s+RESET if active else s
            return ' '+text+' '*(half-1-len(s))
        source_name=self.source or 'NONE'
        dest_name=self.dest or 'NONE'
        lines=[bar(' GROUP DELETE (G-)'), '', heading(f'DELETE GROUP: {source_name}',self.pane==0)+' '*9+heading(f'ASSIGN MEMBERS TO: {dest_name}',self.pane==1), ' '+('-'*(half-1))+' '*9+('-'*half)]
        for i in range(height):
            left=right=''; ls=rs=False
            g=a[i]
            if g is not False and g is not None:
                ls=g==self.source;left=f' {g:<14} {len(self.groups[g]):>3} mem'
            g=b[i]
            if g is not False and self.source is not None:
                rs=g==self.dest;right=f' {g if g is not None else "NONE"}'
            arrow='  ---->  ' if i==mid and self.source is not None else ' '*9
            lines.append(cell(left,ls)+arrow+cell(right,rs))
        lines+=['', '-'*w]
        if self.source is None: lines+=[' No groups remaining.','']
        else:
            n=self.count(); extra=len(self.groups[self.source]-self.groups[self.dest]) if self.dest else 0
            lines += [f' Delete {self.source} ({n} members)'+(f'  -->  {self.dest}' if self.dest else '  -->  NONE'), f' {extra} new memberships added.' if self.dest else ' Remove source membership only.']
        lines+=[' No memories deleted. Other memberships retained.']
        if self.confirm: lines+=['',bar(' CONFIRM GROUP DELETION?'), ' [F1 BACK]  [F2 CONFIRM]   (Enter also confirms)']
        else: lines+=['',bar(' [F1 CANCEL]    [F2 SWITCH]    [F3 DEL GRP]'), ' Up/Down: select   Left/Right: column   Ctrl+L: redraw']
        if self.message:lines.append(self.message)
        sys.stdout.write(RESET+ESC+'H'+ESC+'2J'+'\r\n'.join(lines));sys.stdout.flush()
    def delete(self):
        if self.source is None:return
        old=self.source; a=self.sources(); pos=a.index(old)
        if self.dest:self.groups[self.dest].update(self.groups[old])
        del self.groups[old]; a=self.sources(); self.source=a[min(pos,len(a)-1)] if a else None
        self.dest=None;self.pane=0;self.confirm=False;self.message=f' Deleted {old}. (Demo only)'
    def event(self,k):
        if self.confirm:
            if k in ('f1','esc','1'):self.confirm=False
            elif k in ('f2','enter','2'):self.delete()
            return
        if k in ('f1','esc','1'):self.running=False
        elif k in ('f2','2'):self.pane=1-self.pane
        elif k=='left':self.pane=0
        elif k=='right':self.pane=1
        elif k=='up':self.move(-1)
        elif k=='down':self.move(1)
        elif k in ('f3','enter','3') and self.source is not None:self.confirm=True;self.message=''

def main():
    enable_ansi(); d=Demo()
    try:
        sys.stdout.write(ESC+'?1049h'+ESC+'?25l')
        while d.running:d.draw();d.event(key())
    finally:
        sys.stdout.write(RESET+ESC+'?25h'+ESC+'?1049l');sys.stdout.flush()
if __name__=='__main__':main()
