#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ym6tool: reads, checks, dumps and renders YM5/YM6 music files (the YM6 export of FM1-CPC-Tracker).

It was written from Leonard/Oxygene's file description (leonard.oxg.free.fr/ymformat.html), not from the
firmware's code, so that it can check what the firmware writes.

Only UNCOMPRESSED YM5/YM6 files are read. The files that circulate are mostly packed with LHA (-lh5-): unpack
them first with lha/7-Zip, or with the ST-Sound tools. Arkos Tracker 3 reads and writes the uncompressed files too.
YM2/YM3/YM4 files are not handled.

Commands:
  info FILE [--kv]               the header, the strings, a summary
  validate FILE... [--strict]    the format and the subset the firmware writes; exit 0 = valid
  dump FILE [--from N] [--to M]  the frames, one line each (N inclusive, M exclusive, like a slice)
  wav FILE OUT.wav               a simple software render (mono, 44100 Hz, 16 bits)

Exit codes: 0 = ok, 1 = the file is invalid or cannot be read as YM5/YM6, 2 = usage or I/O error.
"""
import argparse
import array
import struct
import sys
import wave

EXIT_OK, EXIT_BAD, EXIT_USAGE = 0, 1, 2

HEADER = 34                     # "YM6!" "LeOnArD!" up to and including the additional data size
CHECK_ID = b"LeOnArD!"
END = b"End!"


class YmError(Exception):
    pass


class Ym:
    """A parsed file. Problems found while reading are in `errors`; `warnings` are less serious."""

    def __init__(self):
        self.errors = []
        self.warnings = []
        self.size = 0
        self.fmt = ""
        self.frames = 0
        self.attributes = 0
        self.digidrums = 0
        self.clock = 0
        self.rate = 0
        self.loop = 0
        self.extra = 0
        self.name = self.author = self.comment = ""
        self.data_offset = 0
        self.regs = []          # per frame: 16 register bytes (only when the data is all there)

    @property
    def interleaved(self):
        return bool(self.attributes & 1)

    def error(self, msg):
        self.errors.append(msg)

    def warn(self, msg):
        self.warnings.append(msg)


def be32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def be16(b, o):
    return struct.unpack_from(">H", b, o)[0]


def nt_string(b, o, what):
    """The NT string at offset o: (text, offset after the terminator)."""
    e = b.find(b"\0", o)
    if e < 0:
        raise YmError("%s: no terminating zero before the end of the file" % what)
    return b[o:e].decode("latin-1"), e + 1


def parse(b):
    y = Ym()
    y.size = len(b)
    if len(b) >= 7 and b[2:5] == b"-lh" and b[6:7] == b"-":
        raise YmError("this file is LHA-compressed (%s); only uncompressed YM5/YM6 is read - unpack it first"
                      % b[2:7].decode("latin-1"))
    if len(b) < HEADER:
        raise YmError("too short for a YM5/YM6 header (%d bytes)" % len(b))
    magic = b[0:4]
    if magic not in (b"YM5!", b"YM6!"):
        raise YmError("not a YM5/YM6 file (ID %r)" % magic)
    y.fmt = magic.decode("ascii")
    if b[4:12] != CHECK_ID:
        y.error("check string is %r, not %r" % (b[4:12], CHECK_ID))
    y.frames = be32(b, 12)
    y.attributes = be32(b, 16)
    y.digidrums = be16(b, 20)
    y.clock = be32(b, 22)
    y.rate = be16(b, 26)
    y.loop = be32(b, 28)
    y.extra = be16(b, 32)
    pos = HEADER + y.extra
    if pos > len(b):
        raise YmError("the additional data (%d bytes) runs past the end of the file" % y.extra)
    for i in range(y.digidrums):
        if pos + 4 > len(b):
            raise YmError("digidrum %d: size field past the end of the file" % i)
        n = be32(b, pos)
        pos += 4 + n
        if pos > len(b):
            raise YmError("digidrum %d: %d bytes of sample data run past the end of the file" % (i, n))
    y.name, pos = nt_string(b, pos, "song name")
    y.author, pos = nt_string(b, pos, "author")
    y.comment, pos = nt_string(b, pos, "comment")
    y.data_offset = pos
    want = y.frames * 16
    have = len(b) - pos - len(END)
    if have < want:
        y.error("register data is %d bytes short (%d frames need %d, %d are there before the end mark)"
                % (want - max(have, 0), y.frames, want, max(have, 0)))
    elif have > want:
        y.error("%d bytes of extra data between the registers and the end of the file" % (have - want))
    if b[-len(END):] != END:
        y.error("the file does not end with %r (found %r)" % (END, b[-4:]))
    if have == want:
        if y.interleaved:
            cols = [b[pos + r * y.frames: pos + (r + 1) * y.frames] for r in range(16)]
            y.regs = [bytes(cols[r][i] for r in range(16)) for i in range(y.frames)]
        else:
            y.regs = [b[pos + i * 16: pos + i * 16 + 16] for i in range(y.frames)]
    return y


def read_file(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError as e:
        print("ym6tool: %s" % e, file=sys.stderr)
        sys.exit(EXIT_USAGE)


def load(path):
    try:
        return parse(read_file(path))
    except YmError as e:
        print("ym6tool: %s: %s" % (path, e), file=sys.stderr)
        sys.exit(EXIT_BAD)


# ----------------------------------------------------------------------------------------- validate

def check(y):
    """Adds the findings about the content to y.errors / y.warnings."""
    if y.frames == 0:
        y.error("no frames")
    if y.frames and y.loop >= y.frames:
        y.error("loop frame %d is not inside the %d frames" % (y.loop, y.frames))
    if y.rate == 0:
        y.error("player frequency is 0")
    elif y.rate > 300:
        y.warn("player frequency %d Hz is unusual" % y.rate)
    if y.clock == 0:
        y.error("master clock is 0")
    elif not 500000 <= y.clock <= 4000000:
        y.warn("master clock %d Hz is outside 0.5 - 4 MHz" % y.clock)
    if y.digidrums:
        y.warn("%d digidrums (the firmware writes none)" % y.digidrums)
    if y.attributes & ~1:
        y.warn("attribute bits set besides the interleave bit: 0x%08X" % y.attributes)
    if y.extra:
        y.warn("%d bytes of additional data" % y.extra)
    for what, s in (("song name", y.name), ("author", y.author), ("comment", y.comment)):
        bad = [c for c in s if (ord(c) < 32 and c != "\n") or ord(c) == 127]
        if bad:
            y.warn("%s contains control characters" % what)
    if not y.regs:
        return
    r13_seen = False
    first = {}
    for i, f in enumerate(y.regs):
        for r in (14, 15):
            if f[r] != 0 and ("R%d" % r) not in first:
                first["R%d" % r] = i
        if f[13] != 0xFF:
            if f[13] > 15 and "R13" not in first:
                first["R13"] = i
            r13_seen = True
        elif not r13_seen and any(f[r] & 0x10 for r in (8, 9, 10)) and "env" not in first:
            first["env"] = i
        if (f[1] > 15 or f[3] > 15 or f[5] > 15) and "tone" not in first:
            first["tone"] = i
        if f[6] > 31 and "noise" not in first:
            first["noise"] = i
        if (f[8] > 31 or f[9] > 31 or f[10] > 31) and "vol" not in first:
            first["vol"] = i
        if f[7] & 0xC0 and "mix" not in first:
            first["mix"] = i
    for r in (14, 15):
        if ("R%d" % r) in first:
            y.error("R%d is not 0 (first at frame %d)" % (r, first["R%d" % r]))
    if "R13" in first:
        y.error("R13 is neither 0xFF nor a shape 0-15 (first at frame %d)" % first["R13"])
    if "env" in first:
        y.warn("a volume register selects the envelope at frame %d before any shape was written to R13" % first["env"])
    if "tone" in first:
        y.warn("R1/R3/R5 above 15 (YM special effect bits?) at frame %d" % first["tone"])
    if "noise" in first:
        y.warn("R6 above 31 at frame %d" % first["noise"])
    if "vol" in first:
        y.warn("R8-R10 above 31 at frame %d" % first["vol"])
    if "mix" in first:
        y.warn("R7 bits 6-7 (I/O ports) set at frame %d" % first["mix"])


def cmd_validate(a):
    worst = EXIT_OK
    for path in a.files:
        try:
            y = parse(read_file(path))
        except YmError as e:
            print("%s: INVALID: %s" % (path, e))
            worst = EXIT_BAD
            continue
        check(y)
        bad = y.errors + (y.warnings if a.strict else [])
        for m in y.errors:
            print("%s: error: %s" % (path, m))
        for m in y.warnings:
            print("%s: %s: %s" % (path, "error" if a.strict else "warning", m))
        if bad:
            print("%s: INVALID" % path)
            worst = EXIT_BAD
        else:
            print("%s: ok (%s, %d frames, loop %d, %d Hz clock, %d Hz, %s)"
                  % (path, y.fmt, y.frames, y.loop, y.clock, y.rate, "interleaved" if y.interleaved else "frame by frame"))
    return worst


# ----------------------------------------------------------------------------------------------- info

def cmd_info(a):
    y = load(a.file)
    writes = sum(1 for f in y.regs if f[13] != 0xFF)
    if a.kv:
        esc = lambda s: s.replace("\\", "\\\\").replace("\n", "\\n")
        print("format=%s" % y.fmt)
        print("size=%d" % y.size)
        print("frames=%d" % y.frames)
        print("loop=%d" % y.loop)
        print("clock=%d" % y.clock)
        print("rate=%d" % y.rate)
        print("interleaved=%d" % (1 if y.interleaved else 0))
        print("attributes=%d" % y.attributes)
        print("digidrums=%d" % y.digidrums)
        print("r13_writes=%d" % writes)
        print("name=%s" % esc(y.name))
        print("author=%s" % esc(y.author))
        print("comment=%s" % esc(y.comment))
    else:
        print("file        : %s (%d bytes)" % (a.file, y.size))
        print("format      : %s" % y.fmt)
        print("frames      : %d (%.2f s at %d Hz)" % (y.frames, y.frames / y.rate if y.rate else 0, y.rate))
        print("loop frame  : %d" % y.loop)
        print("master clock: %d Hz" % y.clock)
        print("player rate : %d Hz" % y.rate)
        print("layout      : %s" % ("interleaved (register after register)" if y.interleaved else "frame after frame"))
        print("digidrums   : %d" % y.digidrums)
        print("R13 writes  : %d" % writes)
        print("name        : %s" % y.name)
        print("author      : %s" % y.author)
        print("comment     : %s" % y.comment)
    return EXIT_BAD if y.errors else EXIT_OK


# ----------------------------------------------------------------------------------------------- dump

def cmd_dump(a):
    y = load(a.file)
    if not y.regs:
        print("ym6tool: %s: %s" % (a.file, "; ".join(y.errors) or "no frame data"), file=sys.stderr)
        return EXIT_BAD
    lo = max(a.start, 0)
    hi = y.frames if a.end is None else min(a.end, y.frames)
    if a.header:
        print("frames=%d loop=%d clock=%d rate=%d interleaved=%d"
              % (y.frames, y.loop, y.clock, y.rate, 1 if y.interleaved else 0))
    if not a.raw:
        print("frame  " + " ".join("R%X" % r for r in range(16)))
    for i in range(lo, hi):
        f = y.regs[i]
        if a.raw:
            print(f.hex().upper())
        else:
            print("%6d " % i + " ".join("%02X" % v for v in f) + ("   <- loop" if i == y.loop else ""))
    return EXIT_OK


# ------------------------------------------------------------------------------------------------ wav

# the AY-3-8910 / YM2149 volume steps (about 3 dB each), relative to the loudest
LEVELS = [0.0, 0.0100, 0.0145, 0.0211, 0.0307, 0.0455, 0.0645, 0.1074,
          0.1266, 0.2050, 0.2922, 0.3727, 0.4986, 0.6353, 0.8054, 1.0]


class Envelope:
    """The envelope generator: the sixteen shapes of R13 as continue / attack / alternate / hold."""

    def __init__(self):
        self.level = 0
        self.step = 0
        self.up = False
        self.alt = False
        self.cont = False
        self.hold_flag = False
        self.hold = True        # until the first write to R13
    def start(self, shape):
        self.cont = bool(shape & 8)
        self.up = bool(shape & 4)
        self.alt = bool(shape & 2)
        self.hold_flag = bool(shape & 1)
        self.hold = False
        self.step = 0
        self.level = 0 if self.up else 15

    def advance(self):
        if self.hold:
            return
        self.step += 1
        if self.step < 16:
            self.level += 1 if self.up else -1
            return
        # the ramp is over
        if not self.cont:
            self.level, self.hold = 0, True
        elif self.hold_flag:
            if self.alt:
                self.level = 0 if self.up else 15
            else:
                self.level = 15 if self.up else 0
            self.hold = True
        else:
            if self.alt:
                self.up = not self.up
            self.step = 0
            self.level = 0 if self.up else 15


def square_area(x):
    """The integral of a square wave (1 for the first half of each cycle, 0 for the second) from 0 to x."""
    n = int(x)
    return n * 0.5 + min(x - n, 0.5)


def render(y, sr, loops, max_seconds):
    out = array.array("h")
    tone_phase = [0.0, 0.0, 0.0]
    noise_phase, lfsr, noise_bit = 0.0, 1, 1
    env_phase = 0.0
    env = Envelope()
    order = list(range(y.frames))
    if loops > 0 and y.loop < y.frames:
        order += list(range(y.loop, y.frames)) * loops
    limit = int(max_seconds * sr) if max_seconds else None
    produced = 0.0
    spf = sr / float(y.rate)
    clk = y.clock / 16.0
    for i in order:
        f = y.regs[i]
        if f[13] != 0xFF:
            env.start(f[13] & 15)
        tp = [max(((f[2 * c + 1] & 15) << 8) | f[2 * c], 1) for c in range(3)]
        npd = max(f[6] & 31, 1)
        ep = max(f[11] | (f[12] << 8), 1)
        mix = f[7]
        target = produced + spf
        n = int(round(target)) - int(round(produced))
        produced = target
        tone_inc = [clk / p / sr for p in tp]
        noise_inc = clk / npd / sr
        env_inc = clk / ep / sr
        for _ in range(n):
            noise_phase += noise_inc
            while noise_phase >= 1.0:
                noise_phase -= 1.0
                fb = (lfsr ^ (lfsr >> 3)) & 1
                lfsr = (lfsr >> 1) | (fb << 16)
                noise_bit = lfsr & 1
            env_phase += env_inc
            while env_phase >= 1.0:
                env_phase -= 1.0
                env.advance()
            acc = 0.0
            for c in range(3):
                p0 = tone_phase[c]
                p1 = p0 + tone_inc[c]
                tone_phase[c] = p1 - int(p1)
                tone = (square_area(p1) - square_area(p0)) / tone_inc[c]
                v = 1.0
                if not mix & (1 << c):
                    v = tone
                if not mix & (8 << c):
                    v *= noise_bit
                reg = f[8 + c]
                amp = LEVELS[env.level] if reg & 0x10 else LEVELS[reg & 15]
                acc += (v - 0.5) * amp
            s = int(acc / 1.5 * 32000)
            out.append(max(-32768, min(32767, s)))
            if limit is not None and len(out) >= limit:
                return out
    return out


def cmd_wav(a):
    y = load(a.file)
    if not y.regs:
        print("ym6tool: %s: %s" % (a.file, "; ".join(y.errors) or "no frame data"), file=sys.stderr)
        return EXIT_BAD
    samples = render(y, a.sample_rate, a.loops, a.max_seconds)
    if sys.byteorder == "big":
        samples.byteswap()
    try:
        with wave.open(a.out, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(a.sample_rate)
            w.writeframes(samples.tobytes())
    except (OSError, wave.Error) as e:
        print("ym6tool: %s" % e, file=sys.stderr)
        return EXIT_USAGE
    print("%s: %d samples, %.2f s" % (a.out, len(samples), len(samples) / float(a.sample_rate)))
    return EXIT_OK


# ------------------------------------------------------------------------------------------------ main

def main(argv=None):
    p = argparse.ArgumentParser(
        prog="ym6tool", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("info", help="header and summary")
    s.add_argument("file")
    s.add_argument("--kv", action="store_true", help="key=value lines")
    s.set_defaults(fn=cmd_info)
    s = sub.add_parser("validate", help="check the format; exit 1 if a file is invalid")
    s.add_argument("files", nargs="+")
    s.add_argument("--strict", action="store_true", help="warnings are errors")
    s.set_defaults(fn=cmd_validate)
    s = sub.add_parser("dump", help="the frames, one per line")
    s.add_argument("file")
    s.add_argument("--from", dest="start", type=int, default=0, metavar="N", help="first frame (default 0)")
    s.add_argument("--to", dest="end", type=int, default=None, metavar="M", help="end frame, exclusive (default: all)")
    s.add_argument("--raw", action="store_true", help="32 hex digits (R0..R15) per frame and nothing else")
    s.add_argument("--header", action="store_true", help="first line: frames= loop= clock= rate= interleaved=")
    s.set_defaults(fn=cmd_dump)
    s = sub.add_parser("wav", help="a simple software render: mono, 16 bits")
    s.add_argument("file")
    s.add_argument("out")
    s.add_argument("--sample-rate", type=int, default=44100, metavar="HZ", help="default 44100")
    s.add_argument("--loops", type=int, default=0, metavar="N", help="play the loop part N more times")
    s.add_argument("--max-seconds", type=float, default=0, metavar="S", help="stop after S seconds (0 = all)")
    s.set_defaults(fn=cmd_wav)
    a = p.parse_args(argv)
    if a.cmd == "wav" and (a.sample_rate < 8000 or a.loops < 0 or a.max_seconds < 0):
        p.error("wav: bad --sample-rate, --loops or --max-seconds")
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
