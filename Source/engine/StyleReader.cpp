// Lettura degli stili: file MIDI nel formato MBStudio91 e stili Yamaha SFF1/SFF2 (.sty, .prs, .sst, .bcs).
// Il CASM Yamaha è letto secondo la struttura documentata pubblicamente (CSEG > Sdec + Ctab/Ctb2):
// vedi docs/FORMATO-STILI.md per le fonti e per i campi ancora da verificare.
#include "Style.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>

namespace bfa
{
const char* partName (int p)
{
    static const char* n[NumOutParts] = { "PERCUSSIONI", "BATTERIA", "BASSO", "ACCORDI 1", "ACCORDI 2", "PAD", "FRASE 1", "FRASE 2", "DESTRA", "SINISTRA" };
    return p >= 0 && p < NumOutParts ? n[p] : "";
}

const char* secName (int s)
{
    static const char* n[NumSecs] = { "INTRO 1", "INTRO 2", "INTRO 3", "ARRANGER A", "ARRANGER B", "ARRANGER C", "ARRANGER D",
                                      "FILL A", "FILL B", "FILL C", "FILL D", "BREAK", "ENDING 1", "ENDING 2", "ENDING 3" };
    return s >= 0 && s < NumSecs ? n[s] : "";
}

int Style::firstMain() const
{
    for (int s = MainA; s <= MainD; ++s) if (has (s)) return s;
    return NoSec;
}

namespace
{
std::string upperTrim (std::string s)
{
    for (auto& ch : s) ch = (char) std::toupper ((unsigned char) ch);
    while (! s.empty() && (s.back() == ' ' || s.back() == 0 || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return s.substr (i);
}

std::string squash (const std::string& s)       // "Fill In AA" -> "FILLINAA"
{
    std::string o;
    for (char ch : upperTrim (s)) if (ch != ' ' && ch != '_' && ch != '-') o += ch;
    return o;
}

int sectionFromMarker (const std::string& raw)
{
    const auto s = squash (raw);
    static const std::map<std::string, int> m = {
        { "INTROA", Intro1 }, { "INTROB", Intro2 }, { "INTROC", Intro3 }, { "INTROD", Intro3 },
        { "INTRO1", Intro1 }, { "INTRO2", Intro2 }, { "INTRO3", Intro3 },
        { "MAINA", MainA }, { "MAINB", MainB }, { "MAINC", MainC }, { "MAIND", MainD },
        { "ARRANGERA", MainA }, { "ARRANGERB", MainB }, { "ARRANGERC", MainC }, { "ARRANGERD", MainD },
        { "VARA", MainA }, { "VARB", MainB }, { "VARC", MainC }, { "VARD", MainD },
        { "FILLINAA", FillA }, { "FILLINBB", FillB }, { "FILLINCC", FillC }, { "FILLINDD", FillD },
        { "FILLA", FillA }, { "FILLB", FillB }, { "FILLC", FillC }, { "FILLD", FillD },
        { "FILLINBA", Break }, { "BREAK", Break },
        { "ENDINGA", Ending1 }, { "ENDINGB", Ending2 }, { "ENDINGC", Ending3 }, { "ENDINGD", Ending3 },
        { "ENDING1", Ending1 }, { "ENDING2", Ending2 }, { "ENDING3", Ending3 },
    };
    auto it = m.find (s);
    return it == m.end() ? NoSec : it->second;
}

int partFromTrackName (const std::string& raw)
{
    const auto s = squash (raw);
    if (s == "DRUM" || s == "DRUMS" || s == "BATTERIA" || s == "RHYTHM1" || s == "RHYTHMMAIN") return Drum;
    if (s == "PERC" || s == "PERCUSSIONI" || s == "RHYTHM2" || s == "RHYTHMSUB") return Perc;
    if (s == "BASS" || s == "BASSO") return Bass;
    if (s == "ACC1" || s == "ACCORDI1" || s == "CHORD1") return Acc1;
    if (s == "ACC2" || s == "ACCORDI2" || s == "CHORD2") return Acc2;
    if (s == "PAD") return Pad;
    if (s == "PHRASE1" || s == "FRASE1" || s == "PHR1") return Phr1;
    if (s == "PHRASE2" || s == "FRASE2" || s == "PHR2") return Phr2;
    return -1;
}

// canale MIDI (0-15) -> parte: canali 9-16 come negli stili Yamaha, canali 2-7 nel formato MBStudio91
int partFromChannel (int ch)
{
    switch (ch)
    {
        case 8: return Perc;   case 9: return Drum;
        case 10: case 1: return Bass;
        case 11: case 2: return Acc1;
        case 12: case 3: return Acc2;
        case 13: case 4: return Pad;
        case 14: case 5: return Phr1;
        case 15: case 6: return Phr2;
        default: return -1;
    }
}

struct Reader
{
    const uint8_t* d; size_t n; size_t p = 0;
    bool ok (size_t k) const { return p + k <= n; }
    uint32_t u32() { uint32_t v = (uint32_t) d[p] << 24 | (uint32_t) d[p + 1] << 16 | (uint32_t) d[p + 2] << 8 | d[p + 3]; p += 4; return v; }
    uint16_t u16() { uint16_t v = (uint16_t) (d[p] << 8 | d[p + 1]); p += 2; return v; }
};

struct RawEv { uint32_t tick; int track; uint8_t status, d1, d2; };
struct Marker { uint32_t tick; std::string text; };

size_t findTag (const uint8_t* d, size_t n, const char* tag, size_t from)
{
    for (size_t i = from; i + 4 <= n; ++i)
        if (std::memcmp (d + i, tag, 4) == 0) return i;
    return std::string::npos;
}

PartRule defaultRule (int part, int sec)
{
    PartRule r;
    const bool introEnd = isIntro (sec) || isEnding (sec);
    switch (part)
    {
        case Perc: case Drum: r.drum = true; r.ntt = Ntt::Bypass; r.ntr = Ntr::RootFixed; break;
        case Bass: r.ntt = Ntt::Bass; r.lo = 24; r.hi = 67; r.rtr = Rtr::Retrigger; break;
        case Acc1: case Acc2: r.ntt = introEnd ? Ntt::Melody : Ntt::Chord; r.lo = 48; r.hi = 88; r.rtr = Rtr::PitchShift; break;
        case Pad: r.ntt = introEnd ? Ntt::Melody : Ntt::Chord; r.lo = 40; r.hi = 96; r.rtr = Rtr::PitchShift; break;
        default: r.ntt = Ntt::Melody; r.lo = 48; r.hi = 100; r.rtr = Rtr::Retrigger; break;
    }
    return r;
}

// Tabelle dei canali del CASM: per ogni gruppo di sezioni (CSEG) quale parte suona ogni canale sorgente
// e con quali regole. La parte viene dal canale di destinazione (byte 9): uno stile può scrivere
// il basso sul canale 5 e dichiararlo come canale 11, come fa One Man Band.
struct CasmEntry { int src; int part; Source source; };
struct CasmSeg { std::vector<int> secs; std::vector<CasmEntry> entries; };

std::vector<CasmSeg> parseCasm (const uint8_t* d, size_t n, size_t at)
{
    std::vector<CasmSeg> segs;
    Reader r { d, n, at };
    if (! r.ok (8)) return segs;
    r.p += 4;
    const size_t casmEnd = std::min (n, (size_t) r.u32() + r.p);
    while (r.p + 8 <= casmEnd)
    {
        if (std::memcmp (d + r.p, "CSEG", 4) != 0) { ++r.p; continue; }
        r.p += 4;
        const size_t segEnd = std::min (casmEnd, (size_t) r.u32() + r.p);
        CasmSeg seg;
        while (r.p + 8 <= segEnd)
        {
            char tag[5] = { 0 };
            std::memcpy (tag, d + r.p, 4);
            r.p += 4;
            const size_t len = r.u32();
            const size_t body = r.p;
            if (body + len > segEnd) break;
            const uint8_t* b = d + body;
            if (std::strcmp (tag, "Sdec") == 0)
            {
                std::string list ((const char*) b, len), item;
                for (char ch : list + ",")
                {
                    if (ch == ',') { const int sc = sectionFromMarker (item); if (sc != NoSec) seg.secs.push_back (sc); item.clear(); }
                    else item += ch;
                }
            }
            else if ((std::strcmp (tag, "Ctab") == 0 && len >= 26) || (std::strcmp (tag, "Ctb2") == 0 && len >= 40))
            {
                const bool sff2 = tag[2] == 'b';
                const int src = b[0] & 15;
                const int dest = b[9] & 15;
                int part = dest >= 8 ? partFromChannel (dest) : -1;
                if (part < 0) part = partFromChannel (src);
                if (part >= 0)
                {
                    Source so;
                    so.part = part;
                    so.channel = src;
                    so.rootMask = (uint16_t) ((b[11] << 8 | b[12]) & 0xfff);
                    so.chordMask = 0;
                    for (int k = 0; k < 5; ++k) so.chordMask = so.chordMask << 8 | b[13 + k];
                    // Ctab (SFF1): una fascia sola ai byte 20-25. Ctb2 (SFF2): soglie ai byte 20-21, poi tre fasce di 6 byte
                    const int zones = sff2 ? 3 : 1;
                    if (sff2) { so.lowT = b[20] & 127; so.highT = b[21] & 127; }
                    for (int z = 0; z < 3; ++z)
                    {
                        const uint8_t* g = sff2 ? b + 22 + 6 * std::min (z, zones - 1) : b + 20;
                        PartRule rule;
                        rule.srcRoot = b[18] % 12;
                        rule.srcType = b[19];
                        rule.ntr = (Ntr) std::min<int> (g[0], 3);
                        const int ntt = g[1];
                        if (sff2)
                        {
                            const bool bass = (ntt & 0x80) != 0;
                            const int t = ntt & 0x7f;
                            if (rule.ntr == Ntr::Guitar) rule.ntt = Ntt::Chord;     // con NTR Guitar l'NTT è il modo chitarra
                            else if (t == 0) rule.ntt = Ntt::Bypass;
                            else if (bass) rule.ntt = Ntt::Bass;
                            else if (t == 2) rule.ntt = Ntt::Chord;
                            else if (t == 3 || t == 4) rule.ntt = Ntt::MelodicMinor;
                            else if (t == 5 || t == 6) rule.ntt = Ntt::HarmonicMinor;
                            else if (t == 7 || t == 8) rule.ntt = Ntt::NaturalMinor;
                            else rule.ntt = Ntt::Melody;                             // melody, dorian
                        }
                        else rule.ntt = (Ntt) std::min (ntt, 5);
                        rule.highKey = g[2] % 12;
                        rule.lo = g[3] & 127;
                        rule.hi = g[4] & 127;
                        rule.rtr = (Rtr) std::min<int> (g[5], 5);
                        // la batteria principale non si traspone mai; le altre parti solo se la tabella lo chiede
                        rule.drum = part == Drum || (rule.ntt == Ntt::Bypass && rule.ntr == Ntr::RootFixed);
                        so.zone[z] = rule;
                    }
                    seg.entries.push_back ({ src, part, so });
                }
            }
            r.p = body + len;
        }
        r.p = segEnd;
        segs.push_back (std::move (seg));
    }
    return segs;
}
}

bool loadStyle (const uint8_t* d, size_t n, const std::string& name, Style& st, std::string& error)
{
    st = Style();
    st.name = name;
    st.format = "MBSTUDIO91";
    Reader r { d, n };
    if (n < 14 || std::memcmp (d, "MThd", 4) != 0) { error = "non è un file MIDI né uno stile Yamaha"; return false; }
    r.p = 4;
    const uint32_t hlen = r.u32();
    if (hlen < 6 || ! r.ok (6)) { error = "intestazione MIDI rovinata"; return false; }
    r.u16();
    const int ntrk = r.u16();
    const int division = r.u16();
    if (division & 0x8000 || division == 0) { error = "il file usa il tempo SMPTE: non è uno stile"; return false; }
    r.p = 8 + hlen;
    const double ppq = division;

    // negli stili Yamaha la lunghezza dichiarata della traccia può sforare dentro il CASM: ci si ferma lì
    const size_t casm = findTag (d, n, "CASM", r.p);

    std::vector<RawEv> evs;
    std::vector<Marker> markers;
    std::map<int, std::string> trackNames;
    uint32_t endTick = 0;
    bool haveTempo = false, haveSig = false;

    for (int t = 0; t < ntrk && r.ok (8); ++t)
    {
        if (std::memcmp (d + r.p, "MTrk", 4) != 0) break;
        r.p += 4;
        const uint32_t len = r.u32();
        size_t end = std::min (n, r.p + len);
        if (casm != std::string::npos && casm > r.p && casm < end) end = casm;
        uint32_t tick = 0;
        uint8_t running = 0;
        while (r.p < end)
        {
            uint32_t delta = 0;
            for (int k = 0; k < 4 && r.p < end; ++k) { const uint8_t c = d[r.p++]; delta = (delta << 7) | (c & 0x7f); if (! (c & 0x80)) break; }
            tick += delta;
            if (r.p >= end) break;
            uint8_t st8 = d[r.p];
            if (st8 & 0x80) { ++r.p; if (st8 < 0xf0) running = st8; }
            else if (running) st8 = running;
            else break;

            if (st8 == 0xff)
            {
                if (r.p + 1 > end) break;
                const uint8_t type = d[r.p++];
                uint32_t ml = 0;
                for (int k = 0; k < 4 && r.p < end; ++k) { const uint8_t c = d[r.p++]; ml = (ml << 7) | (c & 0x7f); if (! (c & 0x80)) break; }
                if (r.p + ml > end) { r.p = end; break; }
                const uint8_t* m = d + r.p;
                if (type == 0x51 && ml == 3 && ! haveTempo) { st.tempo = 60000000.0 / (double) (m[0] << 16 | m[1] << 8 | m[2]); haveTempo = true; }
                else if (type == 0x58 && ml >= 2 && ! haveSig) { st.sigNum = std::max (1, (int) m[0]); st.sigDen = 1 << std::min (4, (int) m[1]); haveSig = true; }
                else if (type == 0x06 || (type == 0x01 && sectionFromMarker (std::string ((const char*) m, ml)) != NoSec))
                    markers.push_back ({ tick, std::string ((const char*) m, ml) });
                else if (type == 0x03 && ! trackNames.count (t)) trackNames[t] = std::string ((const char*) m, ml);
                r.p += ml;
            }
            else if (st8 == 0xf0 || st8 == 0xf7)
            {
                uint32_t sl = 0;
                for (int k = 0; k < 4 && r.p < end; ++k) { const uint8_t c = d[r.p++]; sl = (sl << 7) | (c & 0x7f); if (! (c & 0x80)) break; }
                r.p += sl;
            }
            else
            {
                const int hi = st8 & 0xf0;
                const int nd = (hi == 0xc0 || hi == 0xd0) ? 1 : 2;
                if (r.p + nd > end) break;
                const uint8_t a = d[r.p], b = nd == 2 ? d[r.p + 1] : 0;
                r.p += nd;
                evs.push_back ({ tick, t, st8, a, b });
            }
            endTick = std::max (endTick, tick);
        }
        r.p = end;
        if (casm != std::string::npos && r.p == casm) break;
    }

    // formato e inizio delle sezioni
    for (auto& m : markers)
    {
        const auto s = squash (m.text);
        if (s == "SFF1" || s == "SFF2") st.format = s;
    }
    struct Span { int sec; uint32_t from, to; };
    std::vector<Marker> sorted = markers;
    std::stable_sort (sorted.begin(), sorted.end(), [] (const Marker& a, const Marker& b) { return a.tick < b.tick; });
    std::vector<Span> spans;
    uint32_t firstSection = UINT32_MAX;
    for (size_t i = 0; i < sorted.size(); ++i)
    {
        const int s = sectionFromMarker (sorted[i].text);
        if (s == NoSec) continue;
        uint32_t to = endTick;
        for (size_t k = i + 1; k < sorted.size(); ++k)
            if (sorted[k].tick > sorted[i].tick) { to = sorted[k].tick; break; }
        spans.push_back ({ s, sorted[i].tick, to });
        firstSection = std::min (firstSection, sorted[i].tick);
    }
    if (spans.empty())
    {
        // file MIDI senza marcatori: tutto il brano diventa l'Arranger A
        spans.push_back ({ MainA, 0, endTick });
        firstSection = 0;
        st.warnings.push_back ("nessun marcatore di sezione: tutto il file è ARRANGER A");
    }

    const double bpb = st.beatsPerBar();

    // tabelle dei canali del CASM (stili Yamaha)
    std::vector<CasmSeg> casmSegs;
    if (casm != std::string::npos) casmSegs = parseCasm (d, n, casm);
    bool haveCasm = false;
    int globalMap[16];
    std::fill (std::begin (globalMap), std::end (globalMap), -1);
    for (auto& seg : casmSegs)
        for (auto& e : seg.entries) { haveCasm = true; if (globalMap[e.src] < 0) globalMap[e.src] = e.part; }

    for (auto& sp : spans)
    {
        auto& sec = st.secs[(size_t) sp.sec];
        if (sec.present) continue;     // sezione ripetuta: vale la prima
        sec.present = true;
        double len = (sp.to - sp.from) / ppq;
        const double bars = len / bpb;
        if (std::abs (bars - std::round (bars)) < 0.05) len = std::max (1.0, std::round (bars)) * bpb;
        sec.length = std::max (len, bpb * 0.25);
        // canali sorgente: dal CASM, nell'ordine della tabella
        for (auto& seg : casmSegs)
            if (std::find (seg.secs.begin(), seg.secs.end(), sp.sec) != seg.secs.end())
                for (auto& e : seg.entries)
                {
                    bool dup = false;
                    for (auto& src : sec.sources) dup = dup || src.channel == e.src;
                    if (! dup) sec.sources.push_back (e.source);
                }
    }

    auto spanOf = [&] (uint32_t tick) -> const Span*
    {
        for (auto& sp : spans) if (tick >= sp.from && tick < sp.to) return &sp;
        return nullptr;
    };
    // parte di un evento fuori dalle sezioni (impostazione iniziale)
    auto setupPart = [&] (const RawEv& e)
    {
        const int ch = e.status & 15;
        if (haveCasm) return globalMap[ch];
        auto it = trackNames.find (e.track);
        if (it != trackNames.end()) { const int p = partFromTrackName (it->second); if (p >= 0) return p; }
        return partFromChannel (ch);
    };
    // canale sorgente di un evento dentro una sezione: con il CASM per canale, altrimenti una sorgente per parte
    auto sourceOf = [&] (const RawEv& e, const Span& sp) -> Source*
    {
        auto& sec = st.secs[(size_t) sp.sec];
        const int ch = e.status & 15;
        if (haveCasm)
        {
            for (auto& src : sec.sources) if (src.channel == ch) return &src;
            return nullptr;
        }
        const int part = setupPart (e);
        if (part < 0) return nullptr;
        for (auto& src : sec.sources) if (src.part == part) return &src;
        Source src;
        src.part = part;
        const PartRule r = defaultRule (part, sp.sec);
        src.zone[0] = src.zone[1] = src.zone[2] = r;
        sec.sources.push_back (src);
        return &sec.sources.back();
    };

    std::stable_sort (evs.begin(), evs.end(), [] (const RawEv& a, const RawEv& b) { return a.tick < b.tick; });
    struct Open { uint32_t tick; uint8_t vel; const Span* sp; Source* src; };
    std::map<int, std::vector<Open>> open;     // (canale<<8 | nota) -> note aperte
    int unknown = 0;
    // prima tutte le sorgenti (la creazione può spostare il vettore), poi le note
    for (auto& e : evs)
    {
        const int hi = e.status & 0xf0;
        if (((hi == 0x90 && e.d2 > 0) || hi == 0xb0 || hi == 0xc0 || hi == 0xe0) && e.tick >= firstSection)
            if (const Span* sp = spanOf (e.tick)) sourceOf (e, *sp);
    }
    for (auto& e : evs)
    {
        const int hi = e.status & 0xf0;
        const bool on = hi == 0x90 && e.d2 > 0;
        const bool off = hi == 0x80 || (hi == 0x90 && e.d2 == 0);
        const int key = (e.status & 15) << 8 | e.d1;
        if (on)
        {
            const Span* sp = spanOf (e.tick);
            Source* src = sp != nullptr ? sourceOf (e, *sp) : nullptr;
            if (src == nullptr) { ++unknown; continue; }
            open[key].push_back ({ e.tick, e.d2, sp, src });
            continue;
        }
        if (off)
        {
            auto it = open.find (key);
            if (it == open.end() || it->second.empty()) continue;
            const Open o = it->second.front();
            it->second.erase (it->second.begin());
            auto& sec = st.secs[(size_t) o.sp->sec];
            if (o.src->track.notes.size() > 20000) continue;
            const double bt = (o.tick - o.sp->from) / ppq;
            const double l = std::max (1.0 / ppq, std::min ((double) (e.tick - o.tick), (double) (o.sp->to - o.tick)) / ppq);
            if (bt < sec.length) o.src->track.notes.push_back ({ bt, l, e.d1, o.vel });
            continue;
        }
        if (hi == 0xb0 || hi == 0xc0 || hi == 0xe0)
        {
            const Ctrl c { 0, (uint8_t) hi, e.d1, e.d2 };
            if (e.tick < firstSection)
            {
                const int part = setupPart (e);
                if (part >= 0) st.setup[(size_t) part].push_back (c);
            }
            else if (const Span* sp = spanOf (e.tick))
            {
                if (Source* src = sourceOf (e, *sp))
                {
                    auto cc = c;
                    cc.beat = (e.tick - sp->from) / ppq;
                    if (cc.beat < st.secs[(size_t) sp->sec].length && src->track.ctrls.size() < 4000) src->track.ctrls.push_back (cc);
                }
            }
        }
    }
    if (unknown > 0) st.warnings.push_back (std::to_string (unknown) + " note su canali non usati dall'arranger sono state ignorate");

    for (auto& sec : st.secs)
    {
        for (auto& src : sec.sources)
            std::stable_sort (src.track.notes.begin(), src.track.notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
        // via i canali senza note né controlli
        sec.sources.erase (std::remove_if (sec.sources.begin(), sec.sources.end(),
                                           [] (const Source& x) { return x.track.notes.empty() && x.track.ctrls.empty(); }), sec.sources.end());
    }
    if (casm != std::string::npos && ! haveCasm) st.warnings.push_back ("CASM senza tabelle dei canali: uso le regole predefinite");

    // fill, break ed ending finiscono con l'ultima battuta che suona: niente battute mute in coda
    for (int sc = 0; sc < NumSecs; ++sc)
    {
        auto& sec = st.secs[(size_t) sc];
        if (! sec.present || ! (isFill (sc) || sc == Break || isEnding (sc))) continue;
        double last = 0;
        for (auto& src : sec.sources) for (auto& nt : src.track.notes) last = std::max (last, nt.beat + (isEnding (sc) ? nt.len : 0.0));
        const double bars = std::max (1.0, std::ceil (last / bpb - 1e-6));
        if (bars * bpb < sec.length - 1e-6)
        {
            st.warnings.push_back (std::string (secName (sc)) + ": tolte le battute mute in coda");
            sec.length = bars * bpb;
        }
    }

    if (st.firstMain() == NoSec) { error = "lo stile non ha nessuna sezione ARRANGER (Main A-D)"; return false; }
    return true;
}

std::vector<StyleVoice> collectVoices (const Style& st)
{
    std::vector<StyleVoice> out;
    auto add = [&out] (StyleVoice v) { for (auto& o : out) if (o == v) return; out.push_back (v); };
    int msb[NumParts], lsb[NumParts], prog[NumParts];
    for (int p = 0; p < NumParts; ++p)
    {
        // come nel sintetizzatore: batteria la parte BATTERIA (canale 10) e chi sceglie un banco batteria;
        // le percussioni possono suonare anche uno strumento melodico
        msb[p] = p == Drum ? 127 : 0; lsb[p] = 0; prog[p] = -1;
        for (auto& c : st.setup[(size_t) p])
        {
            if (c.status == 0xb0 && c.d1 == 0) msb[p] = c.d2;
            if (c.status == 0xb0 && c.d1 == 32) lsb[p] = c.d2;
            if (c.status == 0xc0) prog[p] = c.d1;
        }
        add ({ p, msb[p], lsb[p], std::max (0, prog[p]) });
    }
    // il banco scelto in una sezione resta valido anche dopo: per ogni parte tutte le combinazioni
    // dei banchi e dei programmi che compaiono (sono poche)
    std::vector<int> msbs[NumParts], lsbs[NumParts], progs[NumParts];
    auto put = [] (std::vector<int>& v, int x) { if (std::find (v.begin(), v.end(), x) == v.end()) v.push_back (x); };
    for (int p = 0; p < NumParts; ++p) { put (msbs[p], msb[p]); put (lsbs[p], lsb[p]); if (prog[p] >= 0) put (progs[p], prog[p]); }
    for (auto& sec : st.secs)
        for (auto& so : sec.sources)
            for (auto& c : so.track.ctrls)
            {
                if (c.status == 0xb0 && c.d1 == 0) put (msbs[so.part], c.d2);
                if (c.status == 0xb0 && c.d1 == 32) put (lsbs[so.part], c.d2);
                if (c.status == 0xc0) put (progs[so.part], c.d1);
            }
    for (int p = 0; p < NumParts; ++p)
        for (int m : msbs[p]) for (int l : lsbs[p]) for (int g : progs[p]) add ({ p, m, l, g });
    return out;
}

PartRule defaultPartRule (int part, int sec) { return defaultRule (part, sec); }
}
