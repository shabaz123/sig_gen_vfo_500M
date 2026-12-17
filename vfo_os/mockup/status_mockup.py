"""Menu -> Status. Native 284x76 framebuffer, RAM-only demonstration.
Production: supply actual programmed output frequencies (Hz), output enable
states, power and raw GPIO levels from the hardware/configuration layer.
No IF, multiplier or calibration calculation is performed in this screen.
L/E toggle raw TX/enable GPIO; T/V cycle their configured polarity;
O cycles demonstration output enable combinations. C/G/S as usual.
"""
from dataclasses import dataclass, field
from pathlib import Path
from freq_view_mem_view_mockup import Panel, TFTBuffer, draw_aa, aa_width, scheme_colors
from aa_fonts import smallwide_10 as statusfont
from aa_fonts import barlow_semicondensed_medium_15 as rowfont
from aa_fonts import dejavu_sans_bold_12 as freqfont

@dataclass
class Output:
    channel: str
    hz: int
    enabled: bool
    power: str = ''

@dataclass
class Status:
    outputs: list = field(default_factory=lambda: [Output('CH0',10_000_000,False), Output('CH1',465_000,True), Output('CH3',191_500_000,True,'H')])
    tx_high: bool = False
    en_high: bool = True
    tx_mode: str = 'HIGH'
    en_mode: str = 'HIGH'
    popup: str = ''
    exited: bool = False

    def lines(self):
        tx = self.popup == 'tx'
        mode = self.tx_mode if tx else self.en_mode
        high = self.tx_high if tx else self.en_high
        if tx:
            title = 'TX LINE: DISABLED IN CONFIG' if mode == 'DISABLED' else f'TX LINE POLARITY: {mode}=TX'
        else:
            title = 'VFO EN LINE: DISABLED BY CONFIG' if mode == 'DISABLED' else f'VFO EN LINE: {mode}=EN'
        return title, 'CURRENT LEVEL: ' + ('HIGH' if high else 'LOW')

    def action(self,n):
        if n==1:
            if self.popup:self.popup=''
            else:self.exited=True
        elif n in (2, 3):
            target = 'tx' if n == 2 else 'en'
            self.popup = '' if self.popup == target else target

    def cycle_mode(self,which):
        attr=which+'_mode'; modes=('HIGH','LOW','DISABLED')
        setattr(self,attr,modes[(modes.index(getattr(self,attr))+1)%3])


def render(fb,m,scheme='cyberpunk'):
    c=scheme_colors(scheme);bg=c['background']; idle=c.get('field_idle',c['secondary_text']); dim=c.get('field_dimmed',c['scale_border']); focus=c['frequency']; accent=c['accent']; banner=c['banner_text']; on=c.get('power_status_on',focus); off=c.get('power_status_off',idle); eb=c.get('field_edit_bg',c['scale_bg'])
    fb.clear(bg)
    def text(font,x,y,s,fg,back=bg):draw_aa(fb,font,x,y,s,fg,back)
    def center(font,x,w,y,s,fg,back=bg):text(font,x+(w-aa_width(font,s))//2,y,s,fg,back)
    fb.rect(1,0,282,12,c['banner_bg'],True)
    text(statusfont,4,11,'STATUS (ACTUAL OUTPUT FREQ)',banner,c['banner_bg'])
    for i,out in enumerate(m.outputs):
        y=27+i*16
        text(rowfont,5,y,out.channel,dim if m.popup else banner)
        # Keep the programmed frequency visible even when output is disabled.
        whole,frac=divmod(out.hz,1_000_000)
        value=f'{whole:03d}.{frac//1000:03d} {frac%1000:03d}'
        freq_color=dim if m.popup else (focus if out.enabled else off)
        text(freqfont,40,y,value,freq_color)
        text(rowfont,161,y,'MHz',freq_color)
        if out.enabled and out.power:
            text(rowfont,193,y,'POW:'+out.power,dim if m.popup else banner)
        color=on if out.enabled else off
        fb.circle(244,y-5,4,color,True)
        text(rowfont,254,y,'ON' if out.enabled else 'OFF',color)
    if m.popup:
        x=8 if m.popup=='tx' else 48
        # Fit full disabled wording at native font size; no resampling.
        lines=m.lines(); w=max(180,max(aa_width(rowfont,s) for s in lines)+12)
        x=min(x,283-w); y=27
        fb.rect(x,y,x+w-1,61,eb,True);fb.rect(x,y,x+w-1,61,accent)
        for baseline,s in zip((41,56),lines):center(rowfont,x,w,baseline,s,banner,eb)
    for i,label in enumerate(('BACK' if m.popup else 'EXIT','TXLINE','EN-LINE','')):
        x=i*71;back=c['button_bg'];fg=c['button_text']
        fb.rect(x+1,64,x+69,75,back,True)
        if i in (1,2):
            center(rowfont,x,54,75,label,fg,back)
            high=m.tx_high if i==1 else m.en_high
            mode=m.tx_mode if i==1 else m.en_mode
            col=dim if mode=='DISABLED' else accent
            yy=66 if high else 72
            fb.rect(x+59,yy,x+65,yy+1,col,True)
        else:center(rowfont,x,71,75,label,fg,back)

class StatusPanel(Panel):
    def __init__(self):
        self.model=Status();super().__init__();self.title('Actual output status prototype')
    def demo_tft(self):
        render(self.tft,self.model,self.scheme_name);self.tft_dirty=True
    def press(self,name):
        if not name or name in self.pressed:return
        self.pressed.add(name)
        if name in ('SW1','SW2','SW3'):self.model.action(int(name[-1]))
        if self.model.exited:self.destroy();return
        self.demo_tft();self.report(name)
    def release(self,name):self.pressed.discard(name);self.draw()
    def rotate(self,direction,count=1):pass
    def key_down(self,event):
        k=event.keysym.lower()
        if k in ('l','e','t','v','o'):
            if event.keycode in self.key_held:return
            self.key_held[event.keycode]='STATUS'
            m=self.model
            if k=='l':m.tx_high=not m.tx_high
            elif k=='e':m.en_high=not m.en_high
            elif k=='t':m.cycle_mode('tx')
            elif k=='v':m.cycle_mode('en')
            else:
                bits=(sum(int(o.enabled)<<i for i,o in enumerate(m.outputs))+1)%8
                for i,o in enumerate(m.outputs):o.enabled=bool(bits&(1<<i))
            self.demo_tft();self.report('Simulated hardware status');return
        if k!='f':super().key_down(event)
    def save_screenshot(self):
        try:self.tft.image.save(Path(__file__).resolve().with_name('tft_render.png'),format='PNG');self.report('Screenshot saved')
        except OSError as e:self.report(f'Screenshot failed: {e}')

if __name__=='__main__':StatusPanel().mainloop()
