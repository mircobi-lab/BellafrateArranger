#include "Song.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace bfa
{
namespace
{
// I .kar spesso sono in Latin-1 (accenti italiani): se il testo non è UTF-8 valido lo converte
std::string toUtf8 (const std::string& s)
{
    bool valid = true;
    for (size_t i = 0; i < s.size() && valid;)
    {
        const auto c = (unsigned char) s[i];
        const int n = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : -1;
        if (n < 0 || i + (size_t) n >= s.size() + 0 && n > 0) { valid = false; break; }
        for (int k = 1; k <= n; ++k) if (((unsigned char) s[i + (size_t) k] >> 6) != 2) valid = false;
        i += (size_t) n + 1;
    }
    if (valid) return s;
    std::string o;
    for (unsigned char c : s)
    {
        if (c < 0x80) o += (char) c;
        else { o += (char) (0xc0 | c >> 6); o += (char) (0x80 | (c & 0x3f)); }
    }
    return o;
}

struct Raw { uint32_t tick; int order; uint8_t b[3]; uint8_t size; };
struct Text { uint32_t tick; int type; std::string text; };
}

double Song::tempoAt (double b) const
{
    double t = tempos.empty() ? 120.0 : tempos.front().bpm;
    for (auto& p : tempos) { if (p.beat <= b + 1e-9) t = p.bpm; else break; }
    return t;
}

bool loadSong (const uint8_t* d, size_t n, const std::string& name, bool karaoke, Song& sg, std::string& error)
{
    sg = Song();
    sg.name = name;
    if (n < 14 || std::memcmp (d, "MThd", 4) != 0) { error = "non è un file MIDI"; return false; }
    auto u32 = [&] (size_t p) { return (uint32_t) d[p] << 24 | (uint32_t) d[p + 1] << 16 | (uint32_t) d[p + 2] << 8 | d[p + 3]; };
    const uint32_t hlen = u32 (4);
    if (hlen < 6) { error = "intestazione MIDI rovinata"; return false; }
    const int ntrk = d[10] << 8 | d[11];
    const int division = d[12] << 8 | d[13];
    if ((division & 0x8000) || division == 0) { error = "il file usa il tempo SMPTE: non supportato"; return false; }
    const double ppq = division;

    std::vector<Raw> raw;
    std::vector<Text> texts;
    std::vector<std::pair<uint32_t, double>> tempos;
    uint32_t endTick = 0;
    bool haveSig = false;
    size_t p = 8 + hlen;
    int order = 0;
    for (int t = 0; t < ntrk && p + 8 <= n; ++t)
    {
        if (std::memcmp (d + p, "MTrk", 4) != 0) break;
        const size_t len = u32 (p + 4);
        size_t q = p + 8;
        const size_t end = std::min (n, q + len);
        uint32_t tick = 0;
        uint8_t running = 0;
        auto vlq = [&] () { uint32_t v = 0; for (int k = 0; k < 4 && q < end; ++k) { const uint8_t c = d[q++]; v = v << 7 | (c & 0x7f); if (! (c & 0x80)) break; } return v; };
        while (q < end)
        {
            tick += vlq();
            if (q >= end) break;
            uint8_t st = d[q];
            if (st & 0x80) { ++q; if (st < 0xf0) running = st; }
            else if (running) st = running;
            else break;
            if (st == 0xff)
            {
                if (q >= end) break;
                const uint8_t type = d[q++];
                const uint32_t ml = vlq();
                if (q + ml > end) break;
                const std::string text ((const char*) d + q, ml);
                if (type == 0x51 && ml == 3) tempos.push_back ({ tick, 60000000.0 / (double) (d[q] << 16 | d[q + 1] << 8 | d[q + 2]) });
                else if (type == 0x58 && ml >= 2 && ! haveSig) { sg.sigNum = std::max (1, (int) d[q]); sg.sigDen = 1 << std::min (4, (int) d[q + 1]); haveSig = true; }
                else if (type == 0x05 || type == 0x01) texts.push_back ({ tick, type, text });
                else if (type == 0x03 && t <= 1 && sg.title.empty() && ! text.empty()) sg.title = toUtf8 (text);
                q += ml;
            }
            else if (st == 0xf0 || st == 0xf7) { q += vlq(); }
            else
            {
                const int hi = st & 0xf0;
                const int nd = (hi == 0xc0 || hi == 0xd0) ? 1 : 2;
                if (q + (size_t) nd > end) break;
                Raw r { tick, order++, { st, d[q], nd == 2 ? d[q + 1] : (uint8_t) 0 }, (uint8_t) (nd + 1) };
                q += (size_t) nd;
                if (hi == 0x90 || hi == 0x80 || hi == 0xb0 || hi == 0xc0 || hi == 0xe0 || hi == 0xd0) raw.push_back (r);
            }
            endTick = std::max (endTick, tick);
        }
        p = end;
    }
    if (raw.empty()) { error = "il file non contiene note"; return false; }

    std::stable_sort (raw.begin(), raw.end(), [] (const Raw& a, const Raw& b) { return a.tick < b.tick; });
    for (auto& r : raw)
    {
        SongEvent e { r.tick / ppq, { r.b[0], r.b[1], r.b[2] }, r.size };
        sg.events.push_back (e);
    }
    std::stable_sort (tempos.begin(), tempos.end());
    if (tempos.empty() || tempos.front().first > 0) tempos.insert (tempos.begin(), { 0u, 120.0 });
    for (auto& t : tempos) sg.tempos.push_back ({ t.first / ppq, t.second });
    sg.length = endTick / ppq;

    // testi: eventi lyric (0x05); nei .kar eventi di testo (0x01) con / a capo, \ nuova strofa, @ intestazioni
    bool hasLyricMeta = false;
    for (auto& t : texts) hasLyricMeta = hasLyricMeta || (t.type == 0x05 && ! t.text.empty());
    int textCount = 0;
    for (auto& t : texts) if (t.type == 0x01) ++textCount;
    for (auto& t : texts) if (t.type == 0x01 && t.text.rfind ("@KMIDI", 0) == 0) karaoke = true;
    const int want = hasLyricMeta && ! karaoke ? 0x05 : (karaoke || textCount > 20) ? 0x01 : 0x05;
    std::stable_sort (texts.begin(), texts.end(), [] (const Text& a, const Text& b) { return a.tick < b.tick; });
    bool pendingLine = false;
    for (auto& t : texts)
    {
        if (t.type != want) continue;
        std::string s = t.text;
        if (want == 0x01 && ! s.empty() && s[0] == '@')
        {
            if (s.size() > 2 && s[1] == 'T' && sg.title.empty()) sg.title = toUtf8 (s.substr (2));
            continue;
        }
        Syllable sy { t.tick / ppq, {}, pendingLine, false };
        pendingLine = false;
        while (! s.empty() && (s[0] == '/' || s[0] == '\\' || s[0] == '\r' || s[0] == '\n'))
        {
            if (s[0] == '\\') sy.newPara = true;
            sy.newLine = true;
            s.erase (0, 1);
        }
        while (! s.empty() && (s.back() == '\r' || s.back() == '\n')) { s.pop_back(); pendingLine = true; }
        sy.text = toUtf8 (s);
        if (sy.text.empty() && ! sy.newLine) continue;
        sg.lyrics.push_back (sy);
    }
    if (! sg.lyrics.empty()) sg.lyrics.front().newLine = true;
    if (sg.title.empty()) sg.title = name;
    return true;
}

void SongPlayer::reset() noexcept
{
    beat = 0;
    next = 0;
    syl = -1;
    std::memset (drum, 0, sizeof (drum));
    drum[9] = true;
}

void SongPlayer::allOff (int sample, EventSink& sink) noexcept
{
    for (int ch = 0; ch < 16; ++ch)
    {
        for (int k = 0; k < 128; ++k)
            if (on[ch][k] != 0)
            {
                sink.add ({ sample, SongBase + ch, { 0x80, (uint8_t) (on[ch][k] - 1), 0 }, 3 });
                on[ch][k] = 0;
            }
        sink.add ({ sample, SongBase + ch, { 0xb0, 64, 0 }, 3 });       // pedale su
    }
}

void SongPlayer::setSong (const Song* s, int sample, EventSink& sink) noexcept
{
    if (s == sg) return;
    if (isPlaying) allOff (sample, sink);
    isPlaying = isPaused = false;
    sg = s;
    reset();
}

void SongPlayer::command (SongCmd c, int sample, EventSink& sink) noexcept
{
    if (sg == nullptr) return;
    switch (c)
    {
        case SongCmd::PlayStop:
            if (isPlaying) { allOff (sample, sink); isPlaying = isPaused = false; reset(); }
            else
            {
                reset();
                // controlli a zero e suoni di partenza su tutti i canali, come un "GM reset"
                for (int ch = 0; ch < 16; ++ch)
                {
                    sink.add ({ sample, SongBase + ch, { 0xb0, 121, 0 }, 3 });
                    sink.add ({ sample, SongBase + ch, { 0xb0, 0, (uint8_t) (ch == 9 ? 127 : 0) }, 3 });
                    sink.add ({ sample, SongBase + ch, { 0xb0, 32, 0 }, 3 });
                    sink.add ({ sample, SongBase + ch, { 0xc0, 0, 0 }, 2 });
                    sink.add ({ sample, SongBase + ch, { 0xb0, 7, 100 }, 3 });
                    sink.add ({ sample, SongBase + ch, { 0xb0, 10, 64 }, 3 });
                }
                isPlaying = true;
                isPaused = false;
            }
            break;
        case SongCmd::Stop:
            if (isPlaying) allOff (sample, sink);
            isPlaying = isPaused = false;
            reset();
            break;
        case SongCmd::Pause:
            if (! isPlaying) break;
            isPaused = ! isPaused;
            if (isPaused) allOff (sample, sink);
            break;
        case SongCmd::Rewind:
            if (isPlaying) { allOff (sample, sink); isPlaying = isPaused = false; }
            reset();
            break;
    }
}

void SongPlayer::emit (const SongEvent& e, int sample, int transpose, EventSink& sink) noexcept
{
    const int ch = e.bytes[0] & 15, hi = e.bytes[0] & 0xf0;
    OutEvent o { sample, SongBase + ch, { (uint8_t) hi, e.bytes[1], e.bytes[2] }, e.size };
    if (hi == 0x90 && e.bytes[2] > 0)
    {
        const int k = e.bytes[1];
        const int out = drum[ch] ? k : std::clamp (k + transpose, 0, 127);
        if (on[ch][k] != 0) sink.add ({ sample, SongBase + ch, { 0x80, (uint8_t) (on[ch][k] - 1), 0 }, 3 });
        on[ch][k] = out + 1;
        o.bytes[1] = (uint8_t) out;
    }
    else if (hi == 0x80 || hi == 0x90)
    {
        const int k = e.bytes[1];
        if (on[ch][k] == 0) return;
        o = { sample, SongBase + ch, { 0x80, (uint8_t) (on[ch][k] - 1), 0 }, 3 };
        on[ch][k] = 0;
    }
    else if (hi == 0xb0 && e.bytes[1] == 0)
        drum[ch] = e.bytes[2] == 127 || e.bytes[2] == 126 || e.bytes[2] == 120 || (ch == 9 && e.bytes[2] == 0);
    sink.add (o);
}

void SongPlayer::run (int from, int to, double sr, double speed, int transpose, EventSink& sink) noexcept
{
    if (sg == nullptr || ! isPlaying || isPaused || to <= from || sr <= 0) return;
    if (transpose != lastTranspose) { allOff (from, sink); lastTranspose = transpose; }   // niente note appese al cambio di tonalità
    double s = from;
    int guard = 0;
    while (s < to && ++guard < 100000)
    {
        const double bps = sg->tempoAt (beat) * std::max (0.1, speed) / 60.0 / sr;
        double target = next < sg->events.size() ? sg->events[next].beat : sg->length;
        for (auto& t : sg->tempos) if (t.beat > beat + 1e-9) { target = std::min (target, t.beat); break; }
        const double need = (target - beat) / bps;
        if (s + need >= to) { beat += (to - s) * bps; break; }
        s += std::max (0.0, need);
        beat = target;
        const int smp = std::clamp ((int) s, from, to - 1);
        while (next < sg->events.size() && sg->events[next].beat <= beat + 1e-9) emit (sg->events[next++], smp, transpose, sink);
        if (next >= sg->events.size() && beat >= sg->length - 1e-9)
        {
            allOff (smp, sink);
            isPlaying = false;
            reset();
            ++ends;
            return;
        }
    }
    while (syl + 1 < (int) sg->lyrics.size() && sg->lyrics[(size_t) (syl + 1)].beat <= beat + 1e-9) ++syl;
}
}
