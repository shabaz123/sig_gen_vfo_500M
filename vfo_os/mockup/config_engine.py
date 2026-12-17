"""Descriptor-driven configuration engine; no GUI or physical hardware dependencies.
All storage and hardware operations are simulated in RAM. Numeric storage is integer.
"""
from dataclasses import dataclass, replace
from enum import Enum
from copy import deepcopy

RF_MIN, RF_MAX = 127_000_000, 509_000_000
RF_BANDS = ((127_000_000,169_000_000),(190_000_000,339_000_000),(380_000_000,509_000_000))
FACTORY_FREQ = 160_000_000
# Provisional hardware bounds, to be confirmed against the actual board.
SYNTH_HW_MIN, SYNTH_HW_MAX = 10_000, 200_000_000
class FieldType(Enum):
    CFG_ENUM='ENUM'; CFG_BOOL='BOOL'; CFG_FREQ='FREQ'; CFG_UINT='UINT'
    CFG_INT='INT'; CFG_FIXED='FIXED'; CFG_CUSTOM='CUSTOM'; CFG_ACTION='ACTION'; CFG_READONLY='READONLY'

@dataclass(frozen=True)
class Descriptor:
    id: str; label: str; type: FieldType; valueRef: str = ''
    defaultValue: object = None; minValue: int = 0; maxValue: int = 0; step: int = 1
    unit: str = ''; options: tuple = (); formatFn: object = None; validateFn: object = None
    editorFn: object = None; actionFn: object = None; applyFn: object = None
    visibleFn: object = None; enabledFn: object = None; flags: frozenset = frozenset(); confirmText: str = ''

def fmt_freq(v): return f'{v//1_000_000}.{v%1_000_000:06d}'
def fmt_ppm(v): return f'{"-" if v<0 else "+"}{abs(v)//1000}.{abs(v)%1000:03d} ppm'
def synth_range(v,c): return None if c['si5351Min']<=c['si5351Max'] else 'MIN EXCEEDS MAX'
def aux_output_enabled(e):
    return e.capabilities.get('si5351', False) and e.values['auxOutputMode'] != 'OFF'

def aux_synth_plan(hz):
    """Provisional independent-PLL Si5351 plan (CLK0/1/2 fractional MS).
    Actual shared PLL allocation and board-specific limits belong in the driver.
    """
    if not SYNTH_HW_MIN <= hz <= SYNTH_HW_MAX: return None
    for r in (1,2,4,8,16,32,64,128):
        f = hz*r
        for div in (4,6,8):
            pll=f*div
            if 600_000_000 <= pll <= 900_000_000: return (pll,div,r)
        # Fractional MultiSynth ratio 8..900; above 150 MHz use divide-by-4.
        if f <= 150_000_000:
            pll=max(600_000_000,8*f)
            if pll <= min(900_000_000,900*f): return (pll,pll/f,r)
    return None

def validate_aux_freq(v,c):
    return None if aux_synth_plan(v) else 'INVALID AUX FREQ'

def validate_aux_mode(v,c):
    return validate_aux_freq(c['auxFreqHz'],c) if v != 'OFF' else None

def startup_freq(v,c): return None if any(a<=v<=b for a,b in RF_BANDS) else 'OUTSIDE RF BANDS'
def calibration(v,c): return None if -200000<=v<=200000 else 'CAL OUT OF RANGE'
def multiplier(v,c): return None if v in (1,2,3,4) else 'INVALID MULTIPLIER'
def hook(name):
    def apply(engine,d,value): engine.events.append((name,d.id,value))
    apply.__name__=name; return apply

def cap(name): return lambda e: e.capabilities.get(name,False)
def tx_enabled(e): return e.values['txPolarity']!='DISABLED'
def is_rx(e): return not e.tx

def desc(id,label,t,ref='',default=None,**kw):
    if 'flags' in kw: kw['flags']=frozenset(kw['flags'].split())
    if isinstance(kw.get('applyFn'),str):kw['applyFn']=hook(kw['applyFn'])
    return Descriptor(id,label,FieldType(t),ref,default,**kw)
def opts(*items): return tuple((x,x) if isinstance(x,str) else x for x in items)
def en(id,label,ref,default,options,**kw):return desc(id,label,'ENUM',ref,default,options=opts(*options),**kw)
def boolean(id,label,ref,**kw):return desc(id,label,'BOOL',ref,False,options=((False,'OFF'),(True,'ON')),**kw)
def num(id,label,t,ref,default,lo,hi,step,**kw):return desc(id,label,t,ref,default,minValue=lo,maxValue=hi,step=step,**kw)
def action(id,label,confirm,flags):return desc(id,label,'ACTION',actionFn=lambda e: e.reset_scope(id),enabledFn=is_rx,flags=flags,confirmText=confirm)
DESCRIPTORS=(
 en('TX_POLARITY','TX LINE POLARITY','txPolarity','HIGH_TX',(('HIGH_TX','HIGH=TX'),('LOW_TX','LOW=TX'),'DISABLED'),applyFn='ApplyTxPolarity',flags='RF RX'),
 en('OUTPUT_ENABLE','OUTPUT ENABLE','outputEnable','SOFT_OFF',(('SOFT_OFF','START OFF'),('SOFT_ON','START ON'),('EXT_HIGH','EXT: HIGH'),('EXT_LOW','EXT: LOW'),('ALWAYS_ON','ALWAYS ON')),applyFn='ApplyOutputMode',flags='RF RX'),
 en('DEFAULT_POWER','DEFAULT POWER','defaultPower','H',('L','M','H')),
 en('TX_TUNING','TX TUNING','txTuning','ALLOWED',('LOCKED','ALLOWED'),visibleFn=tx_enabled,applyFn='ApplyTxTuning',flags='RX'),
 en('ENCODER_DIR','ENCODER DIR','encoderDir','NORMAL',('NORMAL','REVERSE'),applyFn='ApplyEncoderDir'),
 en('STARTUP_VIEW','STARTUP VIEW','startupView','MENU',('FREQ','MEM','MENU')),
 num('BACKLIGHT','BACKLIGHT','UINT','backlight',100,10,100,5,unit='%',applyFn='ApplyBacklight',visibleFn=cap('backlight')),
 boolean('SPLASH','SPLASH SCREEN','splashEnabled'),
 num('TX_SETTLE','TX SETTLE','UINT','txSettleMs',10,0,1000,1,unit='ms',applyFn='ApplyTxSettle',visibleFn=tx_enabled,flags='RX'),
 num('SI5351_MIN','SI5351A MIN','FREQ','si5351Min',10000,SYNTH_HW_MIN,SYNTH_HW_MAX,1000,unit='MHz',formatFn=fmt_freq,validateFn=synth_range,applyFn='ApplySynthLimits',visibleFn=cap('si5351'),flags='RF RX'),
 num('SI5351_MAX','SI5351A MAX','FREQ','si5351Max',127000000,SYNTH_HW_MIN,SYNTH_HW_MAX,1000000,unit='MHz',formatFn=fmt_freq,validateFn=synth_range,applyFn='ApplySynthLimits',visibleFn=cap('si5351'),flags='RF RX'),
 num('SI5351_CAL','SI5351A CAL','CUSTOM','si5351CalPpb',0,-200000,200000,100,unit='ppm',formatFn=fmt_ppm,validateFn=calibration,editorFn='EditSi5351Cal',applyFn='ApplyCalibration',visibleFn=cap('si5351'),enabledFn=is_rx,flags='RF RX'),
 num('CMT2300A_CAL','CMT2300A CAL','CUSTOM','cmt2300CalPpb',0,-200000,200000,100,unit='ppm',formatFn=fmt_ppm,validateFn=calibration,editorFn='EditCmt2300Cal',applyFn='ApplyCalibration',visibleFn=cap('cmt2300'),enabledFn=is_rx,flags='RF RX'),
 en('AUX_OUTPUT','AUX OUTPUT','auxOutputMode','OFF',('OFF',('ON_WITH_VFO','ON WITH VFO'),('ALWAYS_ON','ALWAYS ON')),validateFn=validate_aux_mode,applyFn='ApplyAuxOutput',visibleFn=cap('si5351'),flags='RF RX'),
 num('AUX_FREQ','AUX FREQ','FREQ','auxFreqHz',10000000,SYNTH_HW_MIN,SYNTH_HW_MAX,1000000,unit='MHz',formatFn=fmt_freq,validateFn=validate_aux_freq,applyFn='ApplyAuxFrequency',visibleFn=aux_output_enabled,flags='RF RX'),
 en('OUTPUT_MULT','OUTPUT MULT','outputMultiplier',1,tuple((i,f'×{i}') for i in range(1,5)),validateFn=multiplier,applyFn='ApplyMultiplier',flags='RF RX'),
 desc('FW_VERSION','FIRMWARE VER','READONLY',flags='RO'),
 action('ERASE_MEM_GRP','ERASE MEM+GRP','ERASE ALL MEM + GRP?','CONF RX'),
 action('ERASE_IF','ERASE IF PROFILES','ERASE ALL IF PROFILES?','CONF RF RX'),
 action('RESET_CONFIG','DEFAULT SETTINGS','RESTORE DEFAULT SETTINGS?','CONF RF RX'),
 action('FACTORY_RESET','FACTORY RESET','ERASE ALL USER DATA?','CONF RF RX'),
)
BY_ID={d.id:d for d in DESCRIPTORS}
CAL_IDS={'SI5351_CAL','CMT2300A_CAL'}
class ConfigEngine:
    def __init__(self):
        self.values={d.valueRef:d.defaultValue for d in DESCRIPTORS if d.valueRef}
        self.capabilities=dict(backlight=True,si5351=True,cmt2300=True,)
        self.tx=False; self.events=[]; self.draft=None; self.editing=None; self.pending=None
        self.firmware='0.1'; self.memories={0:{'rx_hz':225_123_010},19:{'rx_hz':145_500_000}}; self.groups={0:'GENERAL'}
        self.output_gpio=False; self.output_on=False
        self.synth_initialized=True; self.synth_fault=False
        self.if_profiles={'MYRADIO':{}}; self.default_if={'rx_if':10700000,'tx_if':10700000}; self.themes={'freq':'cyberpunk','mem':'cyberpunk'}
    @property
    def aux_output_on(self):
        if not self.capabilities.get('si5351') or not self.synth_initialized or self.synth_fault:
            return False
        mode=self.values['auxOutputMode']
        return mode=='ALWAYS_ON' or (mode=='ON_WITH_VFO' and self.output_on)
    @property
    def aux_frequency_hz(self):
        return self.values['auxFreqHz']
    @property
    def aux_calibration_ppb(self):
        return self.values['si5351CalPpb']
    def set_synth_status(self, initialized, fault=False):
        self.synth_initialized=bool(initialized); self.synth_fault=bool(fault)
    def startup_frequency(self):
        """Memory 000 wins only if its RX frequency is valid; otherwise fallback."""
        record = self.memories.get(0)
        hz = record.get('rx_hz') if isinstance(record, dict) else None
        return hz if type(hz) is int and any(a <= hz <= b for a,b in RF_BANDS) else FACTORY_FREQ
    @property
    def output_softkey_enabled(self):
        return self.values['outputEnable'] in ('SOFT_OFF','SOFT_ON')
    def reset_output(self):
        mode = self.values['outputEnable']
        self.output_on = mode in ('SOFT_ON','ALWAYS_ON') or (mode == 'EXT_HIGH' and self.output_gpio) or (mode == 'EXT_LOW' and not self.output_gpio)
    def set_output_gpio(self, high):
        self.output_gpio = bool(high)
        if not self.output_softkey_enabled: self.reset_output()
    def toggle_output(self):
        if self.output_softkey_enabled: self.output_on = not self.output_on
        return self.output_on
    def output_softkey_label(self):
        return ('TURN OFF' if self.output_on else 'TURN ON') if self.output_softkey_enabled else ''
    def visible(self):return [d for d in DESCRIPTORS if not d.visibleFn or d.visibleFn(self)]
    def enabled(self,d):return d.type!=FieldType.CFG_READONLY and not ('RX' in d.flags and self.tx) and (not d.enabledFn or d.enabledFn(self))
    def display(self,d,draft=False):
        if d.type==FieldType.CFG_ACTION:return ''
        if d.type==FieldType.CFG_READONLY:return self.firmware
        v=self.draft if draft and self.editing==d else self.values[d.valueRef]
        if d.formatFn:return d.formatFn(v)
        if d.options:return dict(d.options)[v]
        return f'{v}{d.unit}' if d.unit=='%' else f'{v} {d.unit}'.rstrip()
    def begin(self,d):
        if not self.enabled(d):return False
        if d.type==FieldType.CFG_ACTION:self.pending=d;return True
        self.editing=d;self.draft=self.values[d.valueRef];return True
    def cancel(self):self.editing=None;self.draft=None;self.pending=None
    def adjust(self,n,step=None):
        d=self.editing
        if not d or not self.enabled(d):return
        if d.options:
            choices=[v for v,_ in d.options];self.draft=choices[max(0,min(len(choices)-1,choices.index(self.draft)+n))]
        else:self.draft=max(d.minValue,min(d.maxValue,self.draft+n*(step or d.step)))
    def commit(self):
        d=self.editing
        if not d:return 'NO EDIT'
        if not self.enabled(d):return 'WAIT FOR RX'
        v=self.draft; candidate=dict(self.values,**{d.valueRef:v})
        if d.options and v not in dict(d.options):return 'INVALID OPTION'
        if not d.options and (not isinstance(v,int) or not d.minValue<=v<=d.maxValue):return 'OUT OF RANGE'
        error=d.validateFn(v,candidate) if d.validateFn else None
        if error:return error
        self._apply(candidate);self.cancel();return None
    def _apply(self,candidate):
        old=self.values;self.values=candidate
        for d in DESCRIPTORS:
            if d.valueRef and old[d.valueRef]!=candidate[d.valueRef]:
                if d.applyFn:d.applyFn(self,d,candidate[d.valueRef])
                if d.id=='OUTPUT_ENABLE':self.reset_output()
                self.events.append(('commit',d.id,candidate[d.valueRef]))
    def confirm(self):
        d=self.pending
        if not d:return 'NO ACTION'
        if not self.enabled(d):return 'WAIT FOR RX'
        d.actionFn(self);self.cancel();return None
    def reset_scope(self,id):
        if id in ('ERASE_MEM_GRP','FACTORY_RESET'):self.memories.clear();self.groups.clear()
        if id in ('ERASE_IF','FACTORY_RESET'):self.if_profiles.clear();self.default_if={'rx_if':10700000,'tx_if':10700000}
        if id in ('RESET_CONFIG','FACTORY_RESET'):
            candidate=dict(self.values)
            for d in DESCRIPTORS:
                if d.valueRef and (id=='FACTORY_RESET' or d.id not in CAL_IDS):candidate[d.valueRef]=d.defaultValue
            self._apply(candidate)
        if id=='FACTORY_RESET':self.themes={'freq':'cyberpunk','mem':'cyberpunk'}
        self.events.append(('action',id))
