#!/usr/bin/env python3
"""tests/at3_aks_test.py - checks of tools/fm1c2aks.py (FM1C stream -> Arkos Tracker 3 .aks).

    python3 tests/at3_aks_test.py [fixtures_dir]

fixtures_dir (default build/host) is where `build/host/at3_test build/host` leaves the streams
written by the C test (at3_fixture, at3_demo, at3_default, at3_random: .fm1c + .txt, the .txt being
the AT3 view as at3_compat.c computes it). Without them only the self-contained checks run.

What is checked:
 1. the Python view (tools/fm1c2aks.py) gives exactly the text of the C view on the C fixtures;
 2. a hand-made FM1C stream (built below from the layout of song_write(), not with the tool's reader)
    gives the expected AT3 cells, expressions, positions, patterns, speed tracks and report;
 3. the .aks produced is read by AksLoader, which follows the logic of AT3's loader as read in
    source/import/at3/At3SongImporter.cpp, business/song/tool/builder/SubsongBuilder.cpp,
    business/serialization/ and business/song/validation/ (what it accepts, what it silently drops,
    what it corrects); the loaded song must have no error, no silent drop, nothing corrected, and
    must equal the view, element by element;
 4. the loader is strict where AT3 is (a zero marker color, an unknown link, ... make it drop data),
    so that the checks above are not vacuous;
 5. robustness: every truncation and many random mutations of the stream either are refused with
    Fm1cError or give an .aks that passes 3.

AksLoader is NOT Arkos Tracker 3. It is the loader as one reads it: AT3 could not be run here.
"""
import contextlib
import io
import os
import random
import re
import struct
import sys
import xml.etree.ElementTree as ET

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import fm1c2aks as F  # noqa: E402

checks = 0
failed = 0


def check(cond, what):
    global checks, failed
    checks += 1
    if not cond:
        failed += 1
        if failed <= 60:
            print("  FAIL: " + what)


def check_eq(got, want, what):
    check(got == want, "%s: got %r, expected %r" % (what, got, want))


# =============================================================== AT3's loader, as read ===
EFFECT_DIGITS = {  # EffectUtil::fromSerializedString() names, EffectUtil::getDigitCount()
    "pitchUp": 3, "pitchDown": 3, "pitchGlide": 3, "pitchTable": 2, "volume": 1, "volumeIn": 3, "volumeOut": 3,
    "arpeggioTable": 2, "arpeggio3Notes": 2, "arpeggio4Notes": 3, "reset": 1, "forceInstrumentSpeed": 2,
    "forceArpeggioSpeed": 2, "forcePitchTableSpeed": 2, "fastPitchUp": 3, "fastPitchDown": 3,
}
LINKS = ("softwareOnly", "hardwareOnly", "softwareToHardware", "hardwareToSoftware", "softwareAndHardware",
         "noSoftwareNoHardware")
MIXINGS = ("ABC", "ACB", "BAC", "BCA", "CAB", "CBA", "left", "center", "right")
CELL_TAGS = (  # tag, key, default of XmlHelper::readInt() in InstrumentSerializer::createPsgPart()
    ("volume", "volume", 0), ("noise", "noise", 0), ("primaryPeriod", "primary_period", 0),
    ("primaryArpeggioNoteInOctave", "primary_arp_note", 0), ("primaryArpeggioOctave", "primary_arp_octave", 0),
    ("primaryPitch", "primary_pitch", 0), ("ratio", "ratio", 4), ("hardwareEnvelope", "hardware_envelope", 8),
    ("secondaryPeriod", "secondary_period", 0), ("secondaryArpeggioNoteInOctave", "secondary_arp_note", 0),
    ("secondaryArpeggioOctave", "secondary_arp_octave", 0), ("secondaryPitch", "secondary_pitch", 0),
)


def child(el, name):
    """juce::XmlElement::getChildByName(): the first child element with this tag."""
    if el is None:
        return None
    for c in el:
        if c.tag == name:
            return c
    return None


def children(el, name):
    """XmlHelper::getChildrenList()."""
    return [] if el is None else [c for c in el if c.tag == name]


def all_text(el):
    """getAllSubText(): the text nodes of the element; blank ones are not kept by juce's parser."""
    t = (el.text or "") + "".join(c.tail or "" for c in el)
    return t if t.strip() else ""


def juce_int(text, bits):
    m = re.match(r"\s*([+-]?)(\d*)", text)
    v = int(m.group(2) or 0) * (-1 if m.group(1) == "-" else 1)
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >= 1 << (bits - 1) else v


def juce_float(text):
    m = re.match(r"\s*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?", text)
    return float(m.group(0)) if m else 0.0


def read_string(el, name):
    c = child(el, name)
    return "" if c is None else all_text(c)


def node_int(el, fallback=0):
    """XmlHelper::readInt(node, fallback): the node's own text."""
    return juce_int(all_text(el), 32) if all_text(el) else fallback


def read_int(el, name, fallback=0):
    c = child(el, name)
    return fallback if c is None else node_int(c, fallback)


def read_unsigned(el, name, fallback=0):
    c = child(el, name)
    if c is None or not all_text(c):
        return fallback
    return juce_int(all_text(c), 64) & 0xFFFFFFFF


def read_float(el, name, fallback=0.0):
    c = child(el, name)
    if c is None or not all_text(c):
        return fallback
    return juce_float(all_text(c))


def read_bool(el, name, fallback=False):
    c = child(el, name)
    return fallback if c is None else all_text(c).strip().lower() == "true"


class Loaded:
    pass


class AksLoader:
    """errors: what AT3 reports; silent: data it drops without a word; corrections: what it silently changes."""

    def __init__(self):
        self.errors = []
        self.warnings = []
        self.silent = []
        self.corrections = []

    @staticmethod
    def matches(text):
        """At3SongImporter::doesFormatMatch()."""
        try:
            root = ET.fromstring(text)
        except ET.ParseError:
            return False
        c = child(root, "formatVersion")
        return root.tag == "song" and c is not None and all_text(c) == "3.0"

    def load(self, text):
        root = ET.fromstring(text)
        s = Loaded()
        s.title = read_string(root, "title")
        s.author = read_string(root, "author")
        s.composer = read_string(root, "composer")
        s.comment = read_string(root, "comment")
        s.instruments = {0: None}
        s.arpeggios = {0: None}
        s.pitches = {0: None}
        s.sub = None
        self.parse_instruments(root, s)
        self.parse_expressions(root, s, True)
        self.parse_expressions(root, s, False)
        self.parse_subsongs(root, s)
        if s.sub is None:
            self.errors.append("There must be at least one Subsong!")
        return s

    # ------------------------------------------------------------------ instruments
    def parse_instruments(self, root, s):
        node = child(root, "instruments")
        if node is None:
            self.errors.append("No instruments node found! Abnormal.")
            return
        lst = []
        for inode in children(node, "instrument"):
            ins = self.instrument(inode, len(lst))
            if ins is None:
                lst = []
                break
            lst.append(ins)
        if not lst:
            self.errors.append("Instruments could not be deserialize!")
            return
        for i, ins in enumerate(lst):
            s.instruments[i] = ins

    def instrument(self, node, index):
        ins = {"name": read_string(node, "name")}
        if read_string(node, "type") != "psg":
            return None
        ins["color"] = read_unsigned(node, "colorArgb", 0xFF000000)
        ins["speed"] = read_int(node, "speed", 0)
        ins["retrig"] = read_bool(node, "isRetrig")
        ins["looping"] = read_bool(node, "isLooping")
        ins["loop_start"] = read_int(node, "loopStartIndex", 0)
        ins["end"] = read_int(node, "endIndex", 0)
        ins["sfx"] = read_bool(node, "isSfxExported", True)
        cells_node = child(node, "cells")
        if cells_node is None:
            return None
        cells = []
        for cn in children(cells_node, "cell"):
            link = read_string(cn, "link")
            if link not in LINKS:
                return None
            c = {"link": link, "retrig": read_bool(cn, "isRetrig")}
            for tag, key, default in CELL_TAGS:
                c[key] = read_int(cn, tag, default)
            cells.append(c)
        ins["cells"] = cells
        self.correct_instrument(index, ins)
        return ins

    def correct_instrument(self, index, ins):
        """CorrectInstrument::correctPsgInstrument(): reports what it would change."""
        def corr(what):
            self.corrections.append("instrument %d: %s" % (index, what))

        if (ins["color"] & 0xFF000000) != 0xFF000000:
            corr("alpha")
        if not ins["cells"]:
            corr("no cell")
            return
        n = len(ins["cells"])
        if not 0 <= ins["speed"] <= 255:
            corr("speed")
        if not (0 <= ins["loop_start"] <= ins["end"] < n):
            corr("loop bounds %d..%d of %d cells" % (ins["loop_start"], ins["end"], n))
        for k, c in enumerate(ins["cells"]):
            soft_primary = c["link"] in ("softwareOnly", "softwareToHardware", "softwareAndHardware",
                                         "noSoftwareNoHardware")
            lim = ((0xFFF, 0xFFFF) if soft_primary else (0xFFFF, 0xFFF))
            ok = (0 <= c["volume"] <= 15 and 0 <= c["noise"] <= 31 and 0 <= c["primary_period"] <= lim[0]
                  and 0 <= c["secondary_period"] <= lim[1] and 0 <= c["ratio"] <= 7
                  and 8 <= c["hardware_envelope"] <= 15
                  and all(0 <= c[p + "_arp_note"] <= 11 and -10 <= c[p + "_arp_octave"] <= 10
                          and -0xFFF <= c[p + "_pitch"] <= 0xFFF for p in ("primary", "secondary")))
            if not ok:
                corr("cell %d out of range: %r" % (k, c))

    # ------------------------------------------------------------------ expressions
    def parse_expressions(self, root, s, is_arp):
        node = child(root, "arpeggios" if is_arp else "pitches")
        if node is None:
            self.errors.append("No Expressions node found! Abnormal.")
            return
        out = []
        for en in children(node, "expression"):
            vn = child(en, "values")
            if vn is None:
                out = []
                break
            x = {"name": read_string(en, "name"), "is_arpeggio": read_bool(en, "isArpeggio"),
                 "speed": read_int(en, "speed", 0), "shift": read_int(en, "shift", 0),
                 "loop_start": read_int(en, "loopStartIndex", 0), "end": read_int(en, "endIndex", 0),
                 "values": [node_int(v) for v in children(vn, "value")]}
            out.append(x)
        if not out:
            self.errors.append("Expressions could not be deserialize!")
            return
        dest = s.arpeggios if is_arp else s.pitches
        for i, x in enumerate(out):
            dest[i] = x
            self.correct_expression(("arpeggio" if is_arp else "pitch") + " %d" % i, x, is_arp)

    def correct_expression(self, what, x, is_arp):
        """CorrectExpression::correctExpression()."""
        lim = 119 if is_arp else 0xFFF
        n = len(x["values"])
        if x["is_arpeggio"] != is_arp:
            self.corrections.append("%s: isArpeggio" % what)
        if n == 0 or not (0 <= x["end"] < n and 0 <= x["loop_start"] <= x["end"]):
            self.corrections.append("%s: loop %d..%d of %d values" % (what, x["loop_start"], x["end"], n))
        if not 0 <= x["speed"] <= 255 or not 0 <= x["shift"] <= 32:
            self.corrections.append("%s: speed or shift" % what)
        if any(abs(v) > lim for v in x["values"]):
            self.corrections.append("%s: a value past %d" % (what, lim))

    # ------------------------------------------------------------------ subsongs
    def parse_subsongs(self, root, s):
        node = child(root, "subsongs")
        if node is None:
            self.errors.append("No Subsongs node found! Abnormal.")
            return
        for i, sn in enumerate(children(node, "subsong")):
            sub = self.subsong(sn)
            if i == 0:
                s.sub = sub

    def subsong(self, sn):
        sub = Loaded()
        sub.title = read_string(sn, "title")
        sub.initial_speed = read_int(sn, "initialSpeed")
        sub.digi = read_int(sn, "digiChannel")
        sub.highlight = read_int(sn, "highlightSpacing")
        sub.secondary_highlight = read_int(sn, "secondaryHighlight")
        sub.loop_start = read_int(sn, "loopStartPosition")
        sub.end = read_int(sn, "endPosition")
        sub.replay = read_float(sn, "replayFrequencyHz")
        sub.psgs = []
        pn = child(sn, "psgs")
        if pn is None:
            self.errors.append("No psgs node found! Abnormal.")
            return sub
        for psg in children(pn, "psg"):
            t = read_string(psg, "type")
            if t not in ("ay", "ym"):
                self.warnings.append("psg type " + t)
                t = "ay"
            f = read_int(psg, "frequencyHz", -1)
            if not 5000 <= f <= 8000000:
                self.warnings.append("PSG frequency is invalid or absent.")
                f = 1000000
            r = read_float(psg, "referenceFrequencyHz", -1.0)
            if not 100 <= r <= 1000:
                self.warnings.append("Reference frequency is invalid or absent.")
                r = 440.0
            sp = read_int(psg, "samplePlayerFrequencyHz")
            if not 1000 <= sp <= 44100:
                self.warnings.append("Sample player frequency is invalid or absent.")
                sp = 8000
            m = read_string(psg, "mixingOutput")
            if m not in MIXINGS:
                self.warnings.append("mixing output " + m)
                m = "ABC"
            sub.psgs.append({"type": t, "frequency": f, "reference": r, "sample_player": sp, "mixing": m})

        sub.tracks = {}
        self.parse_tracks(sn, sub)
        sub.speed_tracks = self.parse_special(sn, "speedTracks", "speedTrack")
        sub.event_tracks = self.parse_special(sn, "eventTracks", "eventTrack")
        sub.positions = self.parse_positions(sn)
        sub.patterns = self.parse_patterns(sn)
        self.build_subsong(sub)
        return sub

    def parse_tracks(self, sn, sub):
        node = child(sn, "tracks")
        if node is None:
            self.errors.append("No tracks node found! Abnormal.")
            return
        for tn in children(node, "track"):
            idx = read_int(tn, "index", -1)
            if idx < 0:
                self.errors.append("Track index is illegal or not found.")
                return
            track = sub.tracks.setdefault(idx, {})
            for cn in children(tn, "cell"):
                cidx = read_int(cn, "index", -1)
                if cidx < 0:
                    self.errors.append("Illegal cell index, or cell index not given.")
                    continue
                note = read_int(cn, "note", -1)
                ins = read_int(cn, "instrument", -1)
                cell = {"note": note if note >= 0 else None, "instrument": ins if ins >= 0 else None, "effects": {}}
                for en in children(cn, "effect"):
                    slot = max(read_int(en, "index", -1), 0)
                    name = read_string(en, "name")
                    if name not in EFFECT_DIGITS:
                        continue
                    raw = read_int(en, "logicalValue")
                    value = raw & (16 ** EFFECT_DIGITS[name] - 1)
                    if value != raw:
                        self.corrections.append("effect %s: %d masked to %d" % (name, raw, value))
                    cell["effects"][slot] = (name, value)
                if cell["note"] is not None and not 0 <= cell["note"] <= 127:
                    self.corrections.append("note %d" % cell["note"])
                if cell["note"] is None and cell["instrument"] is not None:
                    self.corrections.append("instrument without a note kept in track %d" % idx)
                track[cidx] = cell

    def parse_special(self, sn, root_tag, tag):
        out = {}
        node = child(sn, root_tag)
        for tn in children(node, tag):
            idx = read_int(tn, "index", -1)
            if idx < 0:
                self.errors.append("Special Track index is illegal or not found.")
                return out
            track = out.setdefault(idx, {})
            for cn in children(tn, "cell"):
                cidx = read_int(cn, "index", -1)
                if cidx < 0:
                    self.errors.append("Illegal special cell index, or special cell index not given.")
                    continue
                track[cidx] = read_int(cn, "value")
        return out

    def parse_positions(self, sn):
        node = child(sn, "positions")
        if node is None:
            self.errors.append("No positions encoded, abnormal.")
            return []
        out = []
        for pn in children(node, "position"):
            pat = read_int(pn, "patternIndex", -1)
            height = read_int(pn, "height", -1)
            name = read_string(pn, "markerName")
            color = read_unsigned(pn, "markerColor", 0)
            if pat < 0 or height < 0 or color == 0:
                self.silent.append("positions: the whole list dropped (pattern %d, height %d, color %d)"
                                   % (pat, height, color))
                return []
            transp = {}
            tn = child(pn, "transpositions")
            for t in children(tn, "transposition"):
                ch = read_int(t, "channel", -1)
                val = read_int(t, "value", -10000)
                if ch < 0 or val == -10000:
                    self.silent.append("positions: the whole list dropped (transposition)")
                    return []
                transp.setdefault(ch, val)
            out.append({"pattern": pat, "height": height, "marker": name, "color": color, "transposition": transp})
        return out

    def parse_patterns(self, sn):
        node = child(sn, "patterns")
        if node is None:
            self.errors.append("No patterns encoded, abnormal.")
            return []
        out = []

        def indexes(n):
            if n is None:
                return None
            t = read_int(n, "trackIndex", -1)
            lk = read_int(n, "linkedTrackIndex", -1)
            return (t, lk if lk >= 0 else None) if t >= 0 else None

        for pn in children(node, "pattern"):
            tracks = []
            for tn in children(pn, "trackIndexes"):
                ix = indexes(tn)
                if ix is None:
                    return self.drop_patterns("invalid track index")
                tracks.append(ix)
            if not tracks:
                return self.drop_patterns("no track")
            sp = indexes(child(pn, "speedTrackIndex"))
            ev = indexes(child(pn, "eventTrackIndex"))
            if sp is None or ev is None:
                return self.drop_patterns("invalid special track index")
            out.append({"tracks": tracks, "speed": sp, "event": ev, "color": read_unsigned(pn, "colorArgb", 0xFF808080)})
        return out

    def drop_patterns(self, why):
        self.silent.append("patterns: the whole list dropped (%s)" % why)
        return []

    def build_subsong(self, sub):
        """SubsongBuilder::buildSubsong()."""
        if not sub.psgs:
            self.errors.append("A subsong must have at least one PSG!")
            return
        for p in sub.patterns:  # createReferencedInPatternsButNotPresentTracks()
            for t, lk in p["tracks"]:
                sub.tracks.setdefault(t, {})
                if lk is not None:
                    sub.tracks.setdefault(lk, {})
            for key, maps in (("speed", sub.speed_tracks), ("event", sub.event_tracks)):
                maps.setdefault(p[key][0], {})
                if p[key][1] is not None:
                    maps.setdefault(p[key][1], {})
        if not sub.tracks:
            self.errors.append("There are no tracks, abnormal.")
            return
        for maps in (sub.tracks, sub.speed_tracks, sub.event_tracks):
            if not maps:
                self.errors.append("There are no special tracks, abnormal.")
                return
            for i in range(max(maps) + 1):
                maps.setdefault(i, {})
        if not sub.patterns:
            self.errors.append("No Patterns! Abnormal.")
            return
        for i, pos in enumerate(sub.positions):
            if pos["pattern"] >= len(sub.patterns):
                self.errors.append("The Position %d declared a Pattern %d, but it doesn't exist!" % (i, pos["pattern"]))
                return


# ===================================================== the view against the loaded song ===
def clean(text):
    """What xml_text() makes of a string once an XML parser has decoded it."""
    return "".join("?" if ord(c) < 32 or 0x7F <= ord(c) < 0xA0 else c for c in text)


def compare(res, song, view):
    """Every difference between what AT3 loads from our .aks and the AT3 view; [] when none."""
    bad = []

    def eq(what, got, want):
        if got != want:
            bad.append("%s: loaded %r, view %r" % (what, got, want))

    a = view.song()
    sub = res.sub
    eq("title", res.title, clean(song.title))
    eq("author", res.author, clean(song.author))
    eq("comment", res.comment, clean(song.comment))
    if sub is None:
        return bad + ["no subsong"]
    eq("initial speed", sub.initial_speed, a["initial_speed"])
    eq("digi channel", sub.digi, 1)
    eq("highlight", (sub.highlight, sub.secondary_highlight), (a["highlight"], a["secondary_highlight"]))
    eq("loop", (sub.loop_start, sub.end), (a["loop_start"], a["end_position"]))
    eq("replay", sub.replay, float(a["replay_hz"]))
    eq("psg count", len(sub.psgs), 1)
    if sub.psgs:
        p = sub.psgs[0]
        eq("psg", (p["type"], p["frequency"], p["reference"], p["mixing"]),
           (a["psg_type"], a["psg_frequency_hz"], float(a["reference_hz"]), a["mixing_output"]))

    eq("instrument count", len(res.instruments), a["instruments"])
    for i in range(a["instruments"]):
        n, cells = view.instrument(i)
        r = res.instruments.get(i)
        if r is None:
            bad.append("instrument %d missing" % i)
            continue
        eq("ins %d name" % i, r["name"], clean(n.name))
        eq("ins %d header" % i, (r["speed"], r["retrig"], r["loop_start"], r["end"], r["looping"], r["sfx"]),
           (n.speed, bool(n.retrig), n.loop_start, n.end, bool(n.looping), True))
        eq("ins %d cell count" % i, len(r["cells"]), len(cells))
        for k, (rc, c) in enumerate(zip(r["cells"], cells)):
            eq("ins %d cell %d link" % (i, k), rc["link"], F.AT3_LINK_NAMES[c.link])
            eq("ins %d cell %d retrig" % (i, k), rc["retrig"], bool(c.retrig))
            for key in F.At3Cell.FIELDS[1:-1]:
                eq("ins %d cell %d %s" % (i, k, key), rc[key], getattr(c, key))

    for is_arp, got in ((True, res.arpeggios), (False, res.pitches)):
        eq("expression count %s" % is_arp, len(got), a["arpeggios" if is_arp else "pitches"])
        for i in range(a["arpeggios" if is_arp else "pitches"]):
            x = view.expression(is_arp, i)
            r = got.get(i)
            if r is None:
                bad.append("expression %d missing" % i)
                continue
            eq("expr %s %d" % (is_arp, i), (r["name"], r["is_arpeggio"], r["speed"], r["shift"], r["loop_start"],
                                            r["end"], r["values"]),
               (clean(x.name), is_arp, x.speed, x.shift, x.loop_start, x.end, x.values))

    eq("position count", len(sub.positions), a["positions"])
    for i, r in enumerate(sub.positions):
        p = view.position(i)
        eq("position %d" % i, (r["pattern"], r["height"], r["marker"], r["color"],
                               r["transposition"]),
           (p["pattern"], p["height"], F.marker_name(p["marker"]), F.AT3_MARKER_COLOR,
            {ch: t for ch, t in enumerate(p["transpose"]) if t}))

    eq("pattern count", len(sub.patterns), a["patterns"])
    for i, r in enumerate(sub.patterns):
        p = view.pattern(i)
        eq("pattern %d tracks" % i, r["tracks"], [(t, lk if lk >= 0 else None) for t, lk in zip(p["track"], p["linked"])])
        eq("pattern %d special" % i, (r["speed"], r["event"]), ((p["speed_track"], None), (p["event_track"], None)))
        eq("pattern %d color" % i, r["color"], F.AT3_PATTERN_COLOR)

    eq("track count", len(sub.tracks), a["tracks"])
    rows = song.rows
    for t in range(a["tracks"]):
        loaded = sub.tracks.get(t, {})
        eq("track %d cell indexes" % t, sorted(loaded), [r for r in range(rows) if view.cell(t, r)[0]])
        for r in range(rows):
            present, note, ins, fx = view.cell(t, r)
            if not present:
                continue
            c = loaded.get(r)
            if c is None:
                continue
            eq("track %d row %d" % (t, r), (c["note"], c["instrument"], c["effects"]),
               (note if note >= 0 else None, ins if ins >= 0 else None,
                {slot: (F.AT3_EFFECT_NAMES[ty], val) for slot, ty, val in fx}))

    eq("speed track count", len(sub.speed_tracks), a["patterns"])
    eq("event track count", len(sub.event_tracks), a["patterns"])
    for p in range(a["patterns"]):
        eq("speed track %d" % p, sub.speed_tracks.get(p, {}),
           {r: view.speed(p, r) for r in range(rows) if view.speed(p, r)})
        eq("event track %d" % p, sub.event_tracks.get(p, {}), {})
    return bad


def load_and_compare(text, song, view, what):
    """Loads text with AksLoader; the load must be clean and equal to the view. Returns the loaded song."""
    ld = AksLoader()
    check(AksLoader.matches(text), what + ": AT3 recognises the format")
    res = ld.load(text)
    check(not ld.errors, "%s: AT3 reports errors: %r" % (what, ld.errors[:3]))
    check(not ld.warnings, "%s: AT3 warns: %r" % (what, ld.warnings[:3]))
    check(not ld.silent, "%s: AT3 drops data silently: %r" % (what, ld.silent[:3]))
    check(not ld.corrections, "%s: AT3 corrects: %r" % (what, ld.corrections[:3]))
    diff = compare(res, song, view)
    check(not diff, "%s: loaded song differs from the view: %s" % (what, "; ".join(diff[:5])))
    return res


# ============================================================ a stream built by hand ===
def pad(text, n):
    b = text.encode("latin-1")[:n - 1]
    return b + bytes(n - len(b))


def env(values=(), loop=0xFF, speed=0):
    if not values:
        return b"\x00"
    return bytes([len(values), loop, speed]) + b"".join(struct.pack("<h", v) for v in values)


def ins_rec(idx, name, use_hw=0, retrig=0, mode=1, ratio=0, hw_arp=0, hw_pitch=0, shape=8, period=0, speed=0,
            vol=b"\x00", pit=b"\x00", arp=b"\x00", noise=b"\x00"):
    return (bytes([idx]) + pad(name, 32) + struct.pack("<BBBbhBHB", use_hw | retrig << 1, mode, ratio, hw_arp, hw_pitch,
                                                       shape, period, speed) + vol + pit + arp + noise)


def fx(t, v):
    """song.c fx_make(): types below FX_RESET on 4 bits of the top nibble, the others on 0x800 | n << 8."""
    if t < F.FX_RESET:
        return t << 12 | (v & 0xFFF)
    return 0x800 | (t - F.FX_RESET) << 8 | (v & 0xFF)


def trk_rec(t, rows):
    """rows: {row: (note or None, ins or None, {slot: raw fx})}."""
    out = struct.pack("<H", t)
    pos = 0
    for r in sorted(rows):
        gap = r - pos
        while gap > 0:
            k = min(gap, 128)
            out += bytes([0x80 | (k - 1)])
            gap -= k
        note, ins, fxs = rows[r]
        m, body = 0, b""
        if note is not None:
            m |= 1
            body += bytes([note])
        if ins is not None:
            m |= 2
            body += bytes([ins])
        for f in range(4):
            if f in fxs:
                m |= 4 << f
                body += struct.pack("<H", fxs[f])
        out += bytes([m]) + body
        pos = r + 1
    return out + b"\x40"


def build_stream(title="HAND", rows=16, speed=5, tempo=50, clock=0, stereo=1, ref=440, hl=(4, 16), loop=1,
                 instruments=(), arps=(), pits=(), positions=(), patterns=(), tracks=()):
    s = b"FM1C" + bytes([1]) + pad(title, 32) + pad("AUTHOR", 32) + pad("COMMENT", 64)
    s += struct.pack("<BBHBBHBBHH", rows, speed, tempo, clock, stereo, ref, hl[0], hl[1], len(positions), loop)
    s += struct.pack("<H", len(instruments)) + b"".join(instruments)
    s += bytes([len(arps)]) + b"".join(bytes([i]) + pad(n, 16) + e for i, n, e in arps)
    s += bytes([len(pits)]) + b"".join(bytes([i]) + pad(n, 16) + e for i, n, e in pits)
    s += b"".join(struct.pack("<BBbbbB", *p) for p in positions)
    s += struct.pack("<H", len(patterns)) + b"".join(struct.pack("<BHHH", *p) for p in patterns)
    s += struct.pack("<H", len(tracks)) + b"".join(tracks)
    return s + b"\xEE"


def hand_stream():
    ins = (
        ins_rec(1, "LEAD", vol=env((15, 14, 13, 12), 3), arp=env((0, 12), 0)),
        ins_rec(2, "HARD", use_hw=1, mode=F.LINK_SOFT_TO_HARD, ratio=3, hw_pitch=-5, shape=10),
        ins_rec(5, "SLOW", vol=env((15, 10, 5), 0xFF, 1)),
        ins_rec(6, "MIX", vol=env((15, 10), 0, 0), arp=env((0, 12), 0, 1)),
    )
    arps = ((1, "MAJ", env((0, 4, 7), 0)), (3, "UP", env((0, 12, -12, 200), 0xFF, 2)))
    pits = ((2, "VIB", env((0, 3, 0, -3), 0, 1)),)
    positions = ((0, 0, 0, 0, 0, 0), (1, 8, 0, 12, -5, 7), (0, 0, 2, 0, 0, 0))
    patterns = ((1, 0, 4, 5),)
    tracks = (
        trk_rec(0, {0: (49, 1, {0: fx(F.FX_ARPTAB, 1)}), 4: (61, 2, {}), 6: (F.NOTE_RST, None, {}),
                    8: (F.NOTE_RST, 3, {}), 10: (0, 5, {}), 12: (None, None, {0: fx(F.FX_GLIDE, 0x180)}),
                    14: (50, 2, {1: fx(F.FX_SPEED, 3)})}),
        trk_rec(1, {0: (37, 5, {3: fx(F.FX_PITCH_UP, 0x123)}), 4: (40, 6, {0: fx(F.FX_SPEED_INS, 3)}),
                    15: (None, None, {2: fx(F.FX_RESET, 7)})}),
        trk_rec(2, {14: (None, None, {0: fx(F.FX_SPEED, 4)})}),
        trk_rec(4, {2: (61, 1, {}), 5: (None, None, {0: fx(F.FX_SPEED, 7)})}),
    )
    return build_stream(title='T&<"x">\'\x01', instruments=ins, arps=arps, pits=pits, positions=positions,
                        patterns=patterns, tracks=tracks)


def test_hand_song():
    print("hand-made song")
    data = hand_stream()
    song = F.read_song(data)
    v = F.At3View(song)
    a = v.song()
    check_eq(song.title, 'T&<"x">\'\x01', "title")
    check_eq((a["psg_type"], a["psg_frequency_hz"], a["mixing_output"], a["replay_hz"], a["reference_hz"]),
             ("ay", 1000000, "ABC", 50, 440), "song")
    check_eq((a["positions"], a["patterns"], a["tracks"], a["instruments"], a["arpeggios"], a["pitches"]),
             (3, 2, 6, 7, 4, 3), "counts")
    check_eq((a["initial_speed"], a["highlight"], a["secondary_highlight"], a["loop_start"], a["end_position"]),
             (5, 4, 4, 1, 2), "speed, highlights, loop")

    n, cells = v.instrument(1)
    check_eq((n.speed, n.looping, n.loop_start, n.end, len(cells)), (0, 1, 3, 4, 5), "LEAD header")
    check_eq([c.volume for c in cells], [15, 14, 13, 12, 12], "LEAD volumes")
    check_eq([(c.primary_arp_note, c.primary_arp_octave) for c in cells], [(0, 0), (0, 1), (0, 0), (0, 1), (0, 0)],
             "LEAD arpeggio")
    check_eq({c.link for c in cells}, {F.LINK_SOFT}, "LEAD links")
    n, cells = v.instrument(2)
    c = cells[0]
    check_eq((len(cells), n.looping, n.speed), (1, 1, 0), "HARD header")
    check_eq((F.AT3_LINK_NAMES[c.link], c.volume, c.ratio, c.hardware_envelope, c.secondary_pitch, c.primary_pitch),
             ("softwareToHardware", 0, 3, 10, -5, 0), "HARD cell")
    n, cells = v.instrument(3)
    check_eq((n.hole, n.name, len(cells), cells[0].link, cells[0].volume), (0, "", 1, F.LINK_SOFT, 15),
             "instrument used but never defined: a plain tone")
    n, cells = v.instrument(4)
    check_eq((n.hole, n.name, n.speed, len(cells), F.AT3_LINK_NAMES[cells[0].link], cells[0].volume),
             (1, "Empty", 255, 1, "noSoftwareNoHardware", 0), "hole = AT3's empty instrument")
    n, cells = v.instrument(5)
    check_eq((n.speed, n.looping, len(cells), [c.volume for c in cells]), (1, 0, 3, [15, 10, 5]), "SLOW")
    n, cells = v.instrument(6)
    check_eq((n.speed, n.looping, n.flags & F.IF_SPEED_MIXED, [c.volume for c in cells],
              [c.primary_arp_octave for c in cells]), (0, 1, F.IF_SPEED_MIXED, [15, 10, 15, 10], [0, 0, 1, 1]),
             "MIX (two envelope speeds)")

    x = v.expression(True, 1)
    check_eq((x.name, x.values, x.speed, x.loop_start, x.end), ("MAJ", [0, 4, 7], 0, 0, 2), "arpeggio MAJ")
    x = v.expression(True, 2)
    check_eq((x.name, x.values, x.hole), ("Empty", [0], 1), "arpeggio hole")
    x = v.expression(True, 3)
    check_eq((x.values, x.speed, x.loop_start, x.end, x.clamped), ([0, 12, -12, 63], 2, 3, 3, 0),
             "arpeggio UP: no loop = loop on the last value; 200 was clamped to 63 on reading")
    x = v.expression(False, 2)
    check_eq((x.name, x.values, x.speed, x.loop_start, x.end), ("VIB", [0, 3, 0, -3], 1, 0, 3), "pitch VIB")

    check_eq([(v.position(i)["pattern"], v.position(i)["height"], v.position(i)["transpose"],
               v.position(i)["marker"]) for i in range(3)],
             [(0, 16, [0, 0, 0], 0), (1, 8, [0, 12, -5], 7), (0, 16, [2, 0, 0], 0)], "positions")
    check_eq((v.pattern(0), v.pattern(1)),
             ({"track": [0, 1, 2], "linked": [-1, -1, -1], "speed_track": 0, "event_track": 0},
              {"track": [3, 4, 5], "linked": [0, -1, -1], "speed_track": 1, "event_track": 1}), "patterns")

    # track 0 (pattern 0, channel 0)
    check_eq(v.cell(0, 0), (True, 48, 1, [(0, F.FX_ARPTAB, 1)]), "cell: note, instrument, arpeggio table")
    check_eq(v.cell(0, 4)[:3], (True, 60, 2), "cell: note 61 is AT3's 60")
    check_eq(v.cell(0, 6)[:3], (True, 48, 0), "RST without instrument = note 48, instrument 0")
    check_eq(v.cell(0, 8)[:3], (True, 48, 0), "RST with an instrument = note 48, instrument 0")
    check_eq(v.cell(0, 10)[0], False, "an instrument without a note is dropped")
    check_eq(v.cell(0, 12), (True, -1, -1, [(0, F.FX_GLIDE, 0x180)]), "effect alone")
    check_eq(v.cell(0, 14), (True, 49, 2, []), "T goes to the speed track")
    check_eq(v.cell(1, 0), (True, 36, 5, [(3, F.FX_PITCH_UP, 0x123)]), "effect slot kept")
    check_eq(v.cell(1, 4)[3], [(0, F.FX_SPEED_INS, 3)], "forceInstrumentSpeed")
    check_eq(v.cell(1, 15)[3], [(2, F.FX_RESET, 7)], "reset")
    check_eq(v.track_used(2), False, "a track with only T is empty for AT3")
    check_eq([(r, v.speed(0, r)) for r in range(16) if v.speed(0, r)], [(14, 4)], "speed track 0: the last channel wins")
    check_eq([(r, v.speed(1, r)) for r in range(16) if v.speed(1, r)], [(5, 7), (14, 3)],
             "speed track 1 (through the linked track)")

    count, first = v.report()
    check_eq(count, [0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 1, 1, 0], "report")
    check_eq((first[F.L_INS_SPEED_FX], first[F.L_INS_ALONE], first[F.L_SPEED_CONFLICT], first[F.I_MARKER]),
             (6, 0, 0, 1), "report: where")
    lines = F.report_lines(v)
    check_eq(lines[0], "3 point(s) not mapped 1:1", "report text")

    text = F.to_aks(song)
    res = load_and_compare(text, song, v, "hand song")
    check_eq(res.title, clean(song.title), "title survives the XML escaping")
    check_eq(text.count("<note>"), 8, "notes written")
    tree = ET.fromstring(text)
    for cell in tree.iter("cell"):  # no instrument without its note
        if child(cell, "instrument") is not None:
            check(child(cell, "note") is not None, "an instrument element without its note")
    check_eq(tree.tag, "song", "root")
    check_eq(tree.find("formatVersion").text, "3.0", "formatVersion")
    track_indexes = [t.find("index").text for t in tree.find("subsongs/subsong/tracks")]
    check_eq(track_indexes, ["0", "1", "4"], "only the tracks with cells are written")
    sp_idx = [t.find("index").text for t in tree.find("subsongs/subsong/speedTracks")]
    check_eq(sp_idx, ["0", "1"], "speed tracks written")
    check_eq(len(list(tree.find("subsongs/subsong/eventTracks"))), 0, "no event track written")
    check_eq(len(list(tree.find("subsongs/subsong/positions"))), 3, "positions")
    return data, text


# =========================================================== the loader must be strict ===
def test_effect_digits():
    print("effect values past their digits")
    over = {0: fx(F.FX_SPEED_PIT, 0xE07), 1: fx(F.FX_VOL, 0xF5), 2: fx(F.FX_PITCH_UP, 0xFFF), 3: fx(F.FX_RESET, 0x17)}
    data = build_stream(loop=0, positions=((0, 0, 0, 0, 0, 0),),
                        tracks=(trk_rec(0, {3: (None, None, over)}), trk_rec(1, {0: (60, None, {1: fx(F.FX_ARP3, 0xFF)})})))
    song = F.read_song(data)
    v = F.At3View(song)
    check_eq(v.cell(0, 3)[3], [(0, F.FX_SPEED_PIT, 7), (1, F.FX_VOL, 5), (2, F.FX_PITCH_UP, 0xFFF), (3, F.FX_RESET, 7)],
             "values masked to AT3's digits")
    check_eq(v.cell(1, 0)[3], [(1, F.FX_ARP3, 0xFF)], "a value that fits is left alone")
    count, first = v.report()
    check_eq((count[F.L_FX_VALUE], first[F.L_FX_VALUE]), (1, 0), "reported once")
    load_and_compare(F.to_aks(song), song, v, "masked effects")
    # raw, the loader would have changed the song without a word
    text = F.to_aks(song).replace("<logicalValue>7</logicalValue>", "<logicalValue>3591</logicalValue>", 1)
    ld = AksLoader()
    ld.load(text)
    check(any("masked" in c for c in ld.corrections), "the unmasked value is what AT3 would silently mask")


def test_effect_checker():
    """CellEffectsChecker::checkEffects, one case per rule (the same table as at3_test.c)."""
    print("effects AT3's player clears")
    N, NO = 60, -1
    R = F.AT3_RST_NOTE
    VOL, VIN, VOUT, ARPT, ARP3, ARP4 = F.FX_VOL, F.FX_VOL_IN, F.FX_VOL_OUT, F.FX_ARPTAB, F.FX_ARP3, F.FX_ARP4
    PUP, PDN, FUP, FDN, GL, PT, RST = F.FX_PITCH_UP, F.FX_PITCH_DN, F.FX_FAST_UP, F.FX_FAST_DN, F.FX_GLIDE, F.FX_PTAB, F.FX_RESET
    SA, SI, SP = F.FX_SPEED_ARP, F.FX_SPEED_INS, F.FX_SPEED_PIT
    cases = [
        (NO, NO, [], set()),
        (NO, NO, [(0, RST, 3)], set()),
        (N, 3, [(0, VOL, 5), (1, VIN, 16), (2, ARPT, 1), (3, PT, 1)], set()),
        (NO, NO, [(0, VOL, 5), (1, VOL, 6)], {1}),
        (NO, NO, [(0, VOL, 1), (1, VOL, 2), (2, VOL, 3)], {1, 2}),
        (NO, NO, [(0, VIN, 16), (3, VOUT, 16)], {3}),
        (NO, NO, [(0, PUP, 5), (1, GL, 5)], {1}),
        (NO, NO, [(0, FDN, 5), (1, PDN, 5), (2, FUP, 5)], {1, 2}),
        (NO, NO, [(0, ARP3, 0x12), (1, ARPT, 1), (2, ARP4, 0x123)], {1, 2}),
        (NO, NO, [(1, PT, 1), (2, PT, 2)], {2}),
        (NO, NO, [(0, SI, 3), (1, SI, 4)], {1}),
        (NO, NO, [(0, SA, 3), (1, SA, 4)], {1}),
        (NO, NO, [(0, SP, 3), (1, SP, 4)], {1}),
        (NO, NO, [(0, SA, 3), (1, SP, 4)], set()),
        (NO, NO, [(0, RST, 3), (1, RST, 4)], {1}),
        (NO, NO, [(0, VIN, 16), (1, VOL, 5)], {1}),
        (NO, NO, [(0, SA, 3), (1, ARPT, 1)], {1}),
        (NO, NO, [(0, ARPT, 1), (1, SA, 3)], set()),
        (NO, NO, [(0, SP, 3), (1, PT, 1)], {1}),
        (NO, NO, [(0, PT, 1), (1, SP, 3)], set()),
        (NO, NO, [(0, PUP, 5), (1, RST, 3)], {0}),
        (NO, NO, [(0, VOL, 1), (1, VOL, 2), (2, RST, 3)], {0, 1}),
        (NO, NO, [(0, VOL, 5), (3, RST, 3)], {0}),
        (NO, NO, [(0, RST, 3), (1, VOL, 5)], {1}),
        (NO, NO, [(0, RST, 3), (1, VIN, 0)], {1}),
        (NO, NO, [(0, RST, 3), (1, VOUT, 16)], set()),
        (NO, NO, [(0, RST, 3), (1, ARPT, 0)], {1}),
        (NO, NO, [(0, RST, 3), (1, ARPT, 2)], set()),
        (NO, NO, [(0, RST, 3), (1, ARP3, 0)], {1}),
        (NO, NO, [(0, RST, 3), (1, PT, 0)], {1}),
        (NO, NO, [(0, RST, 3), (1, PUP, 0)], {1}),
        (NO, NO, [(0, RST, 3), (1, PUP, 5)], set()),
        (NO, NO, [(0, RST, 3), (1, GL, 5)], {1}),
        (NO, NO, [(0, RST, 0), (1, SA, 0)], {1}),
        (NO, NO, [(0, RST, 0), (1, SI, 0)], {1}),
        (NO, NO, [(0, RST, 0), (1, SP, 0)], {1}),
        (NO, NO, [(0, RST, 0), (1, SP, 1)], set()),
        (N, 3, [(0, GL, 5)], {0}),
        (N, 3, [(0, PUP, 0)], {0}),
        (N, 3, [(0, FDN, 0)], {0}),
        (N, 3, [(0, PUP, 5)], set()),
        (N, NO, [(0, GL, 0)], {0}),
        (N, NO, [(0, GL, 5)], set()),
        (N, NO, [(0, PUP, 0)], set()),
        (NO, NO, [(0, GL, 0)], set()),
        (NO, NO, [(0, GL, 5)], set()),
        (R, F.AT3_RST_INSTRUMENT, [(0, GL, 5)], {0}),
    ]
    for i, (note, ins, effects, want) in enumerate(cases):
        check_eq(F.cell_ignored(note, ins, effects), want, "checker case %d" % i)

    # the report counts the effects once per shared track, with the pattern of the first
    data = build_stream(loop=0, positions=((0, 0, 0, 0, 0, 0), (1, 0, 0, 0, 0, 0)), patterns=((1, 0, 4, 5),),
                        tracks=(trk_rec(0, {2: (60, 3, {0: fx(GL, 4), 1: fx(VOL, 5), 2: fx(VOL, 6)})}),
                                trk_rec(4, {2: (60, None, {0: fx(GL, 4)})})))
    v = F.At3View(F.read_song(data))
    count, first = v.report()
    check_eq((count[F.L_FX_IGNORED], first[F.L_FX_IGNORED]), (2, 0), "glide next to an instrument, a second volume")
    check_eq(v.cell(0, 2)[3], [(0, GL, 4), (1, VOL, 5), (2, VOL, 6)], "the cell is written as it is")


# =========================================================== the loader must be strict ===
def test_loader_strictness(text, song, view):
    print("the loader's strictness")

    def broken(old, new, what, errors=False, silent=False, corrections=False, count=1):
        t = text.replace(old, new, count)
        check(t != text, what + ": the mutation applies")
        ld = AksLoader()
        if not AksLoader.matches(t):
            return ld, None
        res = ld.load(t)
        got = (bool(ld.errors), bool(ld.silent), bool(ld.corrections))
        check_eq(got, (errors, silent, corrections), what)
        return ld, res

    check(not AksLoader.matches(text.replace("<formatVersion>3.0<", "<formatVersion>3.1<")), "formatVersion 3.1 refused")
    check(not AksLoader.matches(text.replace("<song ", "<sung ").replace("</song>", "</sung>")), "root must be song")
    broken("<markerColor>%d</markerColor>" % F.AT3_MARKER_COLOR, "<markerColor>0</markerColor>",
           "a zero marker color drops every position without a word", silent=True)
    broken("<link>softwareOnly</link>", "<link>software</link>", "an unknown link drops every instrument", errors=True)
    broken("<cells>", "<xcells>", "no <cells>: instruments dropped", errors=True)
    broken("<speedTrackIndex>", "<xspeedTrackIndex>", "a pattern without its speed track: patterns dropped", silent=True,
           errors=True)
    broken("<patternIndex>1</patternIndex>", "<patternIndex>5</patternIndex>", "a position on a missing pattern",
           errors=True)
    broken("<primaryArpeggioOctave>1</primaryArpeggioOctave>", "<primaryArpeggioOctave>11</primaryArpeggioOctave>",
           "an arpeggio octave past 10 is corrected by AT3", corrections=True)
    broken("<logicalValue>291</logicalValue>", "<logicalValue>5000</logicalValue>",
           "an effect value past its digits is masked by AT3", corrections=True)
    broken("<hardwareEnvelope>10</hardwareEnvelope>", "<hardwareEnvelope>7</hardwareEnvelope>",
           "a hardware envelope shape below 8 is corrected by AT3", corrections=True)
    broken("<values>", "<xvalues>", "an expression without <values>: dropped", errors=True)
    t = text.replace("<instrument>3</instrument>", "<instrument>-3</instrument>")  # absent instrument
    res = AksLoader().load(t)
    check(any(c["instrument"] is None for tr in res.sub.tracks.values() for c in tr.values()),
          "a negative instrument means absent")


# ================================================================= robustness of the tool ===
def test_corrupt_streams(data):
    print("corrupt streams")
    rejected = 0
    for n in range(len(data)):
        try:
            F.read_song(data[:n])
        except F.Fm1cError:
            rejected += 1
    check_eq(rejected, len(data), "every truncation is refused (and with Fm1cError only)")
    for what, bad in (
            ("magic", b"FM1X" + data[4:]),
            ("format", data[:4] + b"\x02" + data[5:]),
            ("rows 0", data[:134] + b"\x00" + data[135:]),
            ("end marker", data[:-1] + b"\x00")):
        try:
            F.read_song(bad)
            check(False, what + " accepted")
        except F.Fm1cError:
            check(True, what)
    rng = random.Random(20240601)
    ok = refused = 0
    for it in range(400):
        m = bytearray(data)
        for _ in range(rng.choice((1, 1, 2, 3))):
            m[rng.randrange(len(m))] = rng.randrange(256)
        try:
            song = F.read_song(bytes(m))
        except F.Fm1cError:
            refused += 1
            continue
        except Exception as e:  # noqa: BLE001
            check(False, "mutation %d: %s: %s" % (it, type(e).__name__, e))
            continue
        try:
            view = F.At3View(song)
            text = F.to_aks(song)
        except Exception as e:  # noqa: BLE001
            check(False, "mutation %d: the conversion raised %s: %s" % (it, type(e).__name__, e))
            continue
        ok += 1
        load_and_compare(text, song, view, "mutation %d" % it)
    print("  %d mutations converted, %d refused" % (ok, refused))
    check(ok > 50 and refused > 20, "the mutations exercise both paths")


# ====================================================================== the CLI ===
def test_cli(data):
    print("command line")
    work = os.path.join(ROOT, "build", "at3_aks_test")
    build_existed = os.path.isdir(os.path.join(ROOT, "build"))
    os.makedirs(work, exist_ok=True)
    src = os.path.join(work, "hand.fm1c")
    dst = os.path.join(work, "hand.aks")
    try:
        with open(src, "wb") as f:
            f.write(data)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc = F.main([src, dst])
        check_eq(rc, 0, "exit code")
        check("3 point(s) not mapped 1:1" in err.getvalue(), "the report is printed")
        with open(dst, encoding="utf-8", newline="") as f:
            text = f.read()
        check_eq(text, F.to_aks(F.read_song(data)), "the file is the converted song")
        check("\r" not in text, "LF line ends")
        check(text.startswith('<?xml version="1.0" encoding="UTF-8"?>\n<song xmlns:aks='), "XML header")
        with contextlib.redirect_stderr(io.StringIO()):
            check_eq(F.main([src, dst, "--strict"]), 2, "--strict fails when something is lost")
            check_eq(F.main([src, dst, "-q"]), 0, "-q")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                check_eq(F.main([src, "--dump", "-q"]), 0, "--dump")
            check_eq(out.getvalue(), F.At3View(F.read_song(data)).dump(), "--dump prints the view")
            check_eq(F.main([os.path.join(work, "missing.fm1c")]), 1, "a missing file")
            with open(src, "wb") as f:
                f.write(data[:100])
            check_eq(F.main([src, dst]), 1, "a truncated file")
    finally:
        for name in os.listdir(work):
            os.remove(os.path.join(work, name))
        os.rmdir(work)
        if not build_existed:
            os.rmdir(os.path.join(ROOT, "build"))


# ============================================================ the fixtures of at3_test.c ===
def test_c_fixtures(directory):
    print("fixtures of at3_test.c in " + directory)
    seen = 0
    for name in ("at3_fixture", "at3_demo", "at3_default", "at3_random"):
        fm1c = os.path.join(directory, name + ".fm1c")
        txt = os.path.join(directory, name + ".txt")
        if not (os.path.exists(fm1c) and os.path.exists(txt)):
            print("  %s: not there, skipped" % name)
            continue
        seen += 1
        with open(fm1c, "rb") as f:
            song = F.read_song(f.read())
        with open(txt, encoding="utf-8", newline="") as f:
            want = f.read().replace("\r\n", "\n")
        view = F.At3View(song)
        got = view.dump()
        if got != want:
            gl, wl = got.split("\n"), want.split("\n")
            i = next((k for k in range(min(len(gl), len(wl))) if gl[k] != wl[k]), min(len(gl), len(wl)))
            check(False, "%s: the Python view differs from the C one at line %d: %r / %r" % (
                name, i + 1, gl[i] if i < len(gl) else None, wl[i] if i < len(wl) else None))
        else:
            check(True, name + ": the Python view is the C view")
        load_and_compare(F.to_aks(song), song, view, name)
    return seen


def main(argv):
    directory = argv[1] if len(argv) > 1 else os.path.join(ROOT, "build", "host")
    data, text = test_hand_song()
    song = F.read_song(data)
    test_loader_strictness(text, song, F.At3View(song))
    test_effect_digits()
    test_effect_checker()
    test_corrupt_streams(data)
    test_cli(data)
    test_c_fixtures(directory)
    print("at3_aks: %d checks, %d failed" % (checks, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
