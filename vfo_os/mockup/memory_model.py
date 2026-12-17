"""In-memory prototype records and directional navigation."""
from dataclasses import dataclass
import re
from bisect import bisect_left, bisect_right

@dataclass(frozen=True)
class Memory:
    number: int
    rx: int
    tx: int
    description: str = ''
    rit: int = 0
    xit: int = 0
    power: str = 'H'
    split: str = 'off'
    groups: int = 0

    def __post_init__(self):
        if not 0 <= self.number < 800 or not 0 <= self.groups < 2**32 or len(self.description)>10:
            raise ValueError('Invalid memory record')
        object.__setattr__(self,'description',self.description.ljust(10))

    def matches(self,s):
        return (self.rx,self.tx,self.rit,self.xit,self.power,self.split)==(s.frequency_hz,s.tx_frequency_hz,s.rit_hz,s.xit_hz,s.power_level,s.split_mode)

class MemoryBank:
    def __init__(self):
        self.groups = {0:'2M REPEAT',1:'70CM',2:'LOCAL',3:'BOBS GROUP'}
        self.records = {r.number:r for r in (
            Memory(0,144300000,144300000,'2M SSB'),
            Memory(4,144800000,144800000,'APRS',groups=4),
            Memory(8,145200000,145200000,'',groups=1),
            Memory(19,145500000,145500000,'LARRY06887',groups=13),
            Memory(20,145500000,145500000,'2M CALL',groups=1),
            Memory(21,145500000,145500000,'LOW POWER',power='L',groups=1),
            Memory(25,145800000,145800000,'SAT',groups=4),
            Memory(40,432200000,432200000,'70CM SSB',groups=2),
            Memory(41,433400000,433400000,'LOCAL',groups=6),
            Memory(42,433450000,433450000,'',groups=2),
            Memory(43,433500000,433500000,'70CM CALL',groups=2),
            Memory(44,433550000,433550000,'',groups=0))}
        self.filter = 'ALL'
        self.selected = None

    def eligible(self):
        return sorted((r for r in self.records.values() if self.filter=='ALL' or (self.filter=='UNGROUPED' and not r.groups) or (isinstance(self.filter,int) and r.groups & (1<<self.filter))),key=lambda r:(r.rx,r.number))

    def match(self,s):
        r=self.records.get(self.selected)
        if r and r.matches(s): return r
        return next((r for r in sorted(self.records.values(),key=lambda r:r.number) if r.matches(s)),None)

    def navigate(self,tuning,direction,count=1):
        s=tuning.state
        if s.line_tx: return
        rows=self.eligible()
        if not rows: return
        keys=[(r.rx,r.number) for r in rows]
        current=self.match(s)
        key=(s.frequency_hz,current.number if current else (-1 if direction>0 else 800))
        i=bisect_right(keys,key) if direction>0 else bisect_left(keys,key)-1
        if not 0<=i<len(rows): return
        i=max(0,min(len(rows)-1,i+(count-1)*direction))
        r=rows[i]; self.selected=r.number
        s.frequency_hz,s.tx_frequency_hz,s.rit_hz,s.xit_hz,s.power_level,s.split_mode=r.rx,r.tx,r.rit,r.xit,r.power,r.split
        if r.split!='off': s.last_split_mode=r.split
        tuning.scroll_to_cursor()

    def options(self):
        # Build once when the popup opens; group IDs remain stable.
        def natural_key(i):
            parts = re.split(r'([0-9]+)', self.groups[i].strip().casefold())
            return tuple((0, int(p)) if p.isdigit() else (1, p) for p in parts if p), i
        return ['ALL'] + sorted(self.groups, key=natural_key) + ['+ NEW']

    def label(self,key):
        return self.groups[key] if isinstance(key,int) else key
