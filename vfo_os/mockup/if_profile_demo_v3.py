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
        return {'\x1b[A':'up','\x1b[B':'down','\x1b[C':'right','\x1b[D':'left','\x1bOP':'f1','\x1bOQ':'f2','\x1bOR':'f3','\x1bOS':'f4','\x1b[11~':'f1','\x1b[12~':'f2','\x1b[13~':'f3','\x1b[14~':'f4','\x1b':'esc','\r':'enter','\t':'f2','\x03':'esc'}.get(c,c.lower())
    finally: termios.tcsetattr(fd,termios.TCSADRAIN,old)


COLORS = {'amber': {'accent': '#FFD991',
           'background': '#111210',
           'banner_bg': '#30291C',
           'banner_text': '#D7B579',
           'button_bg': '#30291C',
           'button_indicator_bg': '#FFD991',
           'button_indicator_text': '#111210',
           'button_text': '#E5CFAB',
           'field_digit_bg': '#FFC45C',
           'field_digit_text': '#111210',
           'field_dimmed': '#7A6F5A',
           'field_edit_bg': '#221F17',
           'field_focus_border': '#FFD991',
           'field_focused': '#FFC45C',
           'field_idle': '#C0AD8B',
           'frequency': '#FFC45C',
           'knob_bg': '#493D27',
           'knob_marker': '#FFC45C',
           'memory_marker': '#B17C42',
           'power_status_off': '#51483A',
           'power_status_on': '#8DE65A',
           'scale_bg': '#24231D',
           'scale_border': '#615239',
           'scale_highlight': '#493D27',
           'scale_text': '#C0AD8B',
           'secondary_text': '#C0AD8B',
           'tuning_marker': '#FFD991',
           'tx': '#FF5544',
           'tx_wait_text': '#FF8050'},
 'cyberpunk': {'accent': '#FF49C6',
               'background': '#130B24',
               'banner_bg': '#302047',
               'banner_text': '#FF79D6',
               'button_bg': '#302047',
               'button_indicator_bg': '#FF49C6',
               'button_indicator_text': '#130B24',
               'button_text': '#E4CFFF',
               'field_digit_bg': '#56F5FF',
               'field_digit_text': '#130B24',
               'field_dimmed': '#72618B',
               'field_edit_bg': '#231737',
               'field_focus_border': '#FF49C6',
               'field_focused': '#56F5FF',
               'field_idle': '#B29ACF',
               'frequency': '#56F5FF',
               'knob_bg': '#4A286B',
               'knob_marker': '#FF49C6',
               'memory_marker': '#8178DB',
               'power_status_off': '#49375E',
               'power_status_on': '#B6FF35',
               'scale_bg': '#211435',
               'scale_border': '#754D9C',
               'scale_highlight': '#4A286B',
               'scale_text': '#B29ACF',
               'secondary_text': '#B29ACF',
               'tuning_marker': '#FF49C6',
               'tx': '#FF4055',
               'tx_wait_text': '#FF9955'},
 'daylight': {'accent': '#007D9C',
              'background': '#E4E9ED',
              'banner_bg': '#C6D3DC',
              'banner_text': '#20465C',
              'button_bg': '#BFCED8',
              'button_indicator_bg': '#007D9C',
              'button_indicator_text': '#FFFFFF',
              'button_text': '#183442',
              'field_digit_bg': '#102632',
              'field_digit_text': '#E4E9ED',
              'field_dimmed': '#7B8C97',
              'field_edit_bg': '#D4DDE4',
              'field_focus_border': '#007D9C',
              'field_focused': '#102632',
              'field_idle': '#354E5D',
              'frequency': '#102632',
              'knob_bg': '#B1C2CD',
              'knob_marker': '#007D9C',
              'memory_marker': '#927044',
              'power_status_off': '#A0ADB5',
              'power_status_on': '#008A45',
              'scale_bg': '#CFD9DF',
              'scale_border': '#8298A6',
              'scale_highlight': '#B1C2CD',
              'scale_text': '#354E5D',
              'secondary_text': '#354E5D',
              'tuning_marker': '#007D9C',
              'tx': '#C02020',
              'tx_wait_text': '#A83C00'},
 'graphite': {'accent': '#B9E878',
              'background': '#141719',
              'banner_bg': '#282E32',
              'banner_text': '#B9E878',
              'button_bg': '#282E32',
              'button_indicator_bg': '#B9E878',
              'button_indicator_text': '#141719',
              'button_text': '#D7DEE2',
              'field_digit_bg': '#F3F5F6',
              'field_digit_text': '#141719',
              'field_dimmed': '#6B7377',
              'field_edit_bg': '#1F2427',
              'field_focus_border': '#B9E878',
              'field_focused': '#F3F5F6',
              'field_idle': '#A5B0B6',
              'frequency': '#F3F5F6',
              'knob_bg': '#3B454A',
              'knob_marker': '#B9E878',
              'memory_marker': '#709FB8',
              'power_status_off': '#454D50',
              'power_status_on': '#42E88A',
              'scale_bg': '#22282C',
              'scale_border': '#515B61',
              'scale_highlight': '#3B454A',
              'scale_text': '#A5B0B6',
              'secondary_text': '#A5B0B6',
              'tuning_marker': '#B9E878',
              'tx': '#FF5544',
              'tx_wait_text': '#FF9966'},
 'ice_blue': {'accent': '#FFBC62',
              'background': '#080F22',
              'banner_bg': '#192B4D',
              'banner_text': '#E9F3FF',
              'button_bg': '#192B4D',
              'button_indicator_bg': '#FFBC62',
              'button_indicator_text': '#080F22',
              'button_text': '#D5E5FA',
              'field_digit_bg': '#A8DCFF',
              'field_digit_text': '#080F22',
              'field_dimmed': '#5C6F8D',
              'field_edit_bg': '#111E3A',
              'field_focus_border': '#FFBC62',
              'field_focused': '#A8DCFF',
              'field_idle': '#94AFD5',
              'frequency': '#A8DCFF',
              'knob_bg': '#29446D',
              'knob_marker': '#FFBC62',
              'memory_marker': '#628FC9',
              'power_status_off': '#354360',
              'power_status_on': '#39F5A0',
              'scale_bg': '#14213B',
              'scale_border': '#405E91',
              'scale_highlight': '#29446D',
              'scale_text': '#94AFD5',
              'secondary_text': '#94AFD5',
              'tuning_marker': '#FFBC62',
              'tx': '#FF5544',
              'tx_wait_text': '#FFAD70'},
 'retro_green': {'accent': '#C1FF9A',
                 'background': '#020C05',
                 'banner_bg': '#102C18',
                 'banner_text': '#79FF83',
                 'button_bg': '#102C18',
                 'button_indicator_bg': '#C1FF9A',
                 'button_indicator_text': '#020C05',
                 'button_text': '#A0DDA5',
                 'field_digit_bg': '#79FF83',
                 'field_digit_text': '#020C05',
                 'field_dimmed': '#34643C',
                 'field_edit_bg': '#0A1E0F',
                 'field_focus_border': '#C1FF9A',
                 'field_focused': '#79FF83',
                 'field_idle': '#569F60',
                 'frequency': '#79FF83',
                 'knob_bg': '#194C25',
                 'knob_marker': '#79FF83',
                 'memory_marker': '#399E70',
                 'power_status_off': '#294D32',
                 'power_status_on': '#FFF5D6',
                 'scale_bg': '#091E10',
                 'scale_border': '#326B3C',
                 'scale_highlight': '#194C25',
                 'scale_text': '#569F60',
                 'secondary_text': '#569F60',
                 'tuning_marker': '#C1FF9A',
                 'tx': '#FF6644',
                 'tx_wait_text': '#FFAA55'}}
import copy
MODES=['DIRECT','HI-SIDE','LO-SIDE','REV-TUNE']
FIELDS=['RF MIN','RF MAX','IF FREQ','MODE']
def profile(lo,hi,iff,mode):
    return [[lo,hi,iff,mode],[lo,hi,iff,mode]]
def convert(f,iff,mode):
    return [f,f+iff,f-iff,iff-f][mode]
def mhz(n): return f'{n/10:.1f}'
def rgb(s,bg=False):
    return ESC+('48' if bg else '38')+';2;'+';'.join(str(int(s[i:i+2],16)) for i in (1,3,5))+'m'
class Demo:
    def __init__(self):
        self.profiles={'DEFAULT':profile(0,0,107,0),'MYRADIO':profile(1270,1480,450,1),'UHF RADIO':profile(4300,4400,214,2)}
        self.name='MYRADIO'; self.screen='manager'; self.side=0; self.focus=0; self.edit=False; self.step=1; self.theme='cyberpunk'; self.running=True; self.msg=''; self.new=False; self.draft=None; self.confirm=False; self.text=''
    def names(self):return ['DEFAULT']+sorted(n for n in self.profiles if n!='DEFAULT')+(['+ NEW'] if len(self.profiles)<16 else [])
    def fields(self):return ([0,1] if self.name!='DEFAULT' else [])+([2] if self.draft[self.side][3]!=0 else [])+[3]
    def start(self):
        self.draft=copy.deepcopy(self.profiles.get(self.name,profile(1270,1480,450,1)));self.side=0;self.focus=self.fields()[0];self.edit=False;self.screen='editor';self.msg=''
    def validate(self):
        for side,(lo,hi,iff,mode) in enumerate(self.draft):
            label=['RX','TX'][side]
            if self.name=='DEFAULT':continue
            if lo>=hi:return label+' RANGE INVALID'
            for n,p in self.profiles.items():
                if n in ('DEFAULT',self.name):continue
                a,b=p[side][:2]
                if lo<b and a<hi:return label+' RANGE OVERLAP: '+n
            if any(convert(f,iff,mode)<1 or convert(f,iff,mode)>5090 for f in (lo,hi)):return label+' VFO RANGE INVALID (demo limits 0.1-509 MHz)'
        return ''
    def event(self,k):
        if k=='t' and self.screen!='name':
            a=list(COLORS);self.theme=a[(a.index(self.theme)+1)%len(a)];return
        if self.confirm:
            if k in ('f1','esc'):self.confirm=False
            if k=='f2':
                del self.profiles[self.name];self.name='DEFAULT';self.confirm=False;self.msg='Profile deleted.'
            return
        if self.screen=='name':
            if k in ('esc','f1'):self.screen='manager';self.name='+ NEW'
            elif k in ('enter','f2'):
                n=self.text.strip().upper()
                if not n or n in self.profiles or n=='+ NEW':self.msg='Enter a unique profile name.'
                else:self.name=n;self.new=True;self.start()
            elif k in ('\x08','\x7f'):self.text=self.text[:-1]
            elif len(k)==1 and k.isascii() and (k.isalnum() or k in ' -_') and len(self.text)<10:self.text+=k.upper()
            return
        if self.screen=='manager':
            a=self.names()
            if k in ('up','down'):self.name=a[max(0,min(len(a)-1,a.index(self.name)+(1 if k=='down' else -1)))];self.msg=''
            elif k in ('f1','esc'):self.running=False
            elif k=='f2' and self.name not in ('DEFAULT','+ NEW'):self.confirm=True
            elif k in ('f3','enter'):
                if self.name=='+ NEW':self.screen='name';self.text='';self.msg=''
                else:self.new=False;self.start()
            return
        v=self.draft[self.side]
        if self.edit:
            if k in ('f1','esc'):v[self.focus]=self.old;self.edit=False
            elif k in ('f2','enter'):self.edit=False
            elif k in ('up','down'):
                d=1 if k=='up' else -1
                v[self.focus]=(v[self.focus]+d)%4 if self.focus==3 else max(0,min(9999,v[self.focus]+d*self.step))
            elif k=='left' and self.focus!=3:self.step=min(1000,self.step*10)
            elif k=='right' and self.focus!=3:self.step=max(1,self.step//10)
            return
        if k in ('f1','esc'):self.screen='manager';self.name='+ NEW' if self.new else self.name;self.msg=''
        elif k in ('f2','enter'):self.old=v[self.focus];self.edit=True;self.step=1
        elif k=='f3':
            self.msg=self.validate()
            if not self.msg:self.profiles[self.name]=copy.deepcopy(self.draft);self.screen='manager';self.msg='Profile saved (RAM only).'
        elif k=='f4':self.side=1-self.side;self.focus=self.fields()[0];self.msg=''
        elif k in ('up','down'):
            a=self.fields();self.focus=a[max(0,min(len(a)-1,a.index(self.focus)+(1 if k=='down' else -1)))];self.msg=''
    def draw(self):
        c=COLORS[self.theme]; w=78; h=22
        cols,rows=shutil.get_terminal_size((80,24))
        if cols<80 or rows<23:
            sys.stdout.write(RESET+ESC+'2J'+ESC+'H'+'Resize terminal to 80 x 23 or larger.');sys.stdout.flush();return
        bg=rgb(c['background'],True); fg=rgb(c['secondary_text']); base=bg+fg
        out=[base+ESC+'2J'+ESC+'H']
        def put(y,x,s,ink='secondary_text',paper='background'):
            out.append(f'{ESC}{y};{x}H'+rgb(c[ink])+rgb(c[paper],True)+s+base)
        def bar(y,s):put(y,1,s.ljust(w),'banner_text','banner_bg')
        def field(y,x,s,i):
            active=self.focus==i
            put(y,x,s,'field_digit_text' if active and self.edit else 'field_focused' if active else 'field_idle','field_digit_bg' if active and self.edit else 'scale_highlight' if active else 'background')
        bar(1,' IF PROFILE MGR' if self.screen=='manager' else ' IF PROFILE: '+self.name)
        put(1,61,'*** EDITING ***' if self.screen=='editor' and self.edit else self.theme.upper().replace('_',' '),'banner_text','banner_bg')
        if self.screen=='manager':
            a=self.names(); pos=a.index(self.name)
            put(3,4,'SELECT PROFILE','accent')
            for i in range(-3,4):
                if 0<=pos+i<len(a):
                    n=a[pos+i];put(8+i,4,('  '+n).ljust(24),'field_digit_text' if i==0 else 'field_idle','field_digit_bg' if i==0 else 'background')
            if self.name in self.profiles:
                for j,v in enumerate(self.profiles[self.name]):
                    lo,hi,iff,m=v;put(6+j*4,36,['RX','TX'][j]+' CONVERSION','accent');put(7+j*4,36,('ANY' if self.name=='DEFAULT' else mhz(lo)+' - '+mhz(hi)+' MHz'));put(8+j*4,36,MODES[m]+(' / '+mhz(iff)+' MHz' if m else ''),'frequency')
            if self.confirm:put(16,4,'DELETE '+self.name+'? Frequencies will use DEFAULT.','accent');bar(20,' [F1 BACK]     [F2 CONFIRM]')
            else:bar(20,' [F1 EXIT]     '+('[F2 DELETE]     ' if self.name not in ('DEFAULT','+ NEW') else '                ')+('[F3 CREATE]' if self.name=='+ NEW' else '[F3 EDIT]'))
        elif self.screen=='name':
            put(5,4,'NEW PROFILE NAME','accent');put(8,4,self.text.ljust(10),'field_digit_text','field_digit_bg');bar(20,' [F1 CANCEL]   [F2 DONE]')
        else:
            lo,hi,iff,m=self.draft[self.side];side=['RX','TX'][self.side]
            title=side+' CONVERSION'+(' (F4 to change view)' if not self.edit else '')
            put(3,(w-len(title))//2+1,title,'accent')
            put(5,12,'RF RANGE (MHz)');put(5,51,'IF (MHz)')
            if self.name=='DEFAULT':put(7,19,'ANY','frequency')
            else:
                field(7,5,mhz(lo).rjust(7),0);put(7,13,'-');field(7,15,mhz(hi).rjust(7),1)
            if m:field(7,51,mhz(iff),2)
            else:put(7,51,'BASEBAND','frequency')
            put(7,24,'-------->' if self.side==0 else '<--------','frequency')
            put(6,34,'     ','button_indicator_text','button_indicator_bg')
            put(7,34,'  X  ','button_indicator_text','button_indicator_bg')
            put(8,34,'     ','button_indicator_text','button_indicator_bg')
            put(7,40,'-------->' if self.side==0 else '<--------','frequency')
            put(9,36,'^','frequency');put(10,36,'|','frequency');put(11,36,'|','frequency');put(12,33,'VFO OUT','accent')
            field(9,51,MODES[m],3)
            if not self.edit and self.focus==3:put(9,51+len(MODES[m])+2,'(F2 to Edit)')
            result='SAME AS '+side if m==0 else ('DEPENDS ON RF' if self.name=='DEFAULT' else mhz(convert(lo,iff,m))+' - '+mhz(convert(hi,iff,m))+' MHz')
            put(14,36-len(result)//2,result,'frequency')
            if self.edit:put(18,4,'Up/Down: adjust'+(' | Left/Right: step '+mhz(self.step)+' MHz' if self.focus!=3 else ' mode'))
            elif len(self.fields())==1:put(18,4,'F2: Edit')
            else:put(18,4,'Up/Down: select field | F2: Edit')
            bar(20,' [F1 CANCEL]   [F2 DONE]' if self.edit else ' [F1 CANCEL]   [F2 EDIT]    [F3 SAVE]    [F4 RX/TX]')
        if self.msg:put(19,2,self.msg[:76],'accent')
        put(22,2,'T: theme   Ctrl+L: redraw   Esc: back   Demo only')
        sys.stdout.write(''.join(out)+base);sys.stdout.flush()
if __name__=='__main__':
    enable_ansi(); d=Demo()
    try:
        sys.stdout.write(ESC+'?25l')
        while d.running:d.draw();d.event(key())
    finally:sys.stdout.write(RESET+ESC+'?25h'+ESC+'2J'+ESC+'H');sys.stdout.flush()
