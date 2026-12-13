// Esportazione di uno stile in formato Yamaha (.sty).
//
// Struttura (la stessa che StyleReader legge):
//   MThd formato 0, 1920 tick per quarto
//   MTrk: nome, tempo, tempo in chiave, marker "SFF1"/"SFF2", marker "SInt" con GM e XG on e i suoni
//         delle parti (una battuta di preparazione), poi le sezioni, ognuna con il suo marker
//         ("Intro A", "Main A", "Fill In AA", "Fill In BA" per il break, "Ending A"...)
//   CASM > CSEG (uno per gruppo di sezioni con la stessa tabella) > Sdec + Ctab (27 byte) o Ctb2 (47 byte) + Cntt
// Layout dei byte di Ctab, Ctb2 e Cntt: struttura pubblica del CASM, confrontata con la documentazione del
// progetto Yamaha Style Studio (github.com/jozphe/Yamaha-Style-Studio), usata solo come documentazione.
// Il Ctb2 delle parti melodiche è dedotto (non confermato su file Yamaha), per questo il formato
// consigliato è SFF1 con Ctab.

#include "StyleWriter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace bfa
{
namespace
{
constexpr int ppq = 1920;

const char* yamahaSection (int s)
{
    static const char* n[NumSecs] = { "Intro A", "Intro B", "Intro C", "Main A", "Main B", "Main C", "Main D",
                                      "Fill In AA", "Fill In BB", "Fill In CC", "Fill In DD", "Fill In BA",
                                      "Ending A", "Ending B", "Ending C" };
    return s >= 0 && s < NumSecs ? n[s] : "";
}

// ordine delle sezioni nel file, come negli stili Yamaha
const int fileOrder[NumSecs] = { Intro1, Intro2, Intro3, MainA, MainB, MainC, MainD, FillA, FillB, FillC, FillD, Break, Ending1, Ending2, Ending3 };

int destChannel (int part)
{
    static const int ch[NumParts] = { 8, 9, 10, 11, 12, 13, 14, 15 };   // Perc, Drum, Bass, Acc1, Acc2, Pad, Phr1, Phr2
    return part >= 0 && part < NumParts ? ch[part] : 15;
}

const char* yamahaName (int part)
{
    static const char* n[NumParts] = { "Rhythm2 ", "Rhythm1 ", "Bass    ", "Chord1  ", "Chord2  ", "Pad     ", "Phrase1 ", "Phrase2 " };
    return part >= 0 && part < NumParts ? n[part] : "        ";
}

struct Bytes
{
    std::vector<uint8_t> v;
    void u8 (int x) { v.push_back ((uint8_t) x); }
    void u16 (int x) { u8 (x >> 8); u8 (x); }
    void u32 (uint32_t x) { u8 ((int) (x >> 24)); u8 ((int) (x >> 16)); u8 ((int) (x >> 8)); u8 ((int) x); }
    void tag (const char* t) { v.insert (v.end(), t, t + 4); }
    void add (const std::vector<uint8_t>& b) { v.insert (v.end(), b.begin(), b.end()); }
    void vlq (uint32_t x)
    {
        uint8_t buf[5];
        int n = 0;
        buf[n++] = (uint8_t) (x & 0x7f);
        while ((x >>= 7) != 0) buf[n++] = (uint8_t) ((x & 0x7f) | 0x80);
        while (n > 0) u8 (buf[--n]);
    }
    void chunk (const char* t, const std::vector<uint8_t>& body) { tag (t); u32 ((uint32_t) body.size()); add (body); }
};

struct Ev { uint32_t tick; int order; std::vector<uint8_t> bytes; };   // order: a parità di tick prima i meta, poi i note off

int sourceChannel (const Source& s) { return s.channel >= 0 ? s.channel & 15 : destChannel (s.part); }

int nttSff1 (Ntt t) { return std::min ((int) t, 5); }   // 0 bypass, 1 melody, 2 chord, 3 bass, 4-5 minori

int nttSff2 (const PartRule& r)
{
    if (r.ntr == Ntr::Guitar) return 0;   // con NTR Guitar l'NTT è il modo chitarra: 0 = tutti gli usi
    switch (r.ntt)
    {
        case Ntt::Bypass: return 0;
        case Ntt::Melody: return 1;
        case Ntt::Chord: return 2;
        case Ntt::Bass: return 0x81;
        case Ntt::MelodicMinor: return 3;
        case Ntt::HarmonicMinor: return 5;
        case Ntt::NaturalMinor: return 7;
    }
    return 1;
}

uint64_t chordBits (const Source& s)
{
    // 35 bit: codici 0-33 più il 34 ("nessun accordo"), che suonano solo batteria e percussioni
    uint64_t m = s.chordMask & ((1ull << 35) - 1);
    if (s.chordMask == ~0ull) m = s.isDrum() ? ((1ull << 35) - 1) : ((1ull << 34) - 1);
    return m;
}

std::vector<uint8_t> table (const Source& s, bool sff2)
{
    std::vector<uint8_t> b ((size_t) (sff2 ? 47 : 27), 0);
    b[0] = (uint8_t) sourceChannel (s);
    std::memcpy (&b[1], yamahaName (s.part), 8);
    b[9] = (uint8_t) destChannel (s.part);
    b[10] = 1;                                         // modificabile
    b[11] = (uint8_t) ((s.rootMask >> 8) & 0x0f);      // note mute: 1 = la fondamentale suona
    b[12] = (uint8_t) (s.rootMask & 0xff);
    const uint64_t cm = chordBits (s);
    for (int k = 0; k < 5; ++k) b[(size_t) (13 + k)] = (uint8_t) (cm >> (8 * (4 - k)));
    const PartRule& mid = s.zone[1];
    b[18] = (uint8_t) (mid.srcRoot % 12);
    b[19] = (uint8_t) mid.srcType;
    auto group = [&] (size_t at, const PartRule& r, bool two)
    {
        b[at + 0] = (uint8_t) r.ntr;
        b[at + 1] = (uint8_t) (two ? nttSff2 (r) : nttSff1 (r.ntt));
        b[at + 2] = (uint8_t) (r.highKey % 12);
        b[at + 3] = (uint8_t) (r.lo & 127);
        b[at + 4] = (uint8_t) (r.hi & 127);
        b[at + 5] = (uint8_t) r.rtr;
    };
    if (! sff2) group (20, mid, false);
    else
    {
        b[20] = (uint8_t) (s.lowT & 127);
        b[21] = (uint8_t) (s.highT & 127);
        for (int z = 0; z < 3; ++z) group ((size_t) (22 + 6 * z), s.zone[z], true);
    }
    return b;
}

std::vector<uint8_t> cntt (const Source& s)
{
    const PartRule& r = s.zone[1];
    return { (uint8_t) destChannel (s.part), (uint8_t) ((nttSff1 (r.ntt) & 0x7f) | (r.ntt == Ntt::Bass ? 0x80 : 0)) };
}
}

bool writeStyle (const Style& st, StyleFormat fmt, std::vector<uint8_t>& out, std::string& error)
{
    out.clear();
    const bool sff2 = fmt == StyleFormat::Sff2;
    const double bpb = st.beatsPerBar();
    std::vector<Ev> ev;
    auto meta = [&] (uint32_t t, int type, const std::string& text)
    {
        Ev e { t, 0, { 0xff, (uint8_t) type } };
        Bytes b;
        b.vlq ((uint32_t) text.size());
        e.bytes.insert (e.bytes.end(), b.v.begin(), b.v.end());
        e.bytes.insert (e.bytes.end(), text.begin(), text.end());
        ev.push_back (std::move (e));
    };
    auto toTick = [] (double beat) { return (uint32_t) std::max (0.0, std::round (beat * ppq)); };

    // battuta di preparazione: nome, tempo, chiave, marker, reset GM/XG e suoni delle parti
    meta (0, 0x03, st.name);
    {
        const uint32_t us = (uint32_t) std::round (60000000.0 / std::max (20.0, st.tempo));
        ev.push_back ({ 0, 0, { 0xff, 0x51, 0x03, (uint8_t) (us >> 16), (uint8_t) (us >> 8), (uint8_t) us } });
        int dd = 0;
        for (int d = st.sigDen; d > 1; d >>= 1) ++dd;
        ev.push_back ({ 0, 0, { 0xff, 0x58, 0x04, (uint8_t) st.sigNum, (uint8_t) dd, 0x18, 0x08 } });
    }
    meta (0, 0x06, sff2 ? "SFF2" : "SFF1");
    meta (0, 0x06, "SInt");
    ev.push_back ({ 1, 1, { 0xf0, 0x05, 0x7e, 0x7f, 0x09, 0x01, 0xf7 } });                    // GM on
    ev.push_back ({ 2, 1, { 0xf0, 0x08, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7 } });  // XG on
    // il canale di ogni parte è quello della sua prima sorgente
    int partCh[NumParts];
    for (int p = 0; p < NumParts; ++p) partCh[p] = destChannel (p);
    for (int s : fileOrder)
        for (auto& so : st.secs[(size_t) s].sources)
            if (st.secs[(size_t) s].present && partCh[so.part] == destChannel (so.part)) partCh[so.part] = sourceChannel (so);
    for (int p = 0; p < NumParts; ++p)
    {
        uint32_t t = (uint32_t) (ppq / 2 + p * 24);
        for (auto& c : st.setup[(size_t) p])
        {
            const uint8_t s = (uint8_t) ((c.status & 0xf0) | partCh[p]);
            if ((c.status & 0xf0) == 0xc0 || (c.status & 0xf0) == 0xd0) ev.push_back ({ t, 3, { s, c.d1 } });
            else ev.push_back ({ t, 3, { s, c.d1, c.d2 } });
            t += 4;
        }
    }

    // sezioni una dopo l'altra, dopo la battuta di preparazione
    double at = bpb;
    struct Group { std::vector<std::vector<uint8_t>> tables, cntts; std::vector<int> secs; };
    std::vector<Group> groups;
    int written = 0;
    for (int s : fileOrder)
    {
        const auto& sec = st.secs[(size_t) s];
        if (! sec.present) continue;
        const double len = sec.length > 0 ? sec.length : bpb;
        meta (toTick (at), 0x06, yamahaSection (s));
        // due sorgenti sullo stesso canale nella stessa sezione: la seconda passa su un canale libero
        bool used[16] = {};
        std::vector<int> chOf;
        for (auto& so : sec.sources)
        {
            int ch = sourceChannel (so);
            if (used[ch]) for (int c = 15; c >= 0; --c) if (! used[c]) { ch = c; break; }
            used[ch] = true;
            chOf.push_back (ch);
        }
        Group g;
        g.secs.push_back (s);
        for (size_t i = 0; i < sec.sources.size(); ++i)
        {
            auto so = sec.sources[i];
            so.channel = chOf[i];
            const int ch = chOf[i];
            for (auto& c : so.track.ctrls)
            {
                const uint8_t st0 = (uint8_t) ((c.status & 0xf0) | ch);
                const uint32_t t = toTick (at + c.beat);
                if ((c.status & 0xf0) == 0xc0 || (c.status & 0xf0) == 0xd0) ev.push_back ({ t, 3, { st0, c.d1 } });
                else ev.push_back ({ t, 3, { st0, c.d1, c.d2 } });
            }
            for (auto& n : so.track.notes)
            {
                const double b = std::min (n.beat, len - 1.0 / ppq);
                const double e = std::min (n.beat + std::max (n.len, 1.0 / ppq), len);
                ev.push_back ({ toTick (at + b), 4, { (uint8_t) (0x90 | ch), n.pitch, (uint8_t) std::max<int> (1, n.vel) } });
                ev.push_back ({ std::max (toTick (at + e), toTick (at + b) + 1), 2, { (uint8_t) (0x80 | ch), n.pitch, 0 } });
            }
            g.tables.push_back (table (so, sff2));
            g.cntts.push_back (cntt (so));
            ++written;
        }
        // stessa tabella di una sezione già vista: un solo CSEG per tutte
        bool merged = false;
        for (auto& o : groups)
            if (o.tables == g.tables) { o.secs.push_back (s); merged = true; break; }
        if (! merged) groups.push_back (std::move (g));
        at += len;
    }
    if (written == 0) { error = "lo stile non ha sezioni con note"; return false; }
    const uint32_t endTick = toTick (at);

    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
    Bytes trk;
    uint32_t last = 0;
    for (auto& e : ev)
    {
        trk.vlq (e.tick - last);
        last = e.tick;
        trk.add (e.bytes);
    }
    trk.vlq (endTick > last ? endTick - last : 0);
    trk.add ({ 0xff, 0x2f, 0x00 });

    Bytes f;
    f.tag ("MThd"); f.u32 (6); f.u16 (0); f.u16 (1); f.u16 (ppq);
    f.chunk ("MTrk", trk.v);

    Bytes casm;
    for (auto& g : groups)
    {
        Bytes seg;
        std::string list;
        for (size_t i = 0; i < g.secs.size(); ++i) list += (i ? "," : "") + std::string (yamahaSection (g.secs[i]));
        seg.chunk ("Sdec", std::vector<uint8_t> (list.begin(), list.end()));
        for (auto& t : g.tables) seg.chunk (sff2 ? "Ctb2" : "Ctab", t);
        if (! sff2) for (auto& c : g.cntts) seg.chunk ("Cntt", c);
        casm.chunk ("CSEG", seg.v);
    }
    f.chunk ("CASM", casm.v);
    out = std::move (f.v);
    return true;
}

}
