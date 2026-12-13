#include "Arranger.h"
#include <algorithm>
#include <cmath>

namespace bfa
{
namespace
{
constexpr double eps = 1e-7;
PartRule fallbackRule;
}

Arranger::Arranger()
{
    rhOut.fill (-1);
    rhPart.fill (-1);
}

void Arranger::setStyle (const Style* s)
{
    if (s == st) return;
    st = s;
    if (st == nullptr) { playing = false; cur = NoSec; return; }
    if (playing)
    {
        // cambio di stile al volo: stessa sezione se c'è, stessa posizione nella battuta
        int sec = cur;
        if (! st->has (sec)) sec = isMain (cur) ? fallbackMain (cur) : fallbackMain (mainVar);
        cur = sec;
        const double len = st->secs[(size_t) cur].length;
        secPos = std::fmod (secPos, len);
        pending = NoSec; pendingAtBar = false;
    }
}

bool Arranger::sourcePlays (const Source& src) const noexcept
{
    if (set.mute[(size_t) src.part]) return false;
    if (! src.isDrum() && ! chord.valid) return false;
    if (! ((src.chordMask >> yamahaCode (chord)) & 1)) return false;           // chord mute
    if (chord.valid && ! ((src.rootMask >> chord.root) & 1)) return false;    // note mute
    return true;
}

int Arranger::fallbackMain (int var) const noexcept
{
    if (st == nullptr) return NoSec;
    if (st->has (var)) return var;
    for (int dist = 1; dist < 4; ++dist)
    {
        if (st->has (var - dist) && isMain (var - dist)) return var - dist;
        if (st->has (var + dist) && isMain (var + dist)) return var + dist;
    }
    return st->firstMain();
}

int Arranger::sampleAt (double beat) const noexcept
{
    if (bps <= 0) return curSample;
    const double s = blockFrom + (beat - blockBeat) / bps;
    return std::clamp ((int) std::floor (s + 1e-6), blockFrom, std::max (blockFrom, blockTo - 1));
}

void Arranger::noteOn (int part, int out, int src, uint8_t vel, double offAt, const Source* from, int sample, EventSink& sink) noexcept
{
    if (out < 0 || out > 127) return;
    for (int i = nAct - 1; i >= 0; --i)
        if (act[(size_t) i].part == part && act[(size_t) i].out == out) noteOff (i, sample, sink);
    if (nAct >= maxActive) return;
    act[(size_t) nAct++] = { part, out, src, vel, offAt, from };
    sink.add ({ sample, part, { 0x90, (uint8_t) out, std::max<uint8_t> (1, vel) }, 3 });
}

void Arranger::noteOff (int idx, int sample, EventSink& sink) noexcept
{
    const auto a = act[(size_t) idx];
    sink.add ({ sample, a.part, { 0x80, (uint8_t) a.out, 0 }, 3 });
    act[(size_t) idx] = act[(size_t) (nAct - 1)];
    --nAct;
}

void Arranger::allOff (int sample, EventSink& sink, bool drumsToo) noexcept
{
    for (int i = nAct - 1; i >= 0; --i)
        if (drumsToo || ! (act[(size_t) i].part == Drum || act[(size_t) i].part == Perc)) noteOff (i, sample, sink);
}

void Arranger::sendSetup (int sample, EventSink& sink) noexcept
{
    if (st == nullptr) return;
    for (int p = 0; p < NumParts; ++p)
        for (auto& c : st->setup[(size_t) p])
            sink.add ({ sample, p, { c.status, c.d1, c.d2 }, (uint8_t) (c.status == 0xc0 ? 2 : 3) });
}

void Arranger::startSection (int sec, double pos, int, EventSink&) noexcept
{
    cur = sec;
    secPos = pos;
}

void Arranger::startPlaying (int sample, EventSink& sink) noexcept
{
    if (st == nullptr) return;
    sendSetup (sample, sink);
    playing = true;
    syncArmed = false;
    pending = NoSec; pendingAtBar = false; stopAtBar = false;
    const int first = (introArmed != NoSec && st->has (introArmed)) ? introArmed : fallbackMain (mainVar);
    introArmed = NoSec;
    startSection (first, 0, sample, sink);
}

void Arranger::stopPlaying (int sample, EventSink& sink) noexcept
{
    allOff (sample, sink, true);
    playing = false;
    cur = NoSec;
    pending = NoSec; pendingAtBar = false; stopAtBar = false;
}

void Arranger::startFill (int sec, int returnVar, int sample, EventSink& sink) noexcept
{
    if (! st->has (sec)) return;
    const double bpb = st->beatsPerBar();
    const double inBar = std::fmod (secPos, bpb);
    const double remaining = bpb - inBar;
    mainVar = returnVar;
    if (isMain (cur) && remaining < std::min (1.0, bpb * 0.25) + eps)
    {
        // troppo tardi in questa battuta: il fill parte alla prossima
        pending = sec; pendingAtBar = true;
        return;
    }
    const double len = st->secs[(size_t) sec].length;
    startSection (sec, std::max (0.0, len - remaining), sample, sink);   // il fill finisce con la battuta
    pending = NoSec; pendingAtBar = false;
}

void Arranger::requestMain (int var, int sample, EventSink& sink) noexcept
{
    if (st == nullptr) return;
    if (! playing || ! isMain (cur)) { mainVar = var; return; }
    if (set.autoFill)
    {
        const int fill = FillA + (var - MainA);
        if (st->has (fill)) { startFill (fill, var, sample, sink); return; }
    }
    if (var == mainVar && cur == fallbackMain (var)) return;
    mainVar = var;
    pending = fallbackMain (var);
    pendingAtBar = true;
}

void Arranger::command (Cmd c, int sample, EventSink& sink) noexcept
{
    curSample = sample;
    if (st == nullptr) return;
    switch (c)
    {
        case Cmd::StartStop: if (playing) stopPlaying (sample, sink); else startPlaying (sample, sink); break;
        case Cmd::Start:     if (! playing) startPlaying (sample, sink); break;
        case Cmd::Stop:      if (playing) stopPlaying (sample, sink); break;
        case Cmd::SyncStart: if (! playing) syncArmed = ! syncArmed; break;
        case Cmd::Intro1: case Cmd::Intro2: case Cmd::Intro3:
        {
            const int sec = Intro1 + ((int) c - (int) Cmd::Intro1);
            if (! st->has (sec)) break;
            if (! playing) introArmed = introArmed == sec ? NoSec : sec;
            else { pending = sec; pendingAtBar = true; stopAtBar = false; }
            break;
        }
        case Cmd::VarA: case Cmd::VarB: case Cmd::VarC: case Cmd::VarD:
            requestMain (MainA + ((int) c - (int) Cmd::VarA), sample, sink);
            break;
        case Cmd::Fill:
            if (playing && isMain (cur)) startFill (FillA + (mainVar - MainA), mainVar, sample, sink);
            break;
        case Cmd::Break:
            if (playing && isMain (cur)) startFill (Break, mainVar, sample, sink);
            break;
        case Cmd::Ending1: case Cmd::Ending2: case Cmd::Ending3:
        {
            if (! playing || isEnding (cur)) break;
            int sec = Ending1 + ((int) c - (int) Cmd::Ending1);
            if (! st->has (sec)) sec = st->has (Ending1) ? Ending1 : st->has (Ending2) ? Ending2 : st->has (Ending3) ? Ending3 : NoSec;
            if (sec == NoSec) stopAtBar = true;
            else pending = sec;
            pendingAtBar = true;
            break;
        }
        case Cmd::TempoTap:
        {
            if (lastTapMs >= 0)
            {
                const double dt = msClock - lastTapMs;
                if (dt > 240 && dt < 2000) tapBpm = 60000.0 / dt;
            }
            lastTapMs = msClock;
            break;
        }
    }
}

void Arranger::chordChanged (int sample, EventSink& sink) noexcept
{
    struct Re { int part, out, src; uint8_t vel; double offAt; const Source* from; };
    Re re[maxActive];
    int nRe = 0;
    for (int i = nAct - 1; i >= 0; --i)
    {
        const auto a = act[(size_t) i];
        if (a.from == nullptr || a.from->isDrum()) continue;
        const auto& r = a.from->ruleFor (a.src);
        // il canale non suona con il nuovo accordo, o la regola dice di fermare la nota
        if (! sourcePlays (*a.from) || r.rtr == Rtr::Stop) { noteOff (i, sample, sink); continue; }
        if (a.offAt - absBeat < 0.05) continue;
        const bool toRoot = r.rtr == Rtr::PitchShiftRoot || r.rtr == Rtr::RetriggerRoot;
        const int np = toRoot ? rootNear (a.src, r, chord) : transformNote (a.src, r, chord, set.bassInversion);
        if (np == a.out) continue;
        noteOff (i, sample, sink);
        re[nRe++] = { a.part, np, a.src, a.vel, a.offAt, a.from };
    }
    for (int k = 0; k < nRe; ++k)
        noteOn (re[k].part, re[k].out, re[k].src, re[k].vel, re[k].offAt, re[k].from, sample, sink);
}

void Arranger::midiIn (const uint8_t* b, int size, int sample, EventSink& sink) noexcept
{
    curSample = sample;
    if (size < 1) return;
    const int hi = b[0] & 0xf0, ch = b[0] & 15;
    const bool isOn = hi == 0x90 && size >= 3 && b[2] > 0;
    const bool isOff = (hi == 0x80 || (hi == 0x90 && size >= 3 && b[2] == 0)) && size >= 3;

    if (isOn)
    {
        const int n = b[1];
        const int played = std::clamp (n + set.transpose, 0, 127);
        const bool chordZone = set.chordChannel > 0 ? ch == set.chordChannel - 1 : n < set.split;
        if (rhOut[(size_t) n] >= 0)   // ribattuta senza note-off: chiude la precedente
        {
            const uint8_t off[3] = { (uint8_t) (0x80 | ch), (uint8_t) n, 0 };
            midiIn (off, 3, sample, sink);
        }
        rhOut[(size_t) n] = played;
        rhPart[(size_t) n] = chordZone ? (set.lowerOn ? Lower : -2) : Right;
        if (chordZone)
        {
            held[(size_t) played] = true;
            const Chord c = recognise (held.data(), set.chordMode);
            if (c.valid && c != chord) { chord = c; chordChanged (sample, sink); }
            if (syncArmed && ! playing && chord.valid) startPlaying (sample, sink);
        }
        if (rhPart[(size_t) n] >= 0)
            sink.add ({ sample, rhPart[(size_t) n], { 0x90, (uint8_t) played, b[2] }, 3 });
        return;
    }
    if (isOff)
    {
        const int n = b[1];
        const int played = rhOut[(size_t) n];
        const int part = rhPart[(size_t) n];
        if (played < 0) return;
        rhOut[(size_t) n] = -1;
        rhPart[(size_t) n] = -1;
        if (part >= 0) sink.add ({ sample, part, { 0x80, (uint8_t) played, 0 }, 3 });
        if (part == Lower || part == -2)
        {
            held[(size_t) played] = false;
            if (! set.memory)
            {
                bool any = false;
                for (bool h : held) any = any || h;
                if (! any) { chord.valid = false; chordChanged (sample, sink); }
                else
                {
                    const Chord c = recognise (held.data(), set.chordMode);
                    if (c.valid && c != chord) { chord = c; chordChanged (sample, sink); }
                }
            }
        }
        return;
    }
    // pedale, pitch bend, modulazione: alla mano destra (e alla sinistra se suona)
    if (hi == 0xb0 || hi == 0xe0 || hi == 0xd0)
    {
        OutEvent e { sample, Right, { (uint8_t) hi, size > 1 ? b[1] : (uint8_t) 0, size > 2 ? b[2] : (uint8_t) 0 }, (uint8_t) (hi == 0xd0 ? 2 : 3) };
        sink.add (e);
        if (set.lowerOn) { e.part = Lower; sink.add (e); }
    }
}

void Arranger::panic (int sample, EventSink& sink) noexcept
{
    stopPlaying (sample, sink);
    for (int n = 0; n < 128; ++n)
        if (rhOut[(size_t) n] >= 0)
        {
            if (rhPart[(size_t) n] >= 0) sink.add ({ sample, rhPart[(size_t) n], { 0x80, (uint8_t) rhOut[(size_t) n], 0 }, 3 });
            rhOut[(size_t) n] = -1; rhPart[(size_t) n] = -1;
        }
    held.fill (false);
    syncArmed = false;
    introArmed = NoSec;
}

void Arranger::emitWindow (double a, double b, EventSink& sink) noexcept
{
    const double absEnd = absBeat + (b - a);
    for (int i = nAct - 1; i >= 0; --i)
        if (act[(size_t) i].offAt < absEnd - eps) noteOff (i, sampleAt (act[(size_t) i].offAt), sink);

    const auto& sec = st->secs[(size_t) cur];
    for (const auto& src : sec.sources)
    {
        const auto& tr = src.track;
        for (auto& c : tr.ctrls)
            if (c.beat >= a - eps && c.beat < b - eps)
                sink.add ({ sampleAt (absBeat + c.beat - a), src.part, { c.status, c.d1, c.d2 }, (uint8_t) (c.status == 0xc0 ? 2 : 3) });
        if (! sourcePlays (src)) continue;
        auto it = std::lower_bound (tr.notes.begin(), tr.notes.end(), a - eps, [] (const Note& n, double v) { return n.beat < v; });
        for (; it != tr.notes.end() && it->beat < b - eps; ++it)
        {
            const int out = transformNote (it->pitch, src.ruleFor (it->pitch), chord, set.bassInversion);
            const double at = absBeat + (it->beat - a);
            noteOn (src.part, out, it->pitch, it->vel, at + it->len, &src, sampleAt (at), sink);
        }
    }
}

void Arranger::applyPending (EventSink& sink) noexcept
{
    const int s = sampleAt (absBeat);
    if (stopAtBar) { stopPlaying (s, sink); return; }
    const int next = pending;
    pending = NoSec; pendingAtBar = false;
    if (next == NoSec || ! st->has (next)) return;
    double pos = 0;
    if (isMain (next) && isMain (cur))
    {
        // stessa battuta nel giro della nuova variazione
        const double bpb = st->beatsPerBar();
        const int bar = (int) std::floor (secPos / bpb + 0.5);
        const int bars = std::max (1, (int) std::round (st->secs[(size_t) next].length / bpb));
        pos = (bar % bars) * bpb;
    }
    startSection (next, pos, s, sink);
}

void Arranger::sectionEnded (EventSink& sink) noexcept
{
    const double over = secPos - st->secs[(size_t) cur].length;
    if (isMain (cur)) { secPos = std::max (0.0, over); return; }
    if (isEnding (cur)) { stopPlaying (sampleAt (absBeat), sink); return; }
    startSection (fallbackMain (mainVar), std::max (0.0, over), sampleAt (absBeat), sink);
}

void Arranger::run (int from, int to, double sr, double bpm, EventSink& sink) noexcept
{
    if (to <= from || sr <= 0) return;
    msClock += (to - from) * 1000.0 / sr;
    bps = std::max (1.0, bpm) / 60.0 / sr;
    blockFrom = from; blockTo = to; blockBeat = absBeat; curSample = from;
    const double endBeat = absBeat + (to - from) * bps;

    int guard = 0;
    while (absBeat < endBeat - eps && ++guard < 10000)
    {
        if (! playing || st == nullptr || cur < 0)
        {
            // fermo: spegne solo le note che finiscono (coda dell'ending)
            for (int i = nAct - 1; i >= 0; --i)
                if (act[(size_t) i].offAt < endBeat) noteOff (i, sampleAt (std::max (absBeat, act[(size_t) i].offAt)), sink);
            absBeat = endBeat;
            break;
        }
        const auto& sec = st->secs[(size_t) cur];
        const double bpb = st->beatsPerBar();
        if (pendingAtBar)
        {
            const double inBar = std::fmod (secPos, bpb);
            if (inBar < eps || bpb - inBar < eps) { applyPending (sink); continue; }
        }
        double step = std::min (endBeat - absBeat, sec.length - secPos);
        if (pendingAtBar) step = std::min (step, bpb - std::fmod (secPos, bpb));
        step = std::max (step, 0.0);
        emitWindow (secPos, secPos + step, sink);
        secPos += step;
        absBeat += step;
        if (pendingAtBar && std::fmod (secPos, bpb) < eps) { applyPending (sink); continue; }
        if (secPos >= sec.length - eps) sectionEnded (sink);
    }
    absBeat = std::max (absBeat, endBeat);
}

Status Arranger::status() const noexcept
{
    Status s;
    s.playing = playing; s.syncArmed = syncArmed;
    s.section = cur; s.pending = stopAtBar ? NoSec : pending; s.mainVar = mainVar; s.introArmed = introArmed;
    s.chord = chord;
    if (playing && st != nullptr)
    {
        const double bpb = st->beatsPerBar();
        s.bar = (int) std::floor (secPos / bpb + eps) + 1;
        s.beat = (int) std::floor (std::fmod (secPos + eps, bpb)) + 1;
    }
    return s;
}
}
