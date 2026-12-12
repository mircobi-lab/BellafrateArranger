#!/usr/bin/env python3
"""Genera gli stili di fabbrica di Bellafrate Arranger (file MIDI nel formato descritto in docs/FORMATO-STILI.md).

Stili originali MBStudio91: POP 8, VALZER LISCIO, POLKA, SLOW ROCK.
Tutte le parti sono scritte sull'accordo DO 7+ (DO MI SOL SI), come negli stili Yamaha.
Uso:  python3 tools/make_styles.py Assets/styles
"""
import os
import struct
import sys

PPQ = 480
PARTS = ["PERC", "DRUM", "BASS", "ACC1", "ACC2", "PAD", "PHRASE1", "PHRASE2"]
CHANNEL = {p: 8 + i for i, p in enumerate(PARTS)}          # canali 9-16 (base 0: 8-15), come gli stili Yamaha
ORDER = ["Intro A", "Intro B", "Intro C", "Main A", "Main B", "Main C", "Main D",
         "Fill In AA", "Fill In BB", "Fill In CC", "Fill In DD", "Fill In BA",
         "Ending A", "Ending B", "Ending C"]

# batteria GM
K, SN, SS, CL, HH, PH, OH, CR, RD, TB, CB, SH = 36, 38, 37, 39, 42, 44, 46, 49, 51, 54, 56, 70
TOMS = [50, 48, 47, 45, 43, 41]
STICKS = 31


def vlq(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    return bytes(reversed(out))


class Style:
    def __init__(self, name, tempo, num, den, programs, volumes):
        self.name, self.tempo, self.num, self.den = name, tempo, num, den
        self.bpb = num * 4 / den
        self.programs, self.volumes = programs, volumes
        self.secs = {}            # nome -> (battute, eventi)

    def section(self, name, bars):
        ev = []
        self.secs[name] = (bars, ev)
        return Sec(self, ev, bars)

    def write(self, path):
        # battuta 1: impostazione (suoni e volumi); le sezioni partono dalla battuta 2
        bar = int(self.bpb * PPQ)
        pos = bar
        markers = []
        tracks = {p: [] for p in PARTS}
        for p in PARTS:
            ch = CHANNEL[p]
            if p in ("DRUM", "PERC"):
                tracks[p] += [(0, bytes([0xB0 | ch, 0, 127])), (0, bytes([0xB0 | ch, 32, 0]))]
            if p in self.programs:
                tracks[p].append((0, bytes([0xC0 | ch, self.programs[p]])))
            tracks[p] += [(0, bytes([0xB0 | ch, 7, self.volumes.get(p, 100)])), (0, bytes([0xB0 | ch, 91, 40]))]
        for name in ORDER:
            if name not in self.secs:
                continue
            bars, ev = self.secs[name]
            markers.append((pos, name))
            for part, beat, length, pitch, vel in ev:
                ch = CHANNEL[part]
                t0 = pos + int(round(beat * PPQ))
                t1 = pos + int(round((beat + length) * PPQ)) - 1
                t1 = min(t1, pos + bars * bar - 1)
                tracks[part].append((t0, bytes([0x90 | ch, pitch, max(1, min(127, vel))])))
                tracks[part].append((t1, bytes([0x80 | ch, pitch, 0])))
            pos += bars * bar

        def chunk(events, name=None, extra=b""):
            data = bytearray()
            if name:
                data += b"\x00\xff\x03" + vlq(len(name)) + name.encode()
            data += extra
            events.sort(key=lambda e: (e[0], 0 if e[1][0] & 0xF0 == 0x80 else 1))
            last = 0
            for t, b in events:
                data += vlq(t - last) + b
                last = t
            data += vlq(max(0, pos - last)) + b"\xff\x2f\x00"
            return b"MTrk" + struct.pack(">I", len(data)) + bytes(data)

        us = int(60_000_000 / self.tempo)
        conductor = []
        conductor.append((0, b"\xff\x51\x03" + us.to_bytes(3, "big")))
        dd = {2: 1, 4: 2, 8: 3}[self.den]
        conductor.append((0, bytes([0xFF, 0x58, 4, self.num, dd, 24, 8])))
        conductor.append((0, b"\xff\x01" + vlq(len("MBSTUDIO91")) + b"MBSTUDIO91"))
        for t, m in markers:
            conductor.append((t, b"\xff\x06" + vlq(len(m)) + m.encode()))
        out = b"MThd" + struct.pack(">IHHH", 6, 1, 1 + len(PARTS), PPQ)
        out += chunk(conductor, self.name)
        for p in PARTS:
            out += chunk(tracks[p], p)
        with open(path, "wb") as f:
            f.write(out)


class Sec:
    def __init__(self, style, ev, bars):
        self.s, self.ev, self.bars = style, ev, bars

    def n(self, part, beat, length, pitch, vel=90):
        if 0 <= beat < self.bars * self.s.bpb:
            self.ev.append((part, beat, length, pitch, vel))

    def chord(self, part, beat, length, pitches, vel=80):
        for p in pitches:
            self.n(part, beat, length, p, vel)

    def drums(self, bar, hits, part="DRUM"):
        for beat, note, vel in hits:
            self.n(part, bar * self.s.bpb + beat, 0.1, note, vel)


# accordi della sorgente (DO maggiore): voci per piano, pad, chitarra
C_TRI, C_TRI2 = [60, 64, 67], [64, 67, 72]
PROG = {  # gradi usati in intro e finali (scritti in DO, il motore li sposta sull'accordo suonato)
    "C": ([60, 64, 67], 36), "F": ([60, 65, 69], 41), "G": ([59, 62, 67], 43),
    "Am": ([60, 64, 69], 45), "Dm": ([62, 65, 69], 38), "G7": ([59, 65, 67], 43),
}


def fill_drums(sec, bar, bpb, power, sub=4):
    """Fill di batteria nell'ultima metà della battuta, più fitto con power."""
    start = bpb / 2
    step = 1 / sub
    n = int(round((bpb - start) / step))
    toms = TOMS if power >= 2 else [SN, SN, 48, 45]
    for i in range(n):
        b = start + i * step
        if power == 0 and i % 2:
            continue
        note = toms[min(len(toms) - 1, i * len(toms) // n)] if i >= n // 2 else SN
        sec.drums(bar, [(b, note, 70 + i * 4)])
    sec.drums(bar, [(0, K, 110), (0, HH, 80)])


def ending_hit(sec, beat, chord="C", length=2.5, crash=True):
    tri, bass = PROG[chord]
    sec.chord("ACC1", beat, length, tri, 90)
    sec.chord("PAD", beat, length, [p - 12 for p in tri] + tri, 70)
    sec.n("BASS", beat, length, bass, 105)
    sec.drums(0, [(beat, K, 120)] + ([(beat, CR, 115)] if crash else []))


def progression(sec, chords, bpb, acc="ACC1", bass_rhythm=None, pad=True):
    for i, name in enumerate(chords):
        tri, bass = PROG[name]
        b0 = i * bpb
        sec.chord(acc, b0, bpb - 0.1, tri, 75)
        if pad:
            sec.chord("PAD", b0, bpb, [p - 12 for p in tri], 55)
        for off, ln in (bass_rhythm or [(0, bpb - 0.1)]):
            sec.n("BASS", b0 + off, ln, bass, 95)


# ---------------------------------------------------------------- POP 8
def pop8():
    st = Style("POP 8", 100, 4, 4,
               {"BASS": 33, "ACC1": 4, "ACC2": 25, "PAD": 89, "PHRASE1": 61, "PHRASE2": 48},
               {"DRUM": 110, "PERC": 80, "BASS": 105, "ACC1": 90, "ACC2": 80, "PAD": 70, "PHRASE1": 80, "PHRASE2": 70})

    def groove(sec, bar, level):
        hats = []
        for i in range(8 if level < 3 else 16):
            step = 0.5 if level < 3 else 0.25
            note = RD if level == 2 else HH
            hats.append((i * step, note, 95 if (i * step) % 1 == 0 else 65))
        kicks = {0: [0, 1.5, 2], 1: [0, 1.5, 2, 2.5], 2: [0, 1.5, 2, 3.5], 3: [0, 0.75, 1.5, 2, 2.75, 3.5]}[level]
        hits = hats + [(k, K, 110) for k in kicks] + [(1, SN, 105), (3, SN, 110)]
        if level >= 1:
            hits.append((3.5, OH, 70))
        if level == 3:
            hits += [(1, CL, 80), (3, CL, 85)]
        sec.drums(bar, hits)
        if level >= 1:
            sec.drums(bar, [(i * 0.25, SH, 55 + (i % 2) * 15) for i in range(16)], "PERC")
        if level >= 2:
            sec.drums(bar, [(1, TB, 80), (3, TB, 85)], "PERC")

    bass_lines = {
        0: [[(0, 1.4, 36), (1.5, .4, 36), (2, .9, 43), (3, .4, 36), (3.5, .4, 40)],
            [(0, 1.4, 36), (1.5, .4, 36), (2, .9, 43), (3, .4, 45), (3.5, .4, 43)]],
        1: [[(i * .5, .4, 36 if i != 7 else 43) for i in range(8)]] * 2,
        2: [[(i * .5, .4, 36 if i % 2 == 0 else 48) for i in range(8)]] * 2,
        3: [[(0, .6, 36), (.75, .2, 36), (1, .4, 48), (1.5, .4, 36), (2, .6, 43), (2.75, .2, 43), (3, .4, 45), (3.5, .4, 40)]] * 2,
    }
    for letter, level, bars in (("A", 0, 2), ("B", 1, 2), ("C", 2, 4), ("D", 3, 4)):
        s = st.section("Main " + letter, bars)
        for bar in range(bars):
            b0 = bar * 4
            groove(s, bar, level)
            for beat, ln, p in bass_lines[level][bar % 2]:
                s.n("BASS", b0 + beat, ln, p, 100 if beat % 1 == 0 else 85)
            if level == 0:
                s.chord("ACC1", b0, 1.8, C_TRI, 80); s.chord("ACC1", b0 + 2, 1.8, C_TRI, 72)
            elif level == 1:
                for k in range(4):
                    s.chord("ACC1", b0 + k + .5, .35, C_TRI if k % 2 == 0 else C_TRI2, 78)
                for k, p in enumerate([48, 55, 60, 64, 67, 64, 60, 55]):
                    s.n("ACC2", b0 + k * .5, .45, p, 70)
            elif level == 2:
                for k in range(8):
                    s.chord("ACC1", b0 + k * .5, .3, C_TRI2 if k in (0, 3, 6) else C_TRI, 85 if k in (0, 3, 6) else 60)
                s.chord("PAD", b0, 4, [55, 60, 64, 67], 60)
            else:
                s.chord("ACC1", b0, 1.4, C_TRI2, 85); s.chord("ACC1", b0 + 1.5, .4, C_TRI, 75)
                s.chord("ACC1", b0 + 2.5, .4, C_TRI, 75); s.chord("ACC1", b0 + 3.5, .5, C_TRI2, 85)
                for k, p in enumerate([48, 55, 60, 64, 67, 72, 67, 64]):
                    s.n("ACC2", b0 + k * .5, .45, p, 72)
                s.chord("PAD", b0, 4, [55, 60, 64, 67], 62)
                s.n("PHRASE2", b0, 4, 76 if bar % 2 == 0 else 74, 55)
                if bar % 2 == 1:
                    for k, p in enumerate([72, 74, 76, 79, 76, 74]):
                        s.n("PHRASE1", b0 + 1 + k * .5, .45, p, 85)
        if level == 3:
            s.drums(0, [(0, CR, 110)])

    for letter, level in (("AA", 0), ("BB", 1), ("CC", 2), ("DD", 3)):
        s = st.section("Fill In " + letter, 1)
        fill_drums(s, 0, 4, level)
        s.drums(0, [(1, SN, 100), (.5, HH, 70), (1.5, HH, 70)])
        for beat, ln, p in [(0, 1, 36), (1, .5, 36), (2, .5, 43), (2.5, .5, 45), (3, .5, 43), (3.5, .5, 40)]:
            s.n("BASS", beat, ln, p, 95)
        s.chord("ACC1", 0, 1.5, C_TRI2, 85); s.chord("ACC1", 2.5, .4, C_TRI, 80); s.chord("ACC1", 3.5, .4, C_TRI2, 85)
        if level >= 2:
            s.chord("PAD", 0, 4, [55, 60, 64, 67], 60)

    s = st.section("Fill In BA", 1)          # break
    s.drums(0, [(0, K, 120), (0, CR, 110), (3.5, SN, 90), (3.75, SN, 100)])
    s.n("BASS", 0, .5, 36, 110)
    s.chord("ACC1", 0, .5, C_TRI2, 95)

    s = st.section("Intro A", 4)
    progression(s, ["C", "Am", "F", "G"], 4, bass_rhythm=[(0, 1.4), (1.5, .4), (2, 1.9)])
    for bar in range(3):
        s.drums(bar, [(i * .5, HH, 80 if i % 2 == 0 else 55) for i in range(8)] + [(0, K, 100), (2, K, 95), (1, SS, 80), (3, SS, 85)])
    fill_drums(s, 3, 4, 1)
    s = st.section("Intro B", 1)
    s.drums(0, [(b, STICKS, 100) for b in range(4)])
    s = st.section("Intro C", 2)
    progression(s, ["C", "G"], 4, pad=False, bass_rhythm=[])
    for bar in range(2):
        for k, p in enumerate([48, 55, 60, 64, 67, 64, 60, 55]):
            s.n("ACC2", bar * 4 + k * .5, .45, p - (1 if bar == 1 and p in (60, 72) else 0), 70)

    s = st.section("Ending A", 2)
    progression(s, ["F", "G"], 2, bass_rhythm=[(0, 1.9)])
    s.drums(0, [(i * .5, HH, 80) for i in range(8)] + [(0, K, 110), (1, SN, 100), (2, K, 110), (3, SN, 105), (3.5, SN, 90), (3.75, SN, 100)])
    ending_hit(Sec(st, s.ev, 2), 4, "C", 3.5)
    s = st.section("Ending B", 1)
    ending_hit(s, 0, "C", 3.5)
    s = st.section("Ending C", 4)
    progression(s, ["Am", "F", "G7", "C"], 4, bass_rhythm=[(0, 1.9), (2, 1.9)])
    for bar in range(3):
        s.drums(bar, [(i * .5, HH, 75) for i in range(8)] + [(0, K, 100), (2, K, 95), (1, SN, 90), (3, SN, 95)])
    s.drums(3, [(0, K, 120), (0, CR, 115)])
    return st


# ---------------------------------------------------------------- VALZER LISCIO
def valzer():
    st = Style("VALZER LISCIO", 165, 3, 4,
               {"BASS": 32, "ACC1": 21, "ACC2": 24, "PAD": 48, "PHRASE1": 71, "PHRASE2": 73},
               {"DRUM": 95, "PERC": 70, "BASS": 105, "ACC1": 92, "ACC2": 80, "PAD": 70, "PHRASE1": 85, "PHRASE2": 75})

    def bar(s, b, level, second):
        b0 = b * 3
        s.n("BASS", b0, .9, 43 if second else 36, 105)
        if level >= 2 and second:
            s.n("BASS", b0 + 2, .9, 40, 80)
        s.chord("ACC1", b0 + 1, .45, C_TRI, 80); s.chord("ACC1", b0 + 2, .45, C_TRI, 72)
        hits = [(0, K, 105), (1, HH, 70), (2, HH, 65), (1, SN, 45 + level * 10), (2, SN, 40 + level * 10)]
        if level >= 3:
            hits += [(2.5, HH, 50)]
        s.drums(b, hits)
        if level >= 1:
            for k, p in enumerate([55, 60, 64, 67, 64, 60]):
                s.n("ACC2", b0 + k * .5, .45, p, 65)
        if level >= 2:
            s.chord("PAD", b0, 3, [55, 60, 64], 55)
        if level >= 3:
            s.drums(b, [(1, TB, 70), (2, TB, 65)], "PERC")
            line = [76, 79, 76, 74, 72, 74] if not second else [72, 76, 79, 81, 79, 76]
            for k, p in enumerate(line):
                s.n("PHRASE1", b0 + k * .5, .45, p, 80)
            s.n("PHRASE2", b0, 3, 79 if second else 76, 50)

    for letter, level in (("A", 0), ("B", 1), ("C", 2), ("D", 3)):
        s = st.section("Main " + letter, 2 if level < 2 else 4)
        for b in range(s.bars):
            bar(s, b, level, b % 2 == 1)
    for letter, level in (("AA", 0), ("BB", 1), ("CC", 2), ("DD", 3)):
        s = st.section("Fill In " + letter, 1)
        fill_drums(s, 0, 3, level, sub=4 if level >= 2 else 2)
        s.n("BASS", 0, .9, 36, 100); s.n("BASS", 1, .9, 43, 90); s.n("BASS", 2, .9, 45, 90)
        s.chord("ACC1", 0, .9, C_TRI2, 85)
        if level >= 2:
            for k, p in enumerate([72, 74, 76, 77, 79, 81]):
                s.n("PHRASE1", k * .5, .45, p, 80)
    s = st.section("Fill In BA", 1)
    s.drums(0, [(0, K, 115), (0, CR, 100), (2.5, SN, 90)])
    s.n("BASS", 0, .5, 36, 110); s.chord("ACC1", 0, .5, C_TRI2, 95)

    s = st.section("Intro A", 4)
    progression(s, ["C", "G7", "G7", "C"], 3, bass_rhythm=[(0, .9)])
    for b in range(4):
        s.drums(b, [(0, K, 95), (1, HH, 65), (2, HH, 60)])
        for k, p in enumerate([79, 76, 72] if b % 2 == 0 else [74, 77, 79]):
            s.n("PHRASE1", b * 3 + k, .9, p, 80)
    s = st.section("Intro B", 1)
    s.drums(0, [(b, STICKS, 100) for b in range(3)])
    s = st.section("Intro C", 2)
    progression(s, ["C", "G7"], 3, pad=True, bass_rhythm=[(0, .9)])
    s = st.section("Ending A", 2)
    progression(s, ["G7"], 3, bass_rhythm=[(0, .9)])
    for k, p in enumerate([74, 77, 79]):
        s.n("PHRASE1", k, .9, p, 85)
    s.drums(0, [(0, K, 100), (1, SN, 70), (2, SN, 80)])
    ending_hit(Sec(st, s.ev, 2), 3, "C", 2.5)
    s = st.section("Ending B", 1)
    ending_hit(s, 0, "C", 2.5)
    s = st.section("Ending C", 4)
    progression(s, ["F", "C", "G7", "C"], 3, bass_rhythm=[(0, .9)])
    s.drums(3, [(0, K, 115), (0, CR, 105)])
    return st


# ---------------------------------------------------------------- POLKA
def polka():
    st = Style("POLKA", 128, 2, 4,
               {"BASS": 58, "ACC1": 21, "ACC2": 24, "PAD": 48, "PHRASE1": 56, "PHRASE2": 71},
               {"DRUM": 100, "PERC": 70, "BASS": 105, "ACC1": 92, "ACC2": 80, "PAD": 65, "PHRASE1": 85, "PHRASE2": 75})

    def bar(s, b, level, second):
        b0 = b * 2
        s.n("BASS", b0, .45, 36 if not second else 43, 105)
        s.n("BASS", b0 + 1, .45, 43 if not second else 36, 95)
        s.chord("ACC1", b0 + .5, .3, C_TRI, 82); s.chord("ACC1", b0 + 1.5, .3, C_TRI, 76)
        s.drums(b, [(0, K, 105), (1, K, 95), (.5, SN, 75 + level * 8), (1.5, SN, 70 + level * 8)])
        if level >= 1:
            s.drums(b, [(i * .5, HH, 60) for i in range(4)])
            s.chord("ACC2", b0 + .5, .25, [55, 60, 64], 60); s.chord("ACC2", b0 + 1.5, .25, [55, 60, 64], 60)
        if level >= 2:
            s.chord("PAD", b0, 2, [55, 60, 64], 50)
            s.drums(b, [(.5, TB, 70), (1.5, TB, 70)], "PERC")
        if level >= 3:
            line = [72, 76, 79, 76] if not second else [77, 76, 74, 72]
            for k, p in enumerate(line):
                s.n("PHRASE1", b0 + k * .5, .4, p, 85)

    for letter, level in (("A", 0), ("B", 1), ("C", 2), ("D", 3)):
        s = st.section("Main " + letter, 2 if level < 2 else 4)
        for b in range(s.bars):
            bar(s, b, level, b % 2 == 1)
    for letter, level in (("AA", 0), ("BB", 1), ("CC", 2), ("DD", 3)):
        s = st.section("Fill In " + letter, 1)
        fill_drums(s, 0, 2, level)
        s.n("BASS", 0, .45, 36, 100); s.n("BASS", .5, .45, 40, 90); s.n("BASS", 1, .45, 43, 90); s.n("BASS", 1.5, .45, 45, 95)
        s.chord("ACC1", 0, .4, C_TRI2, 85)
    s = st.section("Fill In BA", 1)
    s.drums(0, [(0, K, 115), (0, CR, 100), (1.5, SN, 90), (1.75, SN, 95)])
    s.n("BASS", 0, .4, 36, 110); s.chord("ACC1", 0, .4, C_TRI2, 95)

    s = st.section("Intro A", 4)
    for b, (name, sec) in enumerate([("C", False), ("C", True), ("G7", False), ("G7", True)]):
        tri, bass = PROG[name]
        s.n("BASS", b * 2, .45, bass, 100); s.n("BASS", b * 2 + 1, .45, bass + 7 if bass < 40 else bass - 5, 90)
        s.chord("ACC1", b * 2 + .5, .3, tri, 80); s.chord("ACC1", b * 2 + 1.5, .3, tri, 76)
        s.drums(b, [(0, K, 100), (1, K, 90), (.5, SN, 75), (1.5, SN, 70)])
    s = st.section("Intro B", 1)
    s.drums(0, [(0, STICKS, 100), (1, STICKS, 100)])
    s = st.section("Intro C", 2)
    progression(s, ["C", "G7"], 2, bass_rhythm=[(0, .45), (1, .45)])
    s = st.section("Ending A", 2)
    progression(s, ["G7"], 2, bass_rhythm=[(0, .45), (1, .45)])
    s.drums(0, [(0, K, 100), (.5, SN, 80), (1, SN, 85), (1.5, SN, 95)])
    ending_hit(Sec(st, s.ev, 2), 2, "C", 1.5)
    s = st.section("Ending B", 1)
    ending_hit(s, 0, "C", 1.5)
    s = st.section("Ending C", 4)
    progression(s, ["F", "C", "G7", "C"], 2, bass_rhythm=[(0, .45), (1, .45)])
    s.drums(3, [(0, K, 115), (0, CR, 105)])
    return st


# ---------------------------------------------------------------- SLOW ROCK (terzine)
def slowrock():
    st = Style("SLOW ROCK", 66, 4, 4,
               {"BASS": 33, "ACC1": 0, "ACC2": 27, "PAD": 48, "PHRASE1": 65, "PHRASE2": 52},
               {"DRUM": 100, "PERC": 70, "BASS": 105, "ACC1": 92, "ACC2": 75, "PAD": 70, "PHRASE1": 80, "PHRASE2": 65})
    T = 1 / 3

    def bar(s, b, level):
        b0 = b * 4
        hat = RD if level >= 2 else HH
        hits = [(i * T, hat, 90 if i % 3 == 0 else 55) for i in range(12)]
        hits += [(0, K, 105), (2, K, 100), (2 + 2 * T, K, 80), (1, SN, 100), (3, SN, 105)]
        if level == 3 and b % 2 == 1:
            hits += [(3 + T, SN, 70), (3 + 2 * T, SN, 85)]
        s.drums(b, hits)
        for beat, ln, p in [(0, 1.6, 36), (2, .6, 43), (2 + 2 * T, .3, 45), (3, .9, 43)]:
            s.n("BASS", b0 + beat, ln, p, 100)
        arp = [60, 64, 67, 72, 67, 64] * 2
        for i, p in enumerate(arp):
            s.n("ACC1", b0 + i * T, T * .95, p, 80 if i % 3 == 0 else 60)
        if level >= 1:
            s.chord("PAD", b0, 4, [55, 60, 64, 67], 55)
        if level >= 2:
            for i, p in enumerate([48, 55, 60, 64]):
                s.n("ACC2", b0 + i, .9, p, 65)
        if level >= 3:
            line = [76, 74, 72] if b % 2 == 0 else [72, 74, 76, 79]
            for k, p in enumerate(line):
                s.n("PHRASE1", b0 + 1 + k * (2 * T), 2 * T * .95, p, 80)
            s.n("PHRASE2", b0, 4, 67, 50)

    for letter, level in (("A", 0), ("B", 1), ("C", 2), ("D", 3)):
        s = st.section("Main " + letter, 2)
        for b in range(2):
            bar(s, b, level)
        if level == 3:
            s.drums(0, [(0, CR, 105)])
    for letter, level in (("AA", 0), ("BB", 1), ("CC", 2), ("DD", 3)):
        s = st.section("Fill In " + letter, 1)
        hits = [(0, K, 105), (1, SN, 100)] + [(2 + i * T, [SN, SN, 48, 47, 45, 43][i], 75 + i * 6) for i in range(6)]
        if level == 0:
            hits = [(0, K, 100), (1, SN, 95), (3, SN, 100), (3 + T, SN, 80), (3 + 2 * T, SN, 90)]
        s.drums(0, hits)
        for i, p in enumerate([60, 64, 67, 72, 67, 64]):
            s.n("ACC1", i * T, T * .95, p, 75)
        s.chord("ACC1", 2, 1.9, C_TRI2, 80)
        s.n("BASS", 0, 1.9, 36, 100); s.n("BASS", 2, .9, 43, 95); s.n("BASS", 3, .9, 45, 95)
    s = st.section("Fill In BA", 1)
    s.drums(0, [(0, K, 115), (0, CR, 105), (3 + T, SN, 80), (3 + 2 * T, SN, 95)])
    s.n("BASS", 0, 1, 36, 110); s.chord("ACC1", 0, 1, C_TRI2, 90)

    s = st.section("Intro A", 4)
    for b, name in enumerate(["C", "Am", "F", "G"]):
        tri, bass = PROG[name]
        for i in range(12):
            s.n("ACC1", b * 4 + i * T, T * .95, (tri + [tri[0] + 12])[[0, 1, 2, 3, 2, 1][i % 6]], 80 if i % 3 == 0 else 58)
        s.n("BASS", b * 4, 3.9, bass, 95)
        s.chord("PAD", b * 4, 4, [p - 12 for p in tri], 50)
        s.drums(b, [(i * T, HH, 80 if i % 3 == 0 else 45) for i in range(12)] + [(0, K, 95)])
    s = st.section("Intro B", 1)
    s.drums(0, [(b, STICKS, 100) for b in range(4)])
    s = st.section("Intro C", 2)
    for b, name in enumerate(["C", "G"]):
        tri, bass = PROG[name]
        for i in range(12):
            s.n("ACC1", b * 4 + i * T, T * .95, (tri + [tri[0] + 12])[[0, 1, 2, 3, 2, 1][i % 6]], 78 if i % 3 == 0 else 55)
    s = st.section("Ending A", 2)
    tri, bass = PROG["G"]
    s.chord("ACC1", 0, 3.5, tri, 80); s.n("BASS", 0, 3.5, bass, 95)
    s.drums(0, [(0, K, 100), (1, SN, 95), (3, SN, 100), (3 + T, SN, 80), (3 + 2 * T, SN, 95)])
    ending_hit(Sec(st, s.ev, 2), 4, "C", 3.8)
    s = st.section("Ending B", 1)
    ending_hit(s, 0, "C", 3.8)
    s = st.section("Ending C", 4)
    for b, name in enumerate(["F", "C", "G7", "C"]):
        tri, bass = PROG[name]
        s.chord("ACC1", b * 4, 3.9, tri, 78); s.n("BASS", b * 4, 3.9, bass, 95)
        s.chord("PAD", b * 4, 4, [p - 12 for p in tri], 55)
    s.drums(3, [(0, K, 115), (0, CR, 105)])
    return st


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "Assets/styles"
    os.makedirs(out, exist_ok=True)
    for i, make in enumerate((pop8, valzer, polka, slowrock), 1):
        st = make()
        path = os.path.join(out, "%02d_%s.mid" % (i, st.name.replace(" ", "_")))
        st.write(path)
        print(path, os.path.getsize(path), "byte")
