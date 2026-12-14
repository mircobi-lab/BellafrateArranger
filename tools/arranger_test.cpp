// Prova del motore senza DAW: controlli automatici e demo audio (WAV) con i suoni interni.
//   arranger_test check                      controlli su accordi e trasposizioni
//   arranger_test style <file>               legge uno stile e lo suona per intero (note appese?)
//   arranger_test demo <file> <out.wav>      demo con giro DO LAm FA SOL e cambi di variazione
#include "Arranger.h"
#include "TestSounds.h"
#include "Song.h"
#include "AudioPlayer.h"
#include "StyleWriter.h"
#include "Sf2Subset.h"
#include "StyleBuilder.h"
#if BFA_WITH_GM
#include "GmSynth.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <map>
#include <tuple>
#include <functional>
#include <memory>
#include <iterator>
#include <vector>

using namespace bfa;

namespace
{
int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("ERRORE: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

struct Sink : EventSink
{
    std::vector<OutEvent> ev;
    void add (const OutEvent& e) noexcept override { ev.push_back (e); }
};

Chord fromNotes (std::initializer_list<int> notes, ChordMode m = ChordMode::Fingered)
{
    bool held[128] = {};
    for (int n : notes) held[n] = true;
    return recognise (held, m);
}

bool loadFile (const char* path, Style& st)
{
    std::ifstream f (path, std::ios::binary);
    std::vector<uint8_t> d ((std::istreambuf_iterator<char> (f)), {});
    std::string err;
    if (! loadStyle (d.data(), d.size(), path, st, err)) { std::printf ("%s: %s\n", path, err.c_str()); return false; }
    return true;
}

void checks()
{
    struct { std::initializer_list<int> notes; const char* name; } chords[] = {
        { { 60, 64, 67 }, "DO" }, { { 57, 60, 64 }, "LA m" }, { { 55, 59, 62, 65 }, "SOL 7" }, { { 60, 64, 67, 69 }, "DO 6" },
        { { 57, 60, 64, 67 }, "LA m7" }, { { 52, 55, 60 }, "DO/MI" }, { { 53, 57, 60, 64 }, "FA 7+" }, { { 59, 62, 65, 69 }, "SI m7(b5)" },
        { { 50, 53, 56, 59 }, "RE dim7" }, { { 60, 65, 67 }, "DO sus4" }, { { 58, 62, 65 }, "SIb" }, { { 51, 54, 58 }, "MIb m" },
        { { 48 }, "DO" }, { { 60, 63 }, "DO m" },
    };
    for (auto& c : chords)
    {
        const auto got = chordName (fromNotes (c.notes));
        CHECK (got == c.name, "accordo atteso %s, riconosciuto %s", c.name, got.c_str());
    }
    // single finger: tasto più acuto = fondamentale, nero a sinistra = minore, bianco = settima
    CHECK (chordName (fromNotes ({ 57 }, ChordMode::Single)) == "LA", "single LA");
    CHECK (chordName (fromNotes ({ 56, 57 }, ChordMode::Single)) == "LA m", "single LA m");
    CHECK (chordName (fromNotes ({ 55, 57 }, ChordMode::Single)) == "LA 7", "single LA 7");
    CHECK (chordName (fromNotes ({ 54, 55, 57 }, ChordMode::Single)) == "LA m7", "single LA m7");

    PartRule acc; acc.ntt = Ntt::Chord; acc.lo = 48; acc.hi = 88;
    PartRule bass; bass.ntt = Ntt::Bass; bass.lo = 24; bass.hi = 67;
    auto tr = [] (std::initializer_list<int> src, const PartRule& r, Chord c, bool inv = false)
    {
        std::vector<int> v;
        for (int s : src) v.push_back (transformNote (s, r, c, inv));
        return v;
    };
    auto C = [] (int root, int type, int bassPc = -1) { Chord c; c.root = root; c.type = type; c.bass = bassPc; c.valid = true; return c; };
    CHECK ((tr ({ 60, 64, 67 }, acc, C (9, Min)) == std::vector<int> { 57, 60, 64 }), "DO MI SOL su LA m");
    CHECK ((tr ({ 60, 64, 67 }, acc, C (7, Sev)) == std::vector<int> { 55, 59, 62 }), "DO MI SOL su SOL 7");
    CHECK ((tr ({ 60, 64, 67, 71 }, acc, C (7, Sev)) == std::vector<int> { 55, 59, 62, 65 }), "settima su SOL 7");
    CHECK ((tr ({ 60, 64, 67, 71 }, acc, C (0, Maj)) == std::vector<int> { 60, 64, 67, 72 }), "settima maggiore su DO: raddoppio");
    CHECK ((tr ({ 60, 64, 67 }, acc, C (2, Min7b5)) == std::vector<int> { 62, 65, 68 }), "RE m7(b5)");
    CHECK ((tr ({ 60, 64, 67 }, acc, C (5, Sus4)) == std::vector<int> { 65, 70, 72 }), "FA sus4");
    CHECK ((tr ({ 36, 43, 45 }, bass, C (9, Min)) == std::vector<int> { 33, 40, 42 }), "basso su LA m");
    CHECK ((tr ({ 36 }, bass, C (0, Maj, 4), true) == std::vector<int> { 40 }), "basso rivoltato DO/MI");
    CHECK ((tr ({ 60, 61, 63 }, acc, C (0, Maj)) == std::vector<int> { 60, 61, 63 }), "note cromatiche su DO restano");
    PartRule drum; drum.drum = true;
    CHECK ((tr ({ 36, 38 }, drum, C (9, Min)) == std::vector<int> { 36, 38 }), "batteria non trasposta");
    std::printf ("controlli accordi e trasposizioni: %s\n", failures == 0 ? "OK" : "con errori");
}

// suona tutto lo stile e controlla che ogni nota accesa venga spenta
void playStyle (const Style& st, Sink& sink, double sr, std::vector<std::pair<double, std::vector<int>>> script, double seconds, bool verbose)
{
    Arranger a;
    a.setStyle (&st);
    Settings s;
    a.setSettings (s);
    const int block = 256;
    const double bpm = st.tempo;
    int lastSec = -2;
    size_t step = 0;
    std::vector<int> left;
    for (int done = 0; done < (int) (seconds * sr); done += block)
    {
        const double t = done / sr;
        while (step < script.size() && script[step].first <= t)
        {
            const size_t mark = sink.ev.size();
            auto& cmd = script[step].second;
            if (cmd[0] == -1)   // accordo: note della sinistra
            {
                for (int n : left) { const uint8_t off[3] = { 0x80, (uint8_t) n, 0 }; a.midiIn (off, 3, 0, sink); }
                left.assign (cmd.begin() + 1, cmd.end());
                for (int n : left) { const uint8_t on[3] = { 0x90, (uint8_t) n, 90 }; a.midiIn (on, 3, 0, sink); }
            }
            else a.command ((Cmd) cmd[0], 0, sink);
            for (size_t i = mark; i < sink.ev.size(); ++i) sink.ev[i].sample += done;
            ++step;
        }
        const size_t before = sink.ev.size();
        a.run (0, block, sr, bpm, sink);
        for (size_t i = before; i < sink.ev.size(); ++i) sink.ev[i].sample += done;
        const auto stt = a.status();
        if (verbose && stt.section != lastSec)
        {
            std::printf ("  %6.2fs  %-12s accordo %s\n", t, stt.section >= 0 ? secName (stt.section) : "FERMO", chordName (stt.chord).c_str());
            lastSec = stt.section;
        }
    }
    // spegne tutto e controlla le note appese
    a.panic ((int) (seconds * sr), sink);
    for (int n : left) { const uint8_t off[3] = { 0x80, (uint8_t) n, 0 }; a.midiIn (off, 3, 0, sink); }
    int on[NumOutParts][128] = {};
    int notes = 0;
    for (auto& e : sink.ev)
    {
        const int hi = e.bytes[0] & 0xf0;
        if (hi == 0x90) { ++on[e.part][e.bytes[1]]; ++notes; }
        if (hi == 0x80) --on[e.part][e.bytes[1]];
    }
    int stuck = 0;
    for (auto& p : on) for (int v : p) if (v != 0) ++stuck;
    CHECK (stuck == 0, "%s: %d note non spente", st.name.c_str(), stuck);
    std::printf ("  %d note suonate, note appese: %d\n", notes, stuck);
}

std::vector<std::pair<double, std::vector<int>>> demoScript (const Style& st)
{
    const double bar = st.beatsPerBar() * 60.0 / st.tempo;
    std::vector<std::pair<double, std::vector<int>>> s;
    s.push_back ({ 0.0, { (int) Cmd::Intro1 } });
    s.push_back ({ 0.0, { (int) Cmd::SyncStart } });
    const std::vector<std::vector<int>> prog = { { -1, 48, 52, 55 }, { -1, 45, 48, 52 }, { -1, 41, 45, 48 }, { -1, 43, 47, 50, 53 } };
    double t = 0.05;
    s.push_back ({ t, prog[0] });
    t = st.secs[Intro1].length / st.beatsPerBar() * bar + 0.01;   // fine dell'intro
    int k = 0;
    const Cmd vars[] = { Cmd::VarA, Cmd::VarB, Cmd::VarC, Cmd::VarD };
    for (int round = 0; round < 4; ++round)
    {
        for (int c = 0; c < 4; ++c) { s.push_back ({ t + (c * 2) * bar - 0.02, prog[(size_t) ((c + k) % 4)] }); }
        if (round < 3) s.push_back ({ t + 7.25 * bar, { (int) vars[round + 1] } });
        t += 8 * bar;
    }
    s.push_back ({ t - 0.6 * bar, { (int) Cmd::Ending1 } });
    s.push_back ({ t, prog[0] });
    return s;
}

void writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    std::ofstream f (path, std::ios::binary);
    const uint32_t n = (uint32_t) L.size(), bytes = n * 4;
    auto u32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto u16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); u32 (36 + bytes); f.write ("WAVEfmt ", 8); u32 (16); u16 (1); u16 (2); u32 ((uint32_t) sr); u32 ((uint32_t) sr * 4); u16 (4); u16 (16);
    f.write ("data", 4); u32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        const int16_t l = (int16_t) std::clamp (L[i] * 32767.f, -32768.f, 32767.f), r = (int16_t) std::clamp (R[i] * 32767.f, -32768.f, 32767.f);
        f.write ((const char*) &l, 2); f.write ((const char*) &r, 2);
    }
}
}

// WAV PCM 16/24 bit o float 32, mono o stereo: basta per le prove
static bool readWav (const char* path, AudioClip& c)
{
    std::ifstream f (path, std::ios::binary);
    std::vector<uint8_t> d ((std::istreambuf_iterator<char> (f)), {});
    if (d.size() < 44 || std::memcmp (d.data(), "RIFF", 4) != 0) return false;
    int ch = 0, bits = 0, fmt = 0;
    size_t p = 12;
    auto u16 = [&] (size_t o) { return (int) (d[o] | d[o + 1] << 8); };
    auto u32 = [&] (size_t o) { return (uint32_t) (d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (uint32_t) d[o + 3] << 24); };
    while (p + 8 <= d.size())
    {
        const uint32_t len = u32 (p + 4);
        if (std::memcmp (&d[p], "fmt ", 4) == 0) { fmt = u16 (p + 8); ch = u16 (p + 10); c.sampleRate = u32 (p + 12); bits = u16 (p + 22); }
        if (std::memcmp (&d[p], "data", 4) == 0 && ch > 0)
        {
            const int bps = bits / 8;
            const size_t n = std::min ((size_t) len, d.size() - p - 8) / (size_t) (bps * ch);
            c.left.resize (n); c.right.resize (n);
            for (size_t i = 0; i < n; ++i)
                for (int k = 0; k < std::min (ch, 2); ++k)
                {
                    const size_t o = p + 8 + (i * (size_t) ch + (size_t) k) * (size_t) bps;
                    float v = 0;
                    if (fmt == 3 && bits == 32) { uint32_t u = u32 (o); std::memcpy (&v, &u, 4); }
                    else if (bits == 16) v = (int16_t) u16 (o) / 32768.f;
                    else if (bits == 24) v = ((int32_t) (u32 (o - 1) & 0xffffff00)) / 2147483648.f;
                    (k == 0 ? c.left : c.right)[i] = v;
                }
            if (ch == 1) c.right = c.left;
            return n > 0;
        }
        p += 8 + len + (len & 1);
    }
    return false;
}

int main (int argc, char** argv)
{
    if (argc >= 2 && std::strcmp (argv[1], "check") == 0) { checks(); return failures ? 1 : 0; }
    if (argc >= 3 && std::strcmp (argv[1], "style") == 0)
    {
        Style st;
        if (! loadFile (argv[2], st)) return 1;
        std::printf ("%s  formato %s  tempo %.1f  %d/%d\n", st.name.c_str(), st.format.c_str(), st.tempo, st.sigNum, st.sigDen);
        for (int s = 0; s < NumSecs; ++s)
            if (st.has (s))
            {
                const auto& sec = st.secs[(size_t) s];
                std::printf ("  %-12s %5.1f quarti  %4d note  canali:", secName (s), sec.length, sec.notes());
                for (auto& src : sec.sources)
                    std::printf (" %d>%s%s", src.channel + 1, partName (src.part), src.chordMask != ~0ull && ((src.chordMask >> 8) & 1) && ! (src.chordMask & 1) ? "(min)" : "");
                std::printf ("\n");
            }
        for (auto& w : st.warnings) std::printf ("  avviso: %s\n", w.c_str());
        Sink sink;
        playStyle (st, sink, 44100, demoScript (st), 60, true);
        return failures ? 1 : 0;
    }
    if (argc >= 4 && std::strcmp (argv[1], "demo") == 0)
    {
        Style st;
        if (! loadFile (argv[2], st)) return 1;
        const int sr = 44100;
        Sink sink;
        const auto script = demoScript (st);
        const double seconds = script.back().first + 6;
        playStyle (st, sink, sr, script, seconds, false);
        std::stable_sort (sink.ev.begin(), sink.ev.end(), [] (const OutEvent& a, const OutEvent& b) { return a.sample < b.sample; });
        TestSounds test;
        test.prepare (sr);
        std::function<void (float*, float*, int)> render = [&] (float* l, float* r, int k) { test.render (l, r, k); };
        std::function<void (const OutEvent&)> handle = [&] (const OutEvent& ev) { test.handle (ev.part, ev.bytes, ev.size); };
#if BFA_WITH_GM
        std::unique_ptr<GmSynth> gm;
        if (argc >= 5)
        {
            std::string err;
            std::vector<std::string> banks { argv[4] };
            for (int a = 5; a < argc && a < 8; ++a) banks.push_back (argv[a]);
            gm = GmSynth::create (banks, sr, err);
            // BFA_BANKS=parte:banco,... (es. 2:1 = basso dal secondo banco)
            if (const char* m = std::getenv ("BFA_BANKS"))
                for (std::string t = m; ! t.empty();)
                {
                    const auto c = t.find (','); const std::string one = t.substr (0, c);
                    const auto k = one.find (':');
                    if (k != std::string::npos) gm->setBank (std::atoi (one.substr (0, k).c_str()), std::atoi (one.substr (k + 1).c_str()));
                    t = c == std::string::npos ? "" : t.substr (c + 1);
                }
            if (gm == nullptr) { std::printf ("SoundFont: %s\n", err.c_str()); return 1; }
            gm->setMaster (1.0f);
            render = [&] (float* l, float* r, int k) { gm->render (l, r, k); };
            handle = [&] (const OutEvent& ev) { gm->handle (ev.part, ev.bytes, ev.size); };
        }
#endif
        std::vector<float> L ((size_t) (seconds * sr) + 1, 0.f), R (L.size(), 0.f);
        size_t e = 0;
        int pos = 0;
        while (pos < (int) L.size())
        {
            const int next = e < sink.ev.size() ? std::min ((int) L.size(), sink.ev[e].sample) : (int) L.size();
            if (next > pos) { render (L.data() + pos, R.data() + pos, next - pos); pos = next; }
            while (e < sink.ev.size() && sink.ev[e].sample <= pos) { handle (sink.ev[e]); ++e; }
            if (e >= sink.ev.size() && pos < (int) L.size()) { render (L.data() + pos, R.data() + pos, (int) L.size() - pos); pos = (int) L.size(); }
        }
#if BFA_WITH_GM
        if (gm != nullptr && std::getenv ("BFA_SHOWVOICES"))
            for (int p = 0; p < NumOutParts; ++p) { const auto m = gm->current (p); std::printf ("  parte %d: %d/%d %s q%d\n", p, m.bank, m.prog, m.name, (int) m.quality); }
#endif
        float peak = 0;
        double sum = 0;
        for (size_t i = 0; i < L.size(); ++i) { peak = std::max ({ peak, std::abs (L[i]), std::abs (R[i]) }); sum += L[i] * L[i]; }
        std::printf ("demo %s: %.1f s, picco %.2f, RMS %.3f\n", argv[3], seconds, peak, std::sqrt (sum / L.size()));
        writeWav (argv[3], L, R, sr);
        return failures ? 1 : 0;
    }
#if BFA_WITH_GM
    if (argc >= 4 && std::strcmp (argv[1], "clips") == 0)
    {
        // clips <stile> <cartella>: smonta lo stile in clip MIDI, le rimonta con buildStyle e confronta
        namespace fs = std::filesystem;
        Style a;
        if (! loadFile (argv[2], a)) return 1;
        fs::create_directories (argv[3]);
        const int ppq = 480;
        auto smf = [&] (const std::vector<std::tuple<uint32_t, int, std::vector<uint8_t>>>& evIn, uint32_t endTick)
        {
            auto ev = evIn;
            std::stable_sort (ev.begin(), ev.end(), [] (auto& x, auto& y) { return std::get<0> (x) != std::get<0> (y) ? std::get<0> (x) < std::get<0> (y) : std::get<1> (x) < std::get<1> (y); });
            std::vector<uint8_t> t;
            auto vlq = [&t] (uint32_t v) { uint8_t b[5]; int n = 0; b[n++] = v & 0x7f; while ((v >>= 7)) b[n++] = (uint8_t) ((v & 0x7f) | 0x80); while (n) t.push_back (b[--n]); };
            const uint32_t us = (uint32_t) std::round (60000000.0 / a.tempo);
            vlq (0); for (uint8_t x : std::initializer_list<uint8_t> { 0xff, 0x51, 0x03, (uint8_t) (us >> 16), (uint8_t) (us >> 8), (uint8_t) us }) t.push_back (x);
            int dd = 0; for (int d = a.sigDen; d > 1; d >>= 1) ++dd;
            vlq (0); for (uint8_t x : std::initializer_list<uint8_t> { 0xff, 0x58, 0x04, (uint8_t) a.sigNum, (uint8_t) dd, 0x18, 0x08 }) t.push_back (x);
            uint32_t last = 0;
            for (auto& e : ev) { vlq (std::get<0> (e) - last); last = std::get<0> (e); t.insert (t.end(), std::get<2> (e).begin(), std::get<2> (e).end()); }
            vlq (endTick > last ? endTick - last : 0); for (uint8_t x : std::initializer_list<uint8_t> { 0xff, 0x2f, 0x00 }) t.push_back (x);
            std::vector<uint8_t> f { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, (uint8_t) (ppq >> 8), (uint8_t) ppq, 'M', 'T', 'r', 'k' };
            for (int k = 3; k >= 0; --k) f.push_back ((uint8_t) (t.size() >> (8 * k)));
            f.insert (f.end(), t.begin(), t.end());
            return f;
        };
        static const char* yname[NumSecs] = { "Intro A", "Intro B", "Intro C", "Main A", "Main B", "Main C", "Main D", "Fill In AA", "Fill In BB", "Fill In CC", "Fill In DD", "Fill In BA", "Ending A", "Ending B", "Ending C" };
        static const char* pname[NumParts] = { "Perc", "Batteria", "Basso", "Acc 1", "Acc 2", "Pad", "Frase 1", "Frase 2" };
        static const int dest[NumParts] = { 8, 9, 10, 11, 12, 13, 14, 15 };
        std::vector<StyleClip> clips;
        for (int sx = 0; sx < NumSecs; ++sx)
        {
            const auto& sec = a.secs[(size_t) sx];
            if (! sec.present) continue;
            const bool perPart = isFill (sx);       // i fill un file per parte, il resto un file per sezione
            std::map<int, std::vector<std::tuple<uint32_t, int, std::vector<uint8_t>>>> files;
            for (auto& so : sec.sources)
            {
                auto& ev = files[perPart ? so.part : -1];
                const uint8_t ch = (uint8_t) dest[so.part];
                if (sx == MainA)
                    for (auto& c : a.setup[(size_t) so.part])
                        ev.push_back ({ 0, 0, (c.status == 0xc0) ? std::vector<uint8_t> { (uint8_t) (c.status | ch), c.d1 } : std::vector<uint8_t> { (uint8_t) (c.status | ch), c.d1, c.d2 } });
                for (auto& n : so.track.notes)
                {
                    const uint32_t t0 = (uint32_t) std::llround (n.beat * ppq), t1 = std::max (t0 + 1, (uint32_t) std::llround ((n.beat + n.len) * ppq));
                    ev.push_back ({ t0, 2, { (uint8_t) (0x90 | ch), n.pitch, n.vel } });
                    ev.push_back ({ t1, 1, { (uint8_t) (0x80 | ch), n.pitch, 0 } });
                }
            }
            for (auto& [p, ev] : files)
            {
                const std::string fn = std::string (yname[sx]) + (p >= 0 ? std::string (" - ") + pname[p] : std::string()) + ".mid";
                auto bytes = smf (ev, (uint32_t) std::llround (sec.length * ppq));
                std::ofstream (fs::path (argv[3]) / fn, std::ios::binary).write ((const char*) bytes.data(), (std::streamsize) bytes.size());
                clips.push_back ({ fn, bytes });
            }
        }
        Style b;
        std::vector<std::string> log;
        std::string err;
        if (! buildStyle (clips, a.name, b, log, err)) { std::printf ("build: %s\n", err.c_str()); return 1; }
        int ok = 0, tot = 0, na = 0, nb = 0;
        for (int sx = 0; sx < NumSecs; ++sx)
        {
            if (! a.secs[(size_t) sx].present) continue;
            ++tot;
            bool same = b.secs[(size_t) sx].present && std::abs (a.secs[(size_t) sx].length - b.secs[(size_t) sx].length) < 1e-6;
            for (int p = 0; p < NumParts; ++p)
            {
                std::vector<std::tuple<long long, int, int>> x, y;
                for (auto& so : a.secs[(size_t) sx].sources) if (so.part == p) for (auto& n : so.track.notes) x.push_back ({ std::llround (n.beat * ppq), n.pitch, n.vel });
                for (auto& so : b.secs[(size_t) sx].sources) if (so.part == p) for (auto& n : so.track.notes) y.push_back ({ std::llround (n.beat * ppq), n.pitch, n.vel });
                std::sort (x.begin(), x.end()); std::sort (y.begin(), y.end());
                na += (int) x.size(); nb += (int) y.size();
                if (x != y) { same = false; std::printf ("  %s %s: %zu note, ricostruite %zu\n", secName (sx), partName (p), x.size(), y.size()); }
            }
            ok += same;
        }
        std::printf ("%s: %zu clip, sezioni uguali %d su %d, note %d/%d, tempo %.1f/%.1f\n", argv[2], clips.size(), ok, tot, na, nb, a.tempo, b.tempo);
        if (std::getenv ("BFA_LOG")) for (auto& l : log) std::printf ("  %s\n", l.c_str());
        // lo stile costruito si scrive anche in .sty e si rilegge
        std::vector<uint8_t> sty;
        Style c;
        CHECK (writeStyle (b, StyleFormat::Sff1, sty, err) && loadStyle (sty.data(), sty.size(), b.name, c, err), "stile costruito non esportabile: %s", err.c_str());
        CHECK (ok == tot && na == nb, "ricostruzione diversa");
        return failures ? 1 : 0;
    }
    if (argc >= 5 && std::strcmp (argv[1], "subset") == 0)
    {
        // subset <stile> <sorgente.sf2> <nuovo.sf2>: SoundFont con le sole voci che lo stile usa
        Style st;
        if (! loadFile (argv[2], st)) return 1;
        std::string err;
        auto gm = GmSynth::create ({ argv[3] }, 44100, err);
        if (gm == nullptr) { std::printf ("SoundFont: %s\n", err.c_str()); return 1; }
        std::vector<Sf2Pick> picks;
        for (auto& v : collectVoices (st))
        {
            const bool drums = v.part == Drum || GmSynth::isDrumBank (v.msb);
            const auto m = gm->match (0, drums && ! GmSynth::isDrumBank (v.msb) ? 127 : v.msb, v.lsb, v.prog, drums);
            if (m.quality != GmSynth::None) picks.push_back ({ argv[3], m.bank, m.prog });
        }
        // suoni di destra e sinistra predefiniti dell'arranger: pianoforte (0) e archi (48)
        for (int prog : { 0, 48 }) { const auto m = gm->match (0, 0, 0, prog, false); if (m.quality != GmSynth::None) picks.push_back ({ argv[3], m.bank, m.prog }); }
        Sf2SubsetReport rep;
        if (argc >= 6 && std::strcmp (argv[5], "sfz") == 0)
        {
            // subset ... <cartella> sfz: stessa scelta di voci, scritta in SFZ
            if (! writeSfz (picks, argv[4], rep, err)) { std::printf ("sfz: %s\n", err.c_str()); return 1; }
            std::printf ("%s: %d preset SFZ, %d campioni WAV, %.2f MB, mancanti %zu\n", argv[4], rep.presets, rep.samples, rep.megabytes, rep.missing.size());
            for (auto& m : rep.missing) std::printf ("  manca %s\n", m.c_str());
            return 0;
        }
        if (! writeSf2Subset (picks, argv[4], "Prova " + st.name, rep, err)) { std::printf ("subset: %s\n", err.c_str()); return 1; }
        std::vector<Sf2PresetInfo> list;
        if (! listSf2Presets (argv[4], list, err)) { std::printf ("riletto: %s\n", err.c_str()); return 1; }
        std::printf ("%s: %d preset, %d strumenti, %d campioni, %.2f MB, mancanti %zu\n", argv[4], rep.presets, rep.instruments, rep.samples, rep.megabytes, rep.missing.size());
        for (auto& x : list) std::printf ("  %d/%d %s\n", x.bank, x.prog, x.name.c_str());
        return 0;
    }
    if (argc >= 4 && std::strcmp (argv[1], "voices") == 0)
    {
        // voce chiesta dallo stile, parte per parte, e preset scelto nel SoundFont
        Style st;
        std::string err;
        if (! loadFile (argv[2], st)) return 1;
        std::vector<std::string> banks;
        for (int i = 3; i < argc; ++i) banks.push_back (argv[i]);
        auto gm = GmSynth::create (banks, 44100, err);
        if (gm == nullptr) { std::printf ("SoundFont: %s\n", err.c_str()); return 1; }
        for (int b = 0; b < (int) banks.size(); ++b)
            std::printf ("banco %d: %zu preset, numerazione %s\n", b + 1, gm->presets (b).size(), gm->wideBanks (b) ? "a 14 bit (MSB*128+LSB)" : "XG/GS (banchi 0-128)");
        const char* q[] = { "SOSTITUITO", "PROBABILE", "ESATTO" };
        int exact = 0, total = 0;
        for (int p = 0; p < NumParts; ++p)
        {
            int msb = -1, lsb = 0, prog = -1;
            for (auto& c : st.setup[(size_t) p])
            {
                if (c.status == 0xb0 && c.d1 == 0) msb = c.d2;
                if (c.status == 0xb0 && c.d1 == 32) lsb = c.d2;
                if (c.status == 0xc0) prog = c.d1;
            }
            if (prog < 0) continue;
            const bool drums = p == Drum || GmSynth::isDrumBank (msb);
            for (int b = 0; b < (int) banks.size(); ++b)
            {
                const auto m = gm->match (b, drums && ! GmSynth::isDrumBank (msb) ? 127 : std::max (0, msb), lsb, prog, drums);
                ++total;
                if (m.quality == GmSynth::Exact) ++exact;
                std::printf ("  %-6s banco %d  MSB %3d LSB %3d PC %3d  ->  %-22s (banco sf %d, prog %d) %s, regola %s\n", partName (p), b + 1,
                             std::max (0, msb), lsb, prog, m.name, m.bank, m.prog, m.quality >= 0 ? q[m.quality] : "NESSUNO", m.rule);
            }
        }
        std::printf ("voci esatte: %d su %d\n", exact, total);
        return 0;
    }
#endif
    if (argc >= 4 && std::strcmp (argv[1], "export") == 0)
    {
        // export <stile> <out.sty> [sff1|sff2]: scrive, rilegge e confronta sezione per sezione
        Style a;
        if (! loadFile (argv[2], a)) return 1;
        const bool two = argc >= 5 && std::strcmp (argv[4], "sff2") == 0;
        std::vector<uint8_t> bytes;
        std::string err;
        if (! writeStyle (a, two ? StyleFormat::Sff2 : StyleFormat::Sff1, bytes, err)) { std::printf ("export: %s\n", err.c_str()); return 1; }
        { std::ofstream o (argv[3], std::ios::binary); o.write ((const char*) bytes.data(), (std::streamsize) bytes.size()); }
        Style b;
        if (! loadStyle (bytes.data(), bytes.size(), a.name, b, err)) { std::printf ("riletto: %s\n", err.c_str()); return 1; }
        int secsOk = 0, secsTot = 0, notesA = 0, notesB = 0;
        // SFF2 a tre fasce scritto in SFF1: resta solo la fascia di mezzo
        const bool oneZone = ! two && a.format == "SFF2";
        auto sig = [oneZone] (const Section& s, int part, bool rules)
        {
            // impronta: note (tempo al 1/480 di quarto, altezza, velocity) e regole delle sorgenti della parte
            long long h = 0;
            int n = 0;
            for (auto& so : s.sources)
            {
                if (so.part != part) continue;
                for (auto& x : so.track.notes) { h += (long long) std::llround (x.beat * 480) * 131 + x.pitch * 7 + x.vel; ++n; }
                if (rules)
                    for (int z = oneZone ? 1 : 0; z < (oneZone ? 2 : 3); ++z)
                    {
                        const auto& r = so.zone[z];
                        h += ((int) r.ntr * 11 + (int) r.ntt * 13 + r.lo * 17 + r.hi * 19 + (int) r.rtr * 23 + r.highKey * 29 + (int) r.drum * 31) * (z + 1);
                    }
                if (rules) h += (long long) (so.chordMask & ((1ull << 34) - 1)) % 1000003 + so.rootMask;
            }
            return std::make_pair (n, h);
        };
        for (int s = 0; s < NumSecs; ++s)
        {
            const auto& x = a.secs[(size_t) s];
            const auto& y = b.secs[(size_t) s];
            if (! x.present) continue;
            ++secsTot;
            bool ok = y.present && std::abs (x.length - y.length) < 1e-6;
            for (int p = 0; p < NumParts; ++p)
            {
                const auto ha = sig (x, p, false), hb = sig (y, p, false);
                notesA += ha.first; notesB += hb.first;
                if (ha != hb) { ok = false; std::printf ("  %s %s: note %d/%d diverse\n", secName (s), partName (p), ha.first, hb.first); }
                if (a.format != "MBSTUDIO91" && sig (x, p, true) != sig (y, p, true)) { ok = false; std::printf ("  %s %s: regole diverse\n", secName (s), partName (p)); }
            }
            if (ok) ++secsOk;
        }
        int setupOk = 0, setupTot = 0;
        for (int p = 0; p < NumParts; ++p)
        {
            bool plays = false;
            for (auto& sc : a.secs) for (auto& so : sc.sources) plays = plays || (so.part == p && ! so.track.notes.empty());
            if (! plays) continue;     // parte senza note: il suo setup non serve a niente
            ++setupTot;
            const bool same = a.setup[(size_t) p].size() == b.setup[(size_t) p].size();
            setupOk += same;
            if (! same) std::printf ("  setup %s: %zu controlli, riletti %zu\n", partName (p), a.setup[(size_t) p].size(), b.setup[(size_t) p].size());
        }
        if (oneZone) std::printf ("  nota: SFF1 ha una fascia sola, le tre fasce dello stile SFF2 diventano quella di mezzo\n");
        std::printf ("%s -> %s (%s, %zu byte): sezioni uguali %d su %d, note %d/%d, setup uguale per %d parti su %d, tempo %.1f/%.1f\n",
                     argv[2], argv[3], two ? "SFF2" : "SFF1", bytes.size(), secsOk, secsTot, notesA, notesB, setupOk, setupTot, a.tempo, b.tempo);
        CHECK (secsOk == secsTot && notesA == notesB, "esportazione diversa dall'originale");
        return failures ? 1 : 0;
    }
    if (argc >= 4 && std::strcmp (argv[1], "audio") == 0)
    {
        // audio <in.wav> <out.wav> [velocità] [semitoni] [rate host]: base audio passata dal lettore
        AudioClip clip;
        if (! readWav (argv[2], clip)) { std::printf ("WAV non leggibile: %s\n", argv[2]); return 1; }
        const double speed = argc >= 5 ? std::atof (argv[4]) : 1.0;
        const int semis = argc >= 6 ? std::atoi (argv[5]) : 0;
        const double host = argc >= 7 ? std::atof (argv[6]) : clip.sampleRate;
        const int block = 512;
        AudioPlayer pl;
        pl.prepare (host, block);
        pl.setClip (&clip);
        pl.play();
        std::vector<float> L, R, bl ((size_t) block), br ((size_t) block);
        int blocks = 0;
        const int ends0 = pl.endings();
        while (pl.playing() && blocks < 100000)
        {
            std::fill (bl.begin(), bl.end(), 0.f);
            std::fill (br.begin(), br.end(), 0.f);
            pl.run (bl.data(), br.data(), block, speed, semis, 1.f);
            L.insert (L.end(), bl.begin(), bl.end());
            R.insert (R.end(), br.begin(), br.end());
            ++blocks;
        }
        // durata attesa e frequenza misurata con gli attraversamenti dello zero nel tratto centrale
        const double expect = clip.seconds() / speed, got = L.size() / host;
        int zc = 0;
        const size_t a = L.size() / 4, b = L.size() * 3 / 4;
        for (size_t i = a + 1; i < b; ++i) if ((L[i - 1] < 0) != (L[i] < 0)) ++zc;
        const double hz = zc / 2.0 / ((b - a) / host);
        std::printf ("%s: %.2f s a velocità %.2f, %+d semitoni, host %.0f Hz -> %.2f s (attesi %.2f), frequenza centrale %.1f Hz, %s, fine segnalata %d\n",
                     argv[2], clip.seconds(), speed, semis, host, got, expect, hz, pl.stretching() ? "Rubber Band" : "diretto", pl.endings() - ends0);
        CHECK (std::abs (got - expect) < 0.1, "durata %.3f invece di %.3f", got, expect);
        CHECK (pl.endings() - ends0 == 1, "fine non segnalata");
        writeWav (argv[3], L, R, (int) host);
        return failures ? 1 : 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "song") == 0)
    {
        std::ifstream f (argv[2], std::ios::binary);
        std::vector<uint8_t> d ((std::istreambuf_iterator<char> (f)), {});
        Song sg;
        std::string err;
        const std::string path = argv[2];
        const bool kar = path.size() > 4 && (path.substr (path.size() - 4) == ".kar" || path.substr (path.size() - 4) == ".KAR");
        if (! loadSong (d.data(), d.size(), path, kar, sg, err)) { std::printf ("%s\n", err.c_str()); return 1; }
        std::printf ("%s  titolo \"%s\"  %zu eventi  %.1f quarti  %d/%d  tempo iniziale %.1f  cambi di tempo %zu  sillabe %zu\n",
                     path.c_str(), sg.title.c_str(), sg.events.size(), sg.length, sg.sigNum, sg.sigDen, sg.tempos.front().bpm, sg.tempos.size(), sg.lyrics.size());
        std::string line;
        int lines = 0;
        for (auto& sy : sg.lyrics)
        {
            if (sy.newLine && ! line.empty()) { if (lines++ < 8) std::printf ("  | %s\n", line.c_str()); line.clear(); }
            line += sy.text;
        }
        if (! line.empty() && lines < 8) std::printf ("  | %s\n", line.c_str());
        const int sr = 44100, block = 256;
        Sink sink;
        SongPlayer pl;
        pl.setSong (&sg, 0, sink);
        pl.command (SongCmd::PlayStop, 0, sink);
        const int tr = argc >= 6 ? std::atoi (argv[5]) : 0;
        int done = 0;
        int lastSyl = -1, sylSeen = 0;
        while (pl.playing() && done < sr * 600)
        {
            const size_t before = sink.ev.size();
            pl.run (0, block, sr, 1.0, tr, sink);
            for (size_t i = before; i < sink.ev.size(); ++i) sink.ev[i].sample += done;
            if (pl.syllable() != lastSyl) { lastSyl = pl.syllable(); ++sylSeen; }
            done += block;
        }
        int on[32][128] = {}, notes = 0;
        for (auto& e : sink.ev)
        {
            const int hi = e.bytes[0] & 0xf0;
            if (hi == 0x90 && e.bytes[2] > 0) { ++on[e.part - SongBase][e.bytes[1]]; ++notes; }
            if (hi == 0x80) --on[e.part - SongBase][e.bytes[1]];
        }
        int stuck = 0;
        for (auto& c : on) for (int v : c) if (v != 0) ++stuck;
        CHECK (stuck == 0, "base: %d note non spente", stuck);
        std::printf ("  durata %.1f s, %d note suonate, note appese: %d, sillabe passate: %d\n", done / (double) sr, notes, stuck, sylSeen - 1);
#if BFA_WITH_GM
        if (argc >= 5)
        {
            std::string e2;
            auto gm = GmSynth::create ({ argv[4] }, sr, e2);
            if (gm == nullptr) { std::printf ("SoundFont: %s\n", e2.c_str()); return 1; }
            gm->setMaster (1.0f);
            std::stable_sort (sink.ev.begin(), sink.ev.end(), [] (const OutEvent& a, const OutEvent& b) { return a.sample < b.sample; });
            std::vector<float> L ((size_t) done + sr * 2, 0.f), R (L.size(), 0.f);
            int pos = 0;
            for (auto& e : sink.ev)
            {
                if (e.sample > pos) { gm->render (L.data() + pos, R.data() + pos, e.sample - pos); pos = e.sample; }
                gm->handle (e.part, e.bytes, e.size);
            }
            gm->render (L.data() + pos, R.data() + pos, (int) L.size() - pos);
            writeWav (argv[3], L, R, sr);
            std::printf ("  scritto %s\n", argv[3]);
        }
#endif
        return failures ? 1 : 0;
    }
    std::printf ("uso: arranger_test check | style <file> | demo <file> <out.wav> [sf2...] | song <file> [out.wav sf2 [transpose]]\n");
    return 2;
}
