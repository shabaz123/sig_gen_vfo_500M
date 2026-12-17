"""RF tuning state machine. Frequencies are integer hertz; no GUI dependencies."""
from dataclasses import dataclass

MHZ = 1_000_000
BANDS = [(127*MHZ,169*MHZ),(190*MHZ,339*MHZ),(380*MHZ,509*MHZ)]
VIEW_MIN, VIEW_MAX = 120*MHZ, 510*MHZ
# (visible span in Hz, encoder step in Hz)
ZOOM_LEVELS = [(390*MHZ,10*MHZ),(100*MHZ,1*MHZ),(10*MHZ,100_000),
               (1*MHZ,10_000),(100_000,1_000),(10_000,100)]
# False: add/subtract the step, preserving lower digits within a band.
# True: move to the next directional step boundary (main and split).
NEAREST_ROUND_STEP = False
SCROLL_FRACTION = 0.10
FINE_STEP_HZ = 1
# Human-readable labels, one for each entry in ZOOM_LEVELS.
STEP_LABELS = ['10 MHz', '1 MHz', '100 kHz', '10 kHz', '1 kHz', '100 Hz']
# TFT native coordinates: x, y, width, height
RULER_RECT = (8, 43, 268, 13)
# Overview x/y/width/height; narrow strip above the main ruler.
OVERVIEW_RECT = (8, 36, 268, 3)

@dataclass
class TuningState:
    frequency_hz: int = 225_123_010
    visible_span_hz: int = ZOOM_LEVELS[0][0]
    view_center_hz: int = (VIEW_MIN+VIEW_MAX)//2
    zoom_level: int = 0
    adjustment_mode: str = "normal"
    rit_hz: int = 0
    xit_hz: int = 0
    line_tx: bool = False
    tx_frequency_hz: int = None
    split_mode: str = "off"
    last_split_mode: str = "independent"
    split_edit: bool = False
    candidate_tx_hz: int = 0
    candidate_mode: str = "off"
    candidate_zoom: int = 0
    candidate_fine: bool = False

    def __post_init__(self):
        if self.tx_frequency_hz is None:
            self.tx_frequency_hz = self.frequency_hz

    @property
    def fine_mode(self):
        return self.adjustment_mode == "fine"

    @property
    def trim_mode(self):
        return self.adjustment_mode in ("rit", "xit")

    @property
    def effective_frequency_hz(self):
        return (self.tx_frequency_hz + self.xit_hz if self.line_tx else self.frequency_hz + self.rit_hz)

    output_on: bool = False
    power_level: str = "H"

class TuningController:
    def __init__(self):
        self.state = TuningState()
        assert 0 < SCROLL_FRACTION <= 1
        assert len(STEP_LABELS) == len(ZOOM_LEVELS)
        assert ZOOM_LEVELS and all(0 < step <= span <= VIEW_MAX-VIEW_MIN for span,step in ZOOM_LEVELS)
        assert all(a <= b for a,b in BANDS)
        assert all(BANDS[i][1] < BANDS[i+1][0] for i in range(len(BANDS)-1))
        assert any(a <= self.state.frequency_hz <= b for a,b in BANDS)

    @property
    def edges(self):
        s=self.state
        left=s.view_center_hz-s.visible_span_hz//2
        return left,left+s.visible_span_hz

    def clamp_view(self):
        s=self.state
        half=s.visible_span_hz//2
        s.view_center_hz=max(VIEW_MIN+half,min(VIEW_MAX-(s.visible_span_hz-half),s.view_center_hz))

    def allowed(self, target, direction):
        if direction>0:
            for a,b in BANDS:
                if target<=b: return max(a,target)
            return BANDS[-1][1]
        for a,b in reversed(BANDS):
            if target>=a: return min(b,target)
        return BANDS[0][0]

    def begin_split(self):
        s = self.state
        if s.line_tx: return
        s.split_edit = True
        s.candidate_tx_hz = s.tx_frequency_hz
        s.candidate_mode = s.split_mode
        s.candidate_zoom = next(i for i, (_, step) in enumerate(ZOOM_LEVELS) if step == 1000)
        s.candidate_fine = False

    def cancel_split(self):
        self.state.split_edit = False

    def cycle_split(self):
        s = self.state
        if not s.split_edit or s.line_tx: return
        modes = ("off", "independent", "linked")
        s.candidate_mode = modes[(modes.index(s.candidate_mode)+1)%3]

    def commit_split(self):
        s = self.state
        if not s.split_edit or s.line_tx: return
        mode = s.candidate_mode
        if mode != "off": s.last_split_mode = mode
        if mode == "linked" and s.candidate_tx_hz == s.frequency_hz: mode = "off"
        s.split_mode = mode
        s.tx_frequency_hz = s.frequency_hz if mode == "off" else s.candidate_tx_hz
        s.split_edit = False

    def tune(self, direction, count=1):
        s = self.state
        if direction == 0 or s.line_tx: return
        fine = s.candidate_fine if s.split_edit else s.fine_mode
        zoom = s.candidate_zoom if s.split_edit else s.zoom_level
        step = FINE_STEP_HZ if fine else ZOOM_LEVELS[zoom][1]
        for _ in range(max(0,int(count))):
            old = s.candidate_tx_hz if s.split_edit else s.frequency_hz
            if NEAREST_ROUND_STEP and not fine:
                target = ((old//step)+1)*step if direction>0 else ((old-1)//step)*step
            else:
                target = old+(step if direction>0 else -step)
            target = self.allowed(target,direction)
            if s.split_edit:
                if s.candidate_mode == "off": s.candidate_mode = s.last_split_mode
                s.candidate_tx_hz = target
                continue
            if s.split_mode == "linked":
                delta = s.tx_frequency_hz-old
                # Intersect allowed RX bands with allowed TX bands shifted by delta.
                ranges = sorted((max(a,c-delta),min(b,d-delta)) for a,b in BANDS for c,d in BANDS if max(a,c-delta)<=min(b,d-delta))
                candidates = [max(a,target) for a,b in ranges if b>=target] if direction>0 else [min(b,target) for a,b in ranges if a<=target]
                if not candidates: continue
                target = min(candidates) if direction>0 else max(candidates)
                s.tx_frequency_hz = target+delta
            elif s.split_mode == "off":
                s.tx_frequency_hz = target
            s.frequency_hz = target
            self.scroll_to_cursor()

    def reset_fine_digits(self):
        """Clear the displayed fine digits, without changing RIT/XIT offsets."""
        s = self.state
        if s.line_tx: return
        if s.split_edit:
            if not s.candidate_fine: return
            target = s.candidate_tx_hz // 100 * 100
            if target == s.candidate_tx_hz: return
            if not any(a <= target <= b for a,b in BANDS): return
            s.candidate_tx_hz = target
            if s.candidate_mode == "off": s.candidate_mode = s.last_split_mode
            return
        if not s.fine_mode: return
        target = s.frequency_hz - s.effective_frequency_hz % 100
        if not any(a <= target <= b for a,b in BANDS): return
        if s.split_mode == "linked":
            tx = s.tx_frequency_hz + target - s.frequency_hz
            if not any(a <= tx <= b for a,b in BANDS): return
            s.tx_frequency_hz = tx
        elif s.split_mode == "off":
            s.tx_frequency_hz = target
        s.frequency_hz = target
        self.scroll_to_cursor()

    def scroll_to_cursor(self):
        s=self.state
        left,right=self.edges
        shift=max(1,round(s.visible_span_hz*SCROLL_FRACTION))
        if s.frequency_hz>right:
            n=(s.frequency_hz-right+shift-1)//shift
            s.view_center_hz+=n*shift
        elif s.frequency_hz<left:
            n=(left-s.frequency_hz+shift-1)//shift
            s.view_center_hz-=n*shift
        self.clamp_view()

    def zoom(self, delta):
        s=self.state
        if s.line_tx: return
        if s.split_edit:
            if not s.candidate_fine: s.candidate_zoom = max(0,min(len(ZOOM_LEVELS)-1,s.candidate_zoom+delta))
            return
        level=max(0,min(len(ZOOM_LEVELS)-1,s.zoom_level+delta))
        if level==s.zoom_level: return
        left,_=self.edges
        oldspan=s.visible_span_hz
        span=ZOOM_LEVELS[level][0]
        # Keep cursor at the same normalized horizontal position.
        newleft=s.frequency_hz-((s.frequency_hz-left)*span+oldspan//2)//oldspan
        s.zoom_level=level
        s.visible_span_hz=span
        s.view_center_hz=newleft+span//2
        self.clamp_view()

    def toggle_output(self):
        self.state.output_on = not self.state.output_on

    def toggle_fine(self):
        self.state.adjustment_mode = "normal" if self.state.fine_mode else "fine"

    def cycle_adjustment(self):
        modes = ("normal", "fine", "xit", "rit")
        self.state.adjustment_mode = modes[(modes.index(self.state.adjustment_mode)+1)%4]

    def toggle_line(self):
        self.state.line_tx = not self.state.line_tx

    def adjust_trim(self, delta=0, reset=False):
        s = self.state
        if not s.trim_mode or s.line_tx or s.split_edit: return
        attr = s.adjustment_mode + "_hz"
        setattr(s, attr, 0 if reset else max(-10000, min(10000, getattr(s, attr)+delta)))

def mhz(v):
    return f'{v/MHZ:.6f}'.rstrip('0').rstrip('.')+'M'
