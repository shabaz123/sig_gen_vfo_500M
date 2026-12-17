"""Windows console VFO theme selector demo. Python 3, no dependencies."""
import os
import sys
import ctypes
import msvcrt

THEMES = [
 ('CYBERPUNK','130B24','302047','FF79D6','56F5FF','B29ACF','FF49C6'),
 ('AMBER','111210','30291C','D7B579','FFC45C','C0AD8B','FFD991'),
 ('GRAPHITE','141719','282E32','B9E878','F3F5F6','A5B0B6','B9E878'),
 ('ICE BLUE','080F22','192B4D','E9F3FF','A8DCFF','94AFD5','FFBC62'),
 ('DAYLIGHT','E4E9ED','C6D3DC','20465C','102632','354E5D','007D9C'),
 ('RETRO GREEN','020C05','102C18','79FF83','79FF83','569F60','C1FF9A'),
]
TARGETS = ['ALL','MENU','FREQ VIEW','MEM VIEW','SPECTRUM']
ESC='\x1b['
RESET=ESC+'0m'
def colour(h, background=False):
    r,g,b=bytes.fromhex(h)
    return f'{ESC}{48 if background else 38};2;{r};{g};{b}m'
def cell(s, active):
    return (ESC+'7m' if active else '')+f'[{s:^14}]'+RESET

def render(theme,target,focus,assigned,message):
    name,bg,bar,bt,freq,secondary,accent=THEMES[theme]
    current=assigned[target-1] if target else (assigned[0] if len(set(assigned))==1 else None)
    now=THEMES[current][0] if current is not None else 'MIXED'
    def neighbor(seq,i): return seq[i] if 0<=i<len(seq) else ''
    names=[t[0] for t in THEMES]
    lines=[RESET+'THEME: '+('SELECT' if focus==0 else 'ASSIGN TO'),'-'*72,'',
      f'        {neighbor(names,theme-1):^16}                 {neighbor(TARGETS,target-1):^16}',
      'Theme:  '+cell(name,focus==0)+'   -->   Target: '+cell(TARGETS[target],focus==1),
      f'        {neighbor(names,theme+1):^16}                 {neighbor(TARGETS,target+1):^16}',
      '',f'PREVIEW                                      NOW: {now}','']
    width=64
    def row(parts):
        n=sum(len(s) for s,c in parts)
        return colour(bg,True)+''.join(colour(c)+s for s,c in parts)+' '*max(0,width-n)+RESET
    lines += [colour(bg,True)+' '*width+RESET,
      colour(bar,True)+colour(bt)+'  POW:H    LINE:RX    RF:OFF'.ljust(width)+RESET,
      row([(' ',freq)]),
      row([('  145.500 000 MHz',freq),('       STEP: 100k',secondary)]),
      row([('  |---------|---------',secondary),('^',accent),('---------|---------|',secondary)]),
      colour(bg,True)+' '*width+RESET,'',
      '  BG        BAR     TEXT    FREQ    SEC     ACCENT',
      '  '+''.join(colour(c,True)+' '*(10 if i==0 else 7)+RESET+' ' for i,c in enumerate(THEMES[theme][1:])),
      '', '-'*72, 'F1 EXIT          F2 SWITCH          F3 SET',
      'Up/Down: browse   Left/Right: switch   Enter: set   Esc: exit',message]
    sys.stdout.write(ESC+'H'+''.join(line+ESC+'K\r\n' for line in lines)+ESC+'J');sys.stdout.flush()

def main():
    kernel=ctypes.windll.kernel32
    kernel.GetStdHandle.restype=ctypes.c_void_p
    handle=kernel.GetStdHandle(-11)
    mode=ctypes.c_ulong()
    if not kernel.GetConsoleMode(ctypes.c_void_p(handle),ctypes.byref(mode)) or not kernel.SetConsoleMode(ctypes.c_void_p(handle),mode.value|4):
        print('Please run this demo directly in Windows Terminal or a modern Windows console.');return
    theme,target,focus=0,2,0
    assigned=[0]*4
    message=''
    try:
        sys.stdout.write(ESC+'2J'+ESC+'?25l')
        while True:
            render(theme,target,focus,assigned,message)
            key=msvcrt.getwch()
            if key in ('\x00','\xe0'):
                key=msvcrt.getwch()
                if key=='H': key='up'
                elif key=='P': key='down'
                elif key in ('K','M','<'): key='switch'
                elif key==';': key='exit'
                elif key=='=': key='set'
                else: continue
            if key in ('\x1b','exit','q','Q'): break
            message=''
            if key in ('switch','\t'): focus=1-focus
            elif key in ('up','down'):
                d=-1 if key=='up' else 1
                if focus==0: theme=max(0,min(len(THEMES)-1,theme+d))
                else: target=max(0,min(len(TARGETS)-1,target+d))
            elif key in ('set','\r'):
                if target==0: assigned[:]=[theme]*4
                else: assigned[target-1]=theme
                message=f'{THEMES[theme][0]} assigned to {TARGETS[target]} (demo only).'
    finally:
        sys.stdout.write(RESET+ESC+'?25h'+ESC+'2J'+ESC+'H');sys.stdout.flush()
        kernel.SetConsoleMode(ctypes.c_void_p(handle),mode.value)

if __name__=='__main__': main()
