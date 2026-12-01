#!/usr/bin/env python3
"""fm1c2aks.py - an FM1-CPC-Tracker song (FM1C stream) as an Arkos Tracker 3 song (.aks).

    fm1c2aks.py song.fm1c [song.aks] [--dump] [--strict] [-q]

The input is the file written by song_write() (firmware/src/trk/song.c, format 1); it is parsed
here again from the code of song_read(), with its checks, so that nothing of the firmware is needed.
The conversion is the one of firmware/src/trk/at3_compat.c, rule for rule (docs/AT3-MAPPING.md
describes them): the instruments are unrolled into AT3's PSG instrument cells, the tables become
AT3's arpeggios and pitches, the T effects the speed tracks, and so on. What cannot be mapped 1:1 is
counted and printed on stderr (the same categories as at3_report()); --strict makes it an error.
--dump prints the AT3 view as text (the format tests/host/at3_test.c writes), which is how
tests/at3_aks_test.py checks this port against the C one.

WHAT HAS BEEN VERIFIED, AND WHAT HAS NOT
Arkos Tracker 3 could not be run where this was written. The element names, their order, the
numeric encodings, the version ("3.0") and the loader's tolerances come from reading AT3's sources
(source/export/at3/SongExporter.cpp for the writer; source/import/at3/At3SongImporter.cpp,
source/business/song/tool/builder/SubsongBuilder.cpp and the serializers in
source/business/serialization/ for the reader). tests/at3_aks_test.py checks the output with an
independent reader that follows the loader's logic as read from those sources; it is NOT AT3, and a
file may still be refused by AT3 for a reason that reading did not show. Open the result in AT3 and
read its error report before trusting it. The route is experimental.

Choices that no AT3 file decides for us: the subsong is "Main", the dates are 0 (a reproducible
file), the colors are AT3's defaults, a marker is written as its number with a fixed non-zero color
(the reader drops every position if a color is 0), the event tracks are empty.
"""
import argparse
import sys

# ------------------------------------------------------------------ limits of the firmware ---
MAX_ROWS = 128
MAX_INS = 64
NARP = 32
NPIT = 16
MAX_PAT = 256
NCH = 3
MAX_TRK = MAX_PAT * NCH
MAX_ORD = 256
POOL_ROWS = 12288
MACRO_LEN = 48
MACRO_NONE = 0xFF
NOTE_MAX = 128
NOTE_RST = 0xFE
INS_NONE = 0xFF
FX_SLOTS = 4
SONG_FORMAT = 1
NCLK = 5
NSTEREO = 3
CLOCKS = (1000000, 1773400, 2000000, 1789773, 1750000)
CLK_ST = 2
STEREO_MONO, STEREO_ABC, STEREO_ACB = 0, 1, 2
TITLE_LEN, COMMENT_LEN, INS_NAME_LEN, TAB_NAME_LEN = 32, 64, 32, 16

ENV_VOL, ENV_PITCH, ENV_ARP, ENV_NOISE, NENV = 0, 1, 2, 3, 4
ENV_RANGE = {ENV_VOL: (0, 15), ENV_PITCH: (-2048, 2047), ENV_ARP: (-64, 63), ENV_NOISE: (0, 31)}
LINK_NOSOFT, LINK_SOFT, LINK_HARD, LINK_SOFT_TO_HARD, LINK_HARD_TO_SOFT, LINK_SOFT_AND_HARD, NLINK = range(7)

FX_NONE, FX_ARPTAB, FX_ARP3, FX_ARP4, FX_PITCH_DN, FX_FAST_UP, FX_FAST_DN, FX_GLIDE, FX_VOL_IN, FX_VOL_OUT, FX_PTAB, \
    FX_SPEED_INS, FX_PITCH_UP, FX_VOL, FX_SPEED_ARP, FX_SPEED_PIT, FX_RESET, FX_SPEED, FX_NTYPES = range(19)
# hex digits of each effect: song.c's fx_digits(), AT3's EffectUtil::getDigitCount()
FX_DIGITS = (0, 2, 2, 3, 3, 3, 3, 3, 3, 3, 2, 2, 3, 1, 2, 2, 1, 2)

# ------------------------------------------------------------------ AT3's limits and names ---
AT3_NOTE_COUNT = 128
AT3_RST_NOTE = 48
AT3_RST_INSTRUMENT = 0
AT3_MIN_REPLAY_HZ, AT3_MAX_REPLAY_HZ = 5, 5000
AT3_MIN_REF_HZ, AT3_MAX_REF_HZ = 100, 1000
AT3_ARP_MAX = 119
AT3_PITCH_MAX = 0xFFF
AT3_MARKER_COLOR = 0xFF404080
AT3_PATTERN_COLOR = 0xFF808080
AT3_INSTRUMENT_COLOR = 0xFFC0C0C0
AT3_EMPTY_INS_SPEED = 255
AT3_MAX_CELLS = 1024
SAT = 0x100000

IF_TRUNCATED, IF_SPEED_MIXED, IF_RETRIG_LEGATO, IF_ARP_CLAMPED, IF_PITCH_CLAMPED, IF_SHAPE_REMAPPED = 1, 2, 4, 8, 16, 32

AT3_LINK_NAMES = {
    LINK_SOFT: "softwareOnly",
    LINK_HARD: "hardwareOnly",
    LINK_SOFT_TO_HARD: "softwareToHardware",
    LINK_HARD_TO_SOFT: "hardwareToSoftware",
    LINK_SOFT_AND_HARD: "softwareAndHardware",
    LINK_NOSOFT: "noSoftwareNoHardware",
}

AT3_EFFECT_NAMES = {
    FX_ARPTAB: "arpeggioTable",
    FX_ARP3: "arpeggio3Notes",
    FX_ARP4: "arpeggio4Notes",
    FX_PITCH_DN: "pitchDown",
    FX_FAST_UP: "fastPitchUp",
    FX_FAST_DN: "fastPitchDown",
    FX_GLIDE: "pitchGlide",
    FX_VOL_IN: "volumeIn",
    FX_VOL_OUT: "volumeOut",
    FX_PTAB: "pitchTable",
    FX_SPEED_INS: "forceInstrumentSpeed",
    FX_PITCH_UP: "pitchUp",
    FX_VOL: "volume",
    FX_SPEED_ARP: "forceArpeggioSpeed",
    FX_SPEED_PIT: "forcePitchTableSpeed",
    FX_RESET: "reset",
}

# (name, text, where): the order is the one of the AT3_L_* / AT3_I_* categories of at3_compat.h
REPORT = (
    ("INS_ARP", "instrument arpeggio past +-119, clamped", "instrument"),
    ("INS_PITCH", "instrument pitch past +-4095, clamped", "instrument"),
    ("INS_TRUNCATED", "instrument too long once unrolled, truncated", "instrument"),
    ("INS_SPEED_FX", "effect s on envelopes with different speeds", "instrument"),
    ("INS_RETRIG", "retrig on a legato note starts at another tick", "instrument"),
    ("INS_ALONE", "instrument without a note, dropped", "pattern"),
    ("SPEED_CONFLICT", "two different T effects on one row, the last wins", "pattern"),
    ("TABLE", "table value out of range, clamped", "table"),
    ("REF_HZ", "reference frequency out of 100..1000, clamped", ""),
    ("TEMPO", "replay frequency below 5 Hz, raised to 5", ""),
    ("HIGHLIGHT", "row highlights changed to AT3's", ""),
    ("FX_VALUE", "effect value past its AT3 digits, masked", "pattern"),
    ("FX_IGNORED", "effect that AT3's player clears (CellEffectsChecker)", "pattern"),
    ("SPEED_MOVED", "speed track cells made from T effects", "pattern"),
    ("RST_INS", "RST with an instrument: instrument 0", "pattern"),
    ("MARKER", "markers written as names", "position"),
    ("SHAPE", "instruments with hardware shape 0..7 (9 or 15)", "instrument"),
)
(L_INS_ARP, L_INS_PITCH, L_INS_TRUNCATED, L_INS_SPEED_FX, L_INS_RETRIG, L_INS_ALONE, L_SPEED_CONFLICT, L_TABLE, L_REF_HZ,
 L_TEMPO, L_HIGHLIGHT, L_FX_VALUE, L_FX_IGNORED, I_SPEED_MOVED, I_RST_INS, I_MARKER, I_SHAPE) = range(17)
NLOSS = I_SPEED_MOVED
NREPORT = len(REPORT)


def cell_ignored(note, ins, fx):
    """Slots of an AT3 cell's effects that AT3's player clears when it reads the cell: at3_cell_ignored() of
    at3_compat.c, i.e. CellEffectsChecker::checkEffects (business/song/cells/CellEffectsChecker.cpp), rule for rule.
    note, ins: the AT3 cell's note and instrument (-1: none); fx: [(slot, fx type, masked value)]."""
    has_note, has_ins = note >= 0, ins >= 0
    reset_slot = next((f for f, t, _ in fx if t == FX_RESET), -1)
    bad = {f for f, _, _ in fx if f < reset_slot}
    n = dict.fromkeys(("vol", "vslide", "pitch", "ptab", "arp", "reset", "fs_arp", "fs_ins", "fs_pit"), 0)

    def seen(key):
        n[key] += 1
        return n[key] > 1

    for f, t, v in fx:
        zero, rf, glide = v == 0, n["reset"] > 0, t == FX_GLIDE
        if t == FX_RESET:
            err = seen("reset")
        elif t == FX_VOL:
            err = seen("vol") or n["vslide"] > 0 or n["reset"] > 0
        elif t in (FX_VOL_IN, FX_VOL_OUT):
            err = seen("vslide") or (zero and rf)
        elif t in (FX_ARPTAB, FX_ARP3, FX_ARP4):
            err = seen("arp") or n["fs_arp"] > 0 or (zero and rf)
        elif t in (FX_PITCH_UP, FX_PITCH_DN, FX_FAST_UP, FX_FAST_DN, FX_GLIDE):
            err = (seen("pitch") or (zero and rf) or (rf and glide) or (has_note and has_ins and glide) or
                   (has_note and has_ins and zero) or (has_note and not has_ins and zero and glide))
        elif t == FX_PTAB:
            err = seen("ptab") or n["fs_pit"] > 0 or (zero and rf)
        elif t == FX_SPEED_ARP:
            err = seen("fs_arp") or (zero and rf)
        elif t == FX_SPEED_INS:
            err = seen("fs_ins") or (zero and rf)
        elif t == FX_SPEED_PIT:
            err = seen("fs_pit") or (zero and rf)
        else:
            err = False
        if err:
            bad.add(f)
    return bad


class Fm1cError(Exception):
    """The stream is not a song the firmware would accept."""


# ---------------------------------------------------------------------- the FM1C stream ---
class Reader:
    def __init__(self, data):
        self.d = data
        self.p = 0

    def raw(self, n):
        if self.p + n > len(self.d):
            raise Fm1cError("the stream ends too soon")
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def u8(self):
        return self.raw(1)[0]

    def i8(self):
        v = self.u8()
        return v - 256 if v >= 128 else v

    def u16(self):
        b = self.raw(2)
        return b[0] | b[1] << 8

    def i16(self):
        v = self.u16()
        return v - 65536 if v >= 32768 else v


def cstr(b):
    """A fixed-size C string field: the last byte is forced to 0, the text stops at the first 0."""
    b = b[:len(b) - 1]
    z = b.find(b"\0")
    if z >= 0:
        b = b[:z]
    return b.decode("latin-1")


def fx_type(fx):
    t = fx >> 12
    if t:
        return t
    if not fx & 0x0800:
        return FX_NONE
    t = FX_RESET + ((fx >> 8) & 7)
    return t if t < FX_NTYPES else FX_NONE


def fx_value(fx):
    t = fx_type(fx)
    if t == FX_NONE:
        return 0
    return fx & 0xFFF if t < FX_RESET else fx & 0xFF


class Env:
    __slots__ = ("len", "loop", "speed", "v")

    def __init__(self):
        self.len = 0
        self.loop = MACRO_NONE
        self.speed = 0
        self.v = []


class Ins:
    """ins_t: ins_init()'s defaults, then what the stream says."""

    def __init__(self):
        self.name = ""
        self.use_hw = 0
        self.retrig = 0
        self.mode = LINK_SOFT
        self.hw_ratio = 0
        self.hw_arp = 0
        self.hw_pitch = 0
        self.hw_shape = 8
        self.hw_period = 0
        self.speed = 0
        self.env = [Env() for _ in range(NENV)]

    def blank(self):
        return not (self.name or self.use_hw or self.mode != LINK_SOFT or any(e.len for e in self.env))


class Tab:
    def __init__(self):
        self.name = ""
        self.env = Env()


class Cell:
    __slots__ = ("note", "ins", "fx")

    def __init__(self):
        self.note = 0
        self.ins = INS_NONE
        self.fx = [(FX_NONE, 0)] * FX_SLOTS

    def empty(self):
        return not self.note and self.ins == INS_NONE and all(t == FX_NONE for t, _ in self.fx)


class Song:
    pass


def read_env(r, kind):
    e = Env()
    n = r.u8()
    if n > MACRO_LEN:
        raise Fm1cError("an envelope longer than %d" % MACRO_LEN)
    if n:
        e.loop = r.u8()
        e.speed = r.u8()
        e.v = [r.i16() for _ in range(n)]
    e.len = n
    if n == 0 or (e.loop != MACRO_NONE and e.loop >= n):
        e.loop = MACRO_NONE
    lo, hi = ENV_RANGE[kind]
    e.v = [min(max(v, lo), hi) for v in e.v]
    return e


def read_ins(r):
    i = Ins()
    i.name = cstr(r.raw(INS_NAME_LEN))
    fl = r.u8()
    i.use_hw = fl & 1
    i.retrig = fl >> 1 & 1
    i.mode = r.u8()
    if i.mode >= NLINK:
        raise Fm1cError("an instrument with an unknown link mode")
    i.hw_ratio = r.u8() & 7
    i.hw_arp = r.i8()
    i.hw_pitch = r.i16()
    i.hw_shape = r.u8() & 15
    i.hw_period = r.u16()
    i.speed = r.u8()
    i.env = [read_env(r, k) for k in range(NENV)]
    return i


def read_tab(r, kind):
    t = Tab()
    t.name = cstr(r.raw(TAB_NAME_LEN))
    t.env = read_env(r, kind)
    return t


def read_song(data):
    """The FM1C stream as a Song, with song_read()'s checks; raises Fm1cError."""
    r = Reader(data)
    if r.raw(4) != b"FM1C" or r.u8() != SONG_FORMAT:
        raise Fm1cError("not an FM1C stream (format %d)" % SONG_FORMAT)
    s = Song()
    s.ins = [Ins() for _ in range(MAX_INS)]
    s.ins[0].name = "EMPTY"
    s.ins[0].mode = LINK_NOSOFT
    s.arp = [Tab() for _ in range(NARP)]
    s.pit = [Tab() for _ in range(NPIT)]
    s.title = cstr(r.raw(TITLE_LEN))
    s.author = cstr(r.raw(TITLE_LEN))
    s.comment = cstr(r.raw(COMMENT_LEN))
    s.rows = r.u8()
    s.speed = r.u8()
    s.tempo = r.u16()
    s.clock = r.u8()
    s.stereo = r.u8()
    s.ref_hz = r.u16()
    s.hl = [r.u8(), r.u8()]
    s.nord = r.u16()
    s.loop = r.u16()
    if (s.rows < 1 or s.rows > MAX_ROWS or s.speed < 1 or s.tempo < 1 or s.tempo > 300 or s.clock >= NCLK
            or s.stereo >= NSTEREO or s.ref_hz < 100 or s.ref_hz > 1000 or s.nord < 1 or s.nord > MAX_ORD
            or s.loop >= s.nord):
        raise Fm1cError("a header value out of range")
    for _ in range(r.u16()):
        idx = r.u8()
        if idx < 1 or idx >= MAX_INS:
            raise Fm1cError("an instrument index out of range")
        s.ins[idx] = read_ins(r)
    for _ in range(r.u8()):
        idx = r.u8()
        if idx < 1 or idx >= NARP:
            raise Fm1cError("an arpeggio table index out of range")
        s.arp[idx] = read_tab(r, ENV_ARP)
    for _ in range(r.u8()):
        idx = r.u8()
        if idx < 1 or idx >= NPIT:
            raise Fm1cError("a pitch table index out of range")
        s.pit[idx] = read_tab(r, ENV_PITCH)
    s.ord = []
    for _ in range(s.nord):
        pat = r.u8()
        height = r.u8()
        if height > s.rows:
            height = 0
        s.ord.append({"pat": pat, "height": height, "transpose": [r.i8() for _ in range(NCH)], "marker": r.u8()})
    s.pat_trk = [[p * NCH + ch for ch in range(NCH)] for p in range(MAX_PAT)]
    for _ in range(r.u16()):
        p = r.u8()
        for ch in range(NCH):
            t = r.u16()
            if t >= MAX_TRK:
                raise Fm1cError("a track index out of range")
            s.pat_trk[p][ch] = t
    s.trk = {}
    pool_used = 0
    for _ in range(r.u16()):
        t = r.u16()
        if t >= MAX_TRK or t in s.trk or pool_used + s.rows > POOL_ROWS:
            raise Fm1cError("a track index out of range, twice, or too many rows")
        pool_used += s.rows
        cells = [Cell() for _ in range(s.rows)]
        s.trk[t] = cells
        row = 0
        while True:
            m = r.u8()
            if m == 0x40:
                break
            if m & 0x80:
                row += (m & 0x7F) + 1
                continue
            if m & 0x40 or row >= s.rows:
                raise Fm1cError("a bad row record")
            c = cells[row]
            if m & 1:
                c.note = r.u8()
                if c.note > NOTE_MAX and c.note != NOTE_RST:
                    c.note = 0
            if m & 2:
                c.ins = r.u8()
                if c.ins >= MAX_INS:
                    c.ins = INS_NONE
            fx = list(c.fx)
            for f in range(FX_SLOTS):
                if m & (4 << f):
                    raw = r.u16()
                    fx[f] = (fx_type(raw), fx_value(raw))
            c.fx = fx
            row += 1
    if r.u8() != 0xEE:
        raise Fm1cError("the end marker is missing")
    return s


# ---------------------------------------------------------------- the player's instrument ---
def s16(v):
    v &= 0xFFFF
    return v - 65536 if v >= 32768 else v


def clampi(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def ins_link(i):
    if not i.use_hw:
        return LINK_NOSOFT if i.mode == LINK_NOSOFT else LINK_SOFT
    return i.mode if LINK_HARD <= i.mode < NLINK else LINK_SOFT_TO_HARD


def ins_hw_shape(shape):
    shape &= 15
    return 9 if shape < 4 else 15 if shape < 8 else shape


def env_value(e, kind, idx):
    if e.len == 0:
        return 15 if kind == ENV_VOL else 0
    lo, hi = ENV_RANGE[kind]
    return clampi(e.v[clampi(idx, 0, e.len - 1)], lo, hi)


def ins_env_speed(i, kind):
    return i.speed if i.speed else i.env[kind].speed


class PlayerCell:
    """ins_cell_t: what the player takes from an instrument at one tick."""
    __slots__ = ("link", "vol", "noise", "shape", "ratio", "retrig", "force_hw", "hw_period", "sw_arp", "sw_pitch",
                 "hw_arp", "hw_pitch")

    def __init__(self):
        for k in self.__slots__:
            setattr(self, k, 0)


def ins_cell(i, vpos, apos, ppos, npos):
    """ins_cell() of firmware/src/trk/ins.c."""
    link = ins_link(i)
    vol = env_value(i.env[ENV_VOL], ENV_VOL, vpos)
    arp = env_value(i.env[ENV_ARP], ENV_ARP, apos)
    pit = env_value(i.env[ENV_PITCH], ENV_PITCH, ppos)
    c = PlayerCell()
    c.noise = env_value(i.env[ENV_NOISE], ENV_NOISE, npos)
    c.shape = ins_hw_shape(i.hw_shape)
    c.ratio = i.hw_ratio & 7
    c.retrig = 1 if i.retrig else 0
    if link in (LINK_NOSOFT, LINK_SOFT):
        c.vol, c.sw_arp, c.sw_pitch = vol, arp, pit
    elif link == LINK_SOFT_TO_HARD:
        c.sw_arp, c.sw_pitch, c.hw_pitch = arp, pit, i.hw_pitch
    elif link == LINK_SOFT_AND_HARD:
        c.sw_arp, c.sw_pitch, c.hw_arp, c.hw_pitch = arp, pit, i.hw_arp, i.hw_pitch
    else:
        c.hw_arp = s16(i.hw_arp + arp)
        c.hw_pitch = s16(i.hw_pitch + pit)
    if link >= LINK_HARD:
        c.vol = 16
        if vol == 0:
            link = LINK_NOSOFT
            c.vol = 0
        elif i.hw_period and link != LINK_SOFT_TO_HARD:
            c.force_hw = 1
            c.hw_period = i.hw_period
    c.link = link
    return c


# ------------------------------------------------------------------ the unrolled instrument ---
def gcd(a, b):
    while b:
        a, b = b, a % b
    return a


def lcm_sat(a, b):
    q = a // gcd(a, b)
    return SAT if q > SAT // b else q * b


def loop_ok(e):
    return e.len != 0 and e.loop != MACRO_NONE and e.loop < e.len


class Plan:
    """plan() of at3_compat.c: how the four envelopes become one list of cells."""

    def __init__(self, i):
        sp = [ins_env_speed(i, k) + 1 for k in range(NENV)]
        vol = i.env[ENV_VOL]
        rel = [i.env[k].len > 1 or (k == ENV_VOL and i.env[k].len == 1 and not loop_ok(i.env[k])) for k in range(NENV)]
        g = 0
        for k in range(NENV):
            if rel[k]:
                g = gcd(g, sp[k]) if g else sp[k]
        if not g:
            g = sp[ENV_VOL] if vol.len else 1
        self.g = g
        self.d = [sp[k] // g if rel[k] else 1 for k in range(NENV)]
        self.mixed = any(d != 1 for d in self.d)
        self.ends = bool(vol.len) and not loop_ok(vol)
        if self.ends:
            self.full = self.d[ENV_VOL] * vol.len
            self.loop_start = 0
        else:
            pre, per = 0, 1
            for k in range(NENV):
                e = i.env[k]
                if not rel[k]:
                    continue
                if loop_ok(e):
                    pre = max(pre, self.d[k] * e.loop)
                    per = lcm_sat(per, self.d[k] * (e.len - e.loop))
                else:
                    pre = max(pre, self.d[k] * (e.len - 1))
            self.loop_start = pre
            self.full = pre + per
        self.retrig_ok = (not i.retrig) or (sp[ENV_VOL] == g if vol.len else g == 1)


def env_pos(e, d, i):
    if e.len < 2:
        return 0
    s = i // d
    if loop_ok(e):
        return s if s < e.loop else e.loop + (s - e.loop) % (e.len - e.loop)
    return min(s, e.len - 1)


def split_arp(v):
    """An arpeggio as AT3's note in the octave (0..11) and octave; the flag says it was clamped."""
    fl = 0
    if v > AT3_ARP_MAX or v < -AT3_ARP_MAX:
        v = clampi(v, -AT3_ARP_MAX, AT3_ARP_MAX)
        fl = IF_ARP_CLAMPED
    o = v // 12
    return v - 12 * o, o, fl


def pitch_of(v):
    if v > AT3_PITCH_MAX or v < -AT3_PITCH_MAX:
        return clampi(v, -AT3_PITCH_MAX, AT3_PITCH_MAX), IF_PITCH_CLAMPED
    return v, 0


class At3Cell:
    """AT3's PsgInstrumentCell, with the names of its XML elements."""
    FIELDS = ("link", "volume", "noise", "primary_period", "primary_arp_note", "primary_arp_octave", "primary_pitch",
              "ratio", "hardware_envelope", "secondary_period", "secondary_arp_note", "secondary_arp_octave",
              "secondary_pitch", "retrig")
    __slots__ = FIELDS

    def __init__(self):
        self.link = LINK_NOSOFT
        for k in self.FIELDS[1:]:
            setattr(self, k, 0)
        self.ratio = 4
        self.hardware_envelope = 8


def convert(c):
    """convert() of at3_compat.c: an ins_cell_t as an AT3 cell; returns (cell, clamp flags)."""
    o = At3Cell()
    fl = 0
    o.noise = c.noise
    if c.link in (LINK_SOFT, LINK_NOSOFT):
        o.link = c.link
        o.volume = c.vol
        if c.link == LINK_SOFT:
            o.primary_arp_note, o.primary_arp_octave, f = split_arp(c.sw_arp)
            o.primary_pitch, f2 = pitch_of(c.sw_pitch)
            fl |= f | f2
    elif c.link == LINK_SOFT_TO_HARD:
        o.link = LINK_SOFT_TO_HARD
        o.primary_arp_note, o.primary_arp_octave, f = split_arp(c.sw_arp)
        o.primary_pitch, f2 = pitch_of(c.sw_pitch)
        o.secondary_pitch, f3 = pitch_of(c.hw_pitch)
        fl |= f | f2 | f3
        o.ratio = c.ratio
        o.hardware_envelope = c.shape
    elif c.link == LINK_SOFT_AND_HARD:
        o.link = LINK_SOFT_AND_HARD
        o.primary_arp_note, o.primary_arp_octave, f = split_arp(c.sw_arp)
        o.primary_pitch, f2 = pitch_of(c.sw_pitch)
        o.secondary_period = c.hw_period if c.force_hw else 0
        o.secondary_arp_note, o.secondary_arp_octave, f3 = split_arp(c.hw_arp)
        o.secondary_pitch, f4 = pitch_of(c.hw_pitch)
        fl |= f | f2 | f3 | f4
        o.hardware_envelope = c.shape
    else:
        o.link = c.link
        o.primary_period = c.hw_period if c.force_hw else 0
        o.primary_arp_note, o.primary_arp_octave, f = split_arp(c.hw_arp)
        o.primary_pitch, f2 = pitch_of(c.hw_pitch)
        fl |= f | f2
        if c.link == LINK_HARD_TO_SOFT:
            o.ratio = c.ratio
        o.hardware_envelope = c.shape
    return o, fl


class InsInfo:
    __slots__ = ("name", "hole", "speed", "looping", "retrig", "length", "loop_start", "end", "full_length", "flags")


def hole_ins_info():
    n = InsInfo()
    n.name, n.hole, n.speed, n.looping, n.retrig = "Empty", 1, AT3_EMPTY_INS_SPEED, 1, 0
    n.length, n.loop_start, n.end, n.full_length, n.flags = 1, 0, 0, 1, 0
    return n


class ExprInfo:
    __slots__ = ("name", "hole", "speed", "shift", "length", "loop_start", "end", "clamped", "values")


# ----------------------------------------------------------------------- the AT3 view ---
class At3View:
    """The Song as AT3 describes it: the Python twin of at3_compat.c (same names, same results)."""

    def __init__(self, song):
        self.s = song
        self.used = {c.ins for cells in song.trk.values() for c in cells if c.ins < MAX_INS}
        self._ins = {}

    # --- expressions
    def expr_tab(self, is_arp, index):
        if index < 1 or index >= (NARP if is_arp else NPIT):
            return None
        t = (self.s.arp if is_arp else self.s.pit)[index]
        return t if t.env.len else None

    def expression_count(self, is_arp):
        for i in range((NARP if is_arp else NPIT) - 1, 0, -1):
            if self.expr_tab(is_arp, i):
                return i + 1
        return 1

    def expression(self, is_arp, index):
        lim = AT3_ARP_MAX if is_arp else AT3_PITCH_MAX
        t = self.expr_tab(is_arp, index)
        x = ExprInfo()
        if not t:
            x.name, x.hole, x.speed, x.shift, x.length, x.loop_start, x.end, x.clamped, x.values = \
                "Empty", 1, 0, 0, 1, 0, 0, 0, [0]
            return x
        e = t.env
        x.name, x.hole, x.speed, x.shift, x.length = t.name, 0, e.speed, 0, e.len
        x.end = e.len - 1
        x.loop_start = e.loop if loop_ok(e) else x.end
        x.clamped = 1 if any(abs(v) > lim for v in e.v) else 0
        x.values = [clampi(v, -lim, lim) for v in e.v]
        return x

    # --- instruments
    def ins_exported(self, i):
        return 1 <= i < MAX_INS and (i in self.used or not self.s.ins[i].blank())

    def ins_count(self):
        for i in range(MAX_INS - 1, 0, -1):
            if self.ins_exported(i):
                return i + 1
        return 1

    def instrument(self, i):
        """(info, cells) of AT3's instrument i; a hole is AT3's empty instrument."""
        if i in self._ins:
            return self._ins[i]
        if i == 0 or not self.ins_exported(i):
            r = (hole_ins_info(), [At3Cell()])
        else:
            r = self._unroll(self.s.ins[i])
        self._ins[i] = r
        return r

    def _unroll(self, ins):
        p = Plan(ins)
        n = InsInfo()
        n.name, n.hole, n.speed, n.retrig, n.full_length = ins.name, 0, p.g - 1, 1 if ins.retrig else 0, p.full
        n.length = min(p.full, AT3_MAX_CELLS)
        n.end = n.length - 1
        n.looping = 0 if p.ends else 1
        n.loop_start = 0 if p.ends else min(p.loop_start, n.end)
        n.flags = 0
        if p.full > AT3_MAX_CELLS:
            n.flags |= IF_TRUNCATED
        if p.mixed:
            n.flags |= IF_SPEED_MIXED
        if not p.retrig_ok:
            n.flags |= IF_RETRIG_LEGATO
        if ins_link(ins) >= LINK_HARD and (ins.hw_shape & 15) < 8:
            n.flags |= IF_SHAPE_REMAPPED
        cells = []
        for k in range(n.length):
            pc = ins_cell(ins, env_pos(ins.env[ENV_VOL], p.d[ENV_VOL], k), env_pos(ins.env[ENV_ARP], p.d[ENV_ARP], k),
                          env_pos(ins.env[ENV_PITCH], p.d[ENV_PITCH], k), env_pos(ins.env[ENV_NOISE], p.d[ENV_NOISE], k))
            c, fl = convert(pc)
            n.flags |= fl
            cells.append(c)
        return n, cells

    # --- tracks
    def cell(self, trk, row):
        """(present, note, instrument, [(slot, fx type, value)]) of AT3's cell; present: not empty for AT3."""
        cells = self.s.trk.get(trk)
        if cells is None or row < 0 or row >= self.s.rows:
            return False, -1, -1, []
        c = cells[row]
        note = ins = -1
        if c.note == NOTE_RST:
            note, ins = AT3_RST_NOTE, AT3_RST_INSTRUMENT
        elif 1 <= c.note <= NOTE_MAX:
            note = c.note - 1
            ins = c.ins if c.ins < MAX_INS else -1
        fx = [(f, t, v & ((1 << 4 * FX_DIGITS[t]) - 1)) for f, (t, v) in enumerate(c.fx)
              if t != FX_NONE and t != FX_SPEED and t < FX_NTYPES]
        return note >= 0 or bool(fx), note, ins, fx

    def track_used(self, trk):
        return any(self.cell(trk, r)[0] for r in range(self.s.rows))

    def speed(self, pat, row):
        v = 0
        for ch in range(NCH):
            cells = self.s.trk.get(self.s.pat_trk[pat][ch])
            if cells is None or row >= self.s.rows:
                continue
            for t, val in cells[row].fx:
                if t == FX_SPEED and val >= 1:
                    v = val
        return v

    # --- positions, patterns, song
    def position(self, pos):
        o = self.s.ord[pos]
        h = o["height"]
        return {"pattern": o["pat"], "height": self.s.rows if h < 1 or h > self.s.rows else h,
                "transpose": list(o["transpose"]), "marker": o["marker"]}

    def pattern(self, p):
        tr, lk = [], []
        for ch in range(NCH):
            own = p * NCH + ch
            tr.append(own)
            lk.append(self.s.pat_trk[p][ch] if self.s.pat_trk[p][ch] != own else -1)
        return {"track": tr, "linked": lk, "speed_track": p, "event_track": p}

    def trk_empty(self, t):
        cells = self.s.trk.get(t)
        return cells is None or all(c.empty() for c in cells)

    def pattern_count(self):
        n = max([1] + [o["pat"] + 1 for o in self.s.ord])
        for p in range(n, MAX_PAT):
            if not all(self.trk_empty(t) for t in self.s.pat_trk[p]):
                n = p + 1
        return n

    def highlights(self):
        exact = True
        h0, h1 = self.s.hl
        if h0 < 1:
            h0 = 4
            exact = False
        if h1 >= 2 * h0:
            sec = h1 // h0
            exact = exact and h1 % h0 == 0
        else:
            sec = 4
            exact = False
        return h0, sec, exact

    def song(self):
        s = self.s
        h0, sec, _ = self.highlights()
        np_ = self.pattern_count()
        tracks = max([np_ * NCH] + [s.pat_trk[p][ch] + 1 for p in range(np_) for ch in range(NCH)])
        return {
            "psg_type": "ym" if s.clock == CLK_ST else "ay",
            "psg_frequency_hz": CLOCKS[s.clock],
            "reference_hz": clampi(s.ref_hz, AT3_MIN_REF_HZ, AT3_MAX_REF_HZ),
            "replay_hz": clampi(s.tempo, AT3_MIN_REPLAY_HZ, AT3_MAX_REPLAY_HZ),
            "mixing_output": "ABC" if s.stereo == STEREO_ABC else "ACB" if s.stereo == STEREO_ACB else "center",
            "initial_speed": s.speed,
            "highlight": h0,
            "secondary_highlight": sec,
            "loop_start": s.loop if s.loop < s.nord else 0,
            "end_position": s.nord - 1,
            "positions": s.nord,
            "patterns": np_,
            "tracks": tracks,
            "instruments": self.ins_count(),
            "arpeggios": self.expression_count(True),
            "pitches": self.expression_count(False),
        }

    # --- what cannot be mapped 1:1
    def report(self):
        """(count[NREPORT], first[NREPORT]): at3_report() of at3_compat.c."""
        s = self.s
        count = [0] * NREPORT
        first = [-1] * NREPORT

        def note(cat, where):
            if not count[cat]:
                first[cat] = where
            count[cat] += 1

        if s.ref_hz < AT3_MIN_REF_HZ or s.ref_hz > AT3_MAX_REF_HZ:
            note(L_REF_HZ, 0)
        if s.tempo < AT3_MIN_REPLAY_HZ:
            note(L_TEMPO, 0)
        if not self.highlights()[2]:
            note(L_HIGHLIGHT, 0)
        for i, o in enumerate(s.ord):
            if o["marker"]:
                note(I_MARKER, i)
        uses_s = False
        seen = set()
        for p in range(self.pattern_count()):
            for row in range(s.rows):
                speed = 0
                conflict = False
                for ch in range(NCH):
                    cells = s.trk.get(s.pat_trk[p][ch])
                    if cells is None:
                        continue
                    for t, v in cells[row].fx:
                        if t == FX_SPEED and v >= 1:
                            conflict = conflict or (speed != 0 and speed != v)
                            speed = v
                if speed:
                    note(I_SPEED_MOVED, p)
                if conflict:
                    note(L_SPEED_CONFLICT, p)
            for ch in range(NCH):
                k = s.pat_trk[p][ch]
                if k in seen:
                    continue
                seen.add(k)
                cells = s.trk.get(k)
                if cells is None:
                    continue
                for row, c in enumerate(cells):
                    _, an, ai, afx = self.cell(k, row)
                    for _ in cell_ignored(an, ai, afx):
                        note(L_FX_IGNORED, p)
                    if c.note == 0 and c.ins != INS_NONE:
                        note(L_INS_ALONE, p)
                    if c.note == NOTE_RST and c.ins != INS_NONE:
                        note(I_RST_INS, p)
                    if any(t == FX_SPEED_INS for t, _ in c.fx):
                        uses_s = True
                    if any(t != FX_NONE and t < FX_NTYPES and v >> 4 * FX_DIGITS[t] for t, v in c.fx):
                        note(L_FX_VALUE, p)
        for i in range(1, MAX_INS):
            if not self.ins_exported(i):
                continue
            fl = self.instrument(i)[0].flags
            if fl & IF_ARP_CLAMPED:
                note(L_INS_ARP, i)
            if fl & IF_PITCH_CLAMPED:
                note(L_INS_PITCH, i)
            if fl & IF_TRUNCATED:
                note(L_INS_TRUNCATED, i)
            if fl & IF_SPEED_MIXED and uses_s:
                note(L_INS_SPEED_FX, i)
            if fl & IF_RETRIG_LEGATO:
                note(L_INS_RETRIG, i)
            if fl & IF_SHAPE_REMAPPED:
                note(I_SHAPE, i)
        for is_arp in (0, 1):
            for i in range(1, NARP if is_arp else NPIT):
                if self.expression(bool(is_arp), i).clamped:
                    note(L_TABLE, i if is_arp else 100 + i)
        return count, first

    # --- the text of tests/host/at3_test.c's dump_view()
    def dump(self):
        a = self.song()
        out = ["song %s %d %d %d %s %d %d %d %d %d %d %d %d %d %d %d" % (
            a["psg_type"], a["psg_frequency_hz"], a["reference_hz"], a["replay_hz"], a["mixing_output"], a["initial_speed"],
            a["highlight"], a["secondary_highlight"], a["loop_start"], a["end_position"], a["positions"], a["patterns"],
            a["tracks"], a["instruments"], a["arpeggios"], a["pitches"])]
        for i in range(a["instruments"]):
            n, cells = self.instrument(i)
            out.append("ins %d %d %d %d %d %d %d %d %d %d %s" % (
                i, n.hole, n.speed, n.looping, n.retrig, n.length, n.loop_start, n.end, n.full_length, n.flags, n.name))
            for c in cells:
                out.append("c %s %d %d %d %d %d %d %d %d %d %d %d %d %d" % (
                    (AT3_LINK_NAMES[c.link],) + tuple(getattr(c, k) for k in At3Cell.FIELDS[1:])))
        for is_arp in (True, False):
            for i in range(a["arpeggios"] if is_arp else a["pitches"]):
                x = self.expression(is_arp, i)
                out.append("expr %s %d %d %d %d %d %d %d %d %s" % (
                    "a" if is_arp else "p", i, x.hole, x.speed, x.shift, x.length, x.loop_start, x.end, x.clamped, x.name))
                out.append("v" + "".join(" %d" % v for v in x.values))
        for i in range(a["positions"]):
            p = self.position(i)
            out.append("pos %d %d %d %d %d %d %d" % ((i, p["pattern"], p["height"]) + tuple(p["transpose"]) + (p["marker"],)))
        for i in range(a["patterns"]):
            p = self.pattern(i)
            out.append("pat %d %d %d %d %d %d %d %d %d" % ((i,) + tuple(p["track"]) + tuple(p["linked"]) + (i, i)))
        for t in range(a["tracks"]):
            if not self.track_used(t):
                continue
            out.append("trk %d" % t)
            for r in range(self.s.rows):
                present, note_, ins, fx = self.cell(t, r)
                if present:
                    ign = sum(1 << f for f in cell_ignored(note_, ins, fx))
                    out.append("r %d %d %d %d" % (r, note_, ins, len(fx)) +
                               "".join(" %d:%s:%d" % (f, AT3_EFFECT_NAMES[ty], v) for f, ty, v in fx) +
                               (" ign:%d" % ign if ign else ""))
        for p in range(a["patterns"]):
            cells = [(r, self.speed(p, r)) for r in range(self.s.rows) if self.speed(p, r)]
            if cells:
                out.append("spd %d" % p + "".join(" %d:%d" % (r, val) for r, val in cells))
        count, _ = self.report()
        out.append("report" + "".join(" %d" % n for n in count))
        return "\n".join(out) + "\n"


# --------------------------------------------------------------------------- the .aks ---
def xml_text(v):
    """A value as the text of an element: AT3 writes true/false and decimal numbers."""
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    out = []
    for ch in str(v):
        o = ord(ch)
        if ch == "&":
            out.append("&amp;")
        elif ch == "<":
            out.append("&lt;")
        elif ch == ">":
            out.append("&gt;")
        elif ch == '"':
            out.append("&quot;")
        elif ch == "'":
            out.append("&apos;")
        elif o < 32 or 0x7F <= o < 0xA0:
            out.append("?")
        else:
            out.append(ch)
    return "".join(out)


class Xml:
    def __init__(self):
        self.lines = []
        self.depth = 0

    def open(self, tag, attrs=""):
        self.lines.append("  " * self.depth + "<" + tag + attrs + ">")
        self.depth += 1

    def close(self, tag):
        self.depth -= 1
        self.lines.append("  " * self.depth + "</" + tag + ">")

    def leaf(self, tag, value):
        self.lines.append("  " * self.depth + "<" + tag + ">" + xml_text(value) + "</" + tag + ">")

    def text(self):
        return '<?xml version="1.0" encoding="UTF-8"?>\n' + "\n".join(self.lines) + "\n"


ROOT_ATTRS = (' xmlns:aks="https://www.julien-nevo.com/arkostracker/ArkosTrackerSong"'
              ' xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"'
              ' xsi:schemaLocation="https://www.julien-nevo.com/arkostracker/schema/at3"')


def marker_name(m):
    return str(m) if m else ""


def to_aks(song):
    """The song as the text of an .aks file, in the order of AT3's SongExporter."""
    v = At3View(song)
    a = v.song()
    x = Xml()
    x.open("song", ROOT_ATTRS)
    x.leaf("formatVersion", "3.0")
    x.leaf("title", song.title)
    x.leaf("author", song.author)
    x.leaf("composer", "")
    x.leaf("comment", song.comment)
    x.leaf("creationDateMs", 0)
    x.leaf("modificationDateMs", 0)

    x.open("instruments")
    for i in range(a["instruments"]):
        n, cells = v.instrument(i)
        x.open("instrument")
        x.leaf("name", n.name)
        x.leaf("colorArgb", AT3_INSTRUMENT_COLOR)
        x.leaf("type", "psg")
        x.leaf("speed", n.speed)
        x.leaf("isRetrig", bool(n.retrig))
        x.leaf("loopStartIndex", n.loop_start)
        x.leaf("endIndex", n.end)
        x.leaf("isLooping", bool(n.looping))
        x.leaf("isSfxExported", True)
        x.open("cells")
        for c in cells:
            x.open("cell")
            x.leaf("volume", c.volume)
            x.leaf("noise", c.noise)
            x.leaf("primaryPeriod", c.primary_period)
            x.leaf("primaryArpeggioNoteInOctave", c.primary_arp_note)
            x.leaf("primaryArpeggioOctave", c.primary_arp_octave)
            x.leaf("primaryPitch", c.primary_pitch)
            x.leaf("link", AT3_LINK_NAMES[c.link])
            x.leaf("ratio", c.ratio)
            x.leaf("hardwareEnvelope", c.hardware_envelope)
            x.leaf("secondaryPeriod", c.secondary_period)
            x.leaf("secondaryArpeggioNoteInOctave", c.secondary_arp_note)
            x.leaf("secondaryArpeggioOctave", c.secondary_arp_octave)
            x.leaf("secondaryPitch", c.secondary_pitch)
            x.leaf("isRetrig", bool(c.retrig))
            x.close("cell")
        x.close("cells")
        x.close("instrument")
    x.close("instruments")

    for is_arp, root in ((True, "arpeggios"), (False, "pitches")):
        x.open(root)
        for i in range(a[root]):
            e = v.expression(is_arp, i)
            x.open("expression")
            x.leaf("name", e.name)
            x.leaf("isArpeggio", is_arp)
            x.leaf("speed", e.speed)
            x.leaf("shift", e.shift)
            x.leaf("loopStartIndex", e.loop_start)
            x.leaf("endIndex", e.end)
            x.open("values")
            for val in e.values:
                x.leaf("value", val)
            x.close("values")
            x.close("expression")
        x.close(root)

    x.open("subsongs")
    x.open("subsong")
    x.leaf("title", "Main")
    x.leaf("initialSpeed", a["initial_speed"])
    x.leaf("digiChannel", 1)
    x.leaf("highlightSpacing", a["highlight"])
    x.leaf("secondaryHighlight", a["secondary_highlight"])
    x.leaf("loopStartPosition", a["loop_start"])
    x.leaf("endPosition", a["end_position"])
    x.leaf("replayFrequencyHz", "%.1f" % a["replay_hz"])
    x.open("psgs")
    x.open("psg")
    x.leaf("type", a["psg_type"])
    x.leaf("frequencyHz", a["psg_frequency_hz"])
    x.leaf("referenceFrequencyHz", "%.1f" % a["reference_hz"])
    x.leaf("samplePlayerFrequencyHz", 8000)
    x.leaf("mixingOutput", a["mixing_output"])
    x.close("psg")
    x.close("psgs")

    x.open("tracks")
    for t in range(a["tracks"]):
        if not v.track_used(t):
            continue
        x.open("track")
        x.leaf("index", t)
        for r in range(song.rows):
            present, note, ins, fx = v.cell(t, r)
            if not present:
                continue
            x.open("cell")
            x.leaf("index", r)
            if note >= 0:
                x.leaf("note", note)
                if ins >= 0:
                    x.leaf("instrument", ins)
            for slot, ty, val in fx:
                x.open("effect")
                x.leaf("index", slot)
                x.leaf("name", AT3_EFFECT_NAMES[ty])
                x.leaf("logicalValue", val)
                x.close("effect")
            x.close("cell")
        x.close("track")
    x.close("tracks")

    x.open("speedTracks")
    for p in range(a["patterns"]):
        rows = [(r, v.speed(p, r)) for r in range(song.rows) if v.speed(p, r)]
        if not rows:
            continue
        x.open("speedTrack")
        x.leaf("index", p)
        for r, val in rows:
            x.open("cell")
            x.leaf("index", r)
            x.leaf("value", val)
            x.close("cell")
        x.close("speedTrack")
    x.close("speedTracks")
    x.open("eventTracks")
    x.close("eventTracks")

    x.open("positions")
    for i in range(a["positions"]):
        p = v.position(i)
        x.open("position")
        x.leaf("patternIndex", p["pattern"])
        x.leaf("height", p["height"])
        x.leaf("markerName", marker_name(p["marker"]))
        x.leaf("markerColor", AT3_MARKER_COLOR)
        x.open("transpositions")
        for ch, t in enumerate(p["transpose"]):
            if t:
                x.open("transposition")
                x.leaf("channel", ch)
                x.leaf("value", t)
                x.close("transposition")
        x.close("transpositions")
        x.close("position")
    x.close("positions")

    x.open("patterns")
    for p in range(a["patterns"]):
        pt = v.pattern(p)
        x.open("pattern")
        for ch in range(NCH):
            x.open("trackIndexes")
            x.leaf("trackIndex", pt["track"][ch])
            if pt["linked"][ch] >= 0:
                x.leaf("linkedTrackIndex", pt["linked"][ch])
            x.close("trackIndexes")
        x.open("speedTrackIndex")
        x.leaf("trackIndex", pt["speed_track"])
        x.close("speedTrackIndex")
        x.open("eventTrackIndex")
        x.leaf("trackIndex", pt["event_track"])
        x.close("eventTrackIndex")
        x.leaf("colorArgb", AT3_PATTERN_COLOR)
        x.close("pattern")
    x.close("patterns")
    x.close("subsong")
    x.close("subsongs")
    x.close("song")
    return x.text()


def report_lines(v):
    """The loss report as lines of text; the first of them says whether anything is lost."""
    count, first = v.report()
    lost = sum(count[:NLOSS])
    lines = ["%d point(s) not mapped 1:1" % lost if lost else "nothing lost"]
    for cat, (name, text, where) in enumerate(REPORT):
        if not count[cat]:
            continue
        at = ""
        if first[cat] >= 0 and where:
            n = first[cat]
            at = ", first: %s %d" % (("pitch table", n - 100) if where == "table" and n >= 100 else
                                     ("arpeggio table", n) if where == "table" else (where, n))
        lines.append("  %s %-14s %s: %d%s" % ("loss" if cat < NLOSS else "info", name, text, count[cat], at))
    return lines


def main(argv=None):
    ap = argparse.ArgumentParser(description="FM1-CPC-Tracker song (FM1C) to Arkos Tracker 3 (.aks), experimental")
    ap.add_argument("input", help="the .fm1c file written by song_write()")
    ap.add_argument("output", nargs="?", help="the .aks file (default: the input's name with .aks)")
    ap.add_argument("--dump", action="store_true", help="print the AT3 view as text instead of writing the .aks")
    ap.add_argument("--strict", action="store_true", help="exit with 2 when something cannot be mapped 1:1")
    ap.add_argument("-q", "--quiet", action="store_true", help="do not print the report")
    args = ap.parse_args(argv)
    try:
        with open(args.input, "rb") as f:
            song = read_song(f.read())
    except (OSError, Fm1cError) as e:
        print("fm1c2aks: %s: %s" % (args.input, e), file=sys.stderr)
        return 1
    v = At3View(song)
    if args.dump:
        sys.stdout.write(v.dump())
    else:
        out = args.output or (args.input[:-5] if args.input.endswith(".fm1c") else args.input) + ".aks"
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write(to_aks(song))
    if not args.quiet:
        for line in report_lines(v):
            print("fm1c2aks: " + line, file=sys.stderr)
    return 2 if args.strict and sum(v.report()[0][:NLOSS]) else 0


if __name__ == "__main__":
    sys.exit(main())
