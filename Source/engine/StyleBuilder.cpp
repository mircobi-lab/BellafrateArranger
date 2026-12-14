#include "StyleBuilder.h"
#include "Song.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <deque>
#include <map>
#include <sstream>

namespace bfa
{
namespace
{
std::vector<std::string> words (const std::string& fileName)
{
    std::string s = fileName;
    if (auto dot = s.find_last_of ('.'); dot != std::string::npos) s = s.substr (0, dot);
    for (auto& c : s) c = (char) (std::isalnum ((unsigned char) c) ? std::tolower ((unsigned char) c) : ' ');
    // "acc1" e "acc 1" sono la stessa cosa: lettere e cifre separate
    std::string t;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (i > 0 && std::isalpha ((unsigned char) s[i - 1]) && std::isdigit ((unsigned char) s[i])) t += ' ';
        t += s[i];
    }
    std::vector<std::string> w;
    std::istringstream in (t);
    for (std::string x; in >> x;) w.push_back (x);
    return w;
}

int letterOrDigit (const std::string& w, int count)
{
    if (w.size() == 1 && w[0] >= 'a' && w[0] < 'a' + count) return w[0] - 'a';
    if (w.size() == 1 && w[0] >= '1' && w[0] < '1' + count) return w[0] - '1';
    if (w.size() == 2 && w[0] == w[1] && w[0] >= 'a' && w[0] < 'a' + count) return w[0] - 'a';   // "Fill In AA"
    return -1;
}

// canali Yamaha (da 0): 8 percussioni, 9 batteria, 10 basso, 11-12 accordi, 13 pad, 14-15 frasi
int partOfChannel (int ch)
{
    static const int p[8] = { Perc, Drum, Bass, Acc1, Acc2, Pad, Phr1, Phr2 };
    return ch >= 8 && ch <= 15 ? p[ch - 8] : -1;
}

int destChannel (int part)
{
    static const int ch[NumParts] = { 8, 9, 10, 11, 12, 13, 14, 15 };
    return ch[part];
}

bool setupCtrl (uint8_t status, uint8_t d1)
{
    return status == 0xc0 || (status == 0xb0 && (d1 == 0 || d1 == 32 || d1 == 7 || d1 == 10 || d1 == 91 || d1 == 93));
}
}

bool clipTarget (const std::string& fileName, int& section, int& part)
{
    section = -1;
    part = -1;
    const auto w = words (fileName);
    for (size_t i = 0; i < w.size(); ++i)
    {
        const std::string& a = w[i];
        const std::string b = i + 1 < w.size() ? w[i + 1] : std::string();
        const std::string c = i + 2 < w.size() ? w[i + 2] : std::string();
        if (section < 0)
        {
            if (a == "intro") { const int k = letterOrDigit (b, 3); section = Intro1 + std::max (0, k); continue; }
            if (a == "main" || a == "variante" || a == "var" || a == "variation")
            { const int k = letterOrDigit (b, 4); if (k >= 0) { section = MainA + k; continue; } }
            if (a == "break" || (a == "fill" && b == "in" && c == "ba")) { section = Break; continue; }
            if (a == "fill")
            {
                const int k = letterOrDigit (b == "in" ? c : b, 4);
                if (k >= 0) { section = FillA + k; continue; }
            }
            if (a == "ending" || a == "finale" || a == "fine")
            { const int k = letterOrDigit (b, 3); section = Ending1 + std::max (0, k); continue; }
        }
        if (part < 0)
        {
            if (a == "batteria" || a == "drum" || a == "drums" || (a == "rhythm" && b == "1")) part = Drum;
            else if (a == "perc" || a == "percussioni" || a == "percussion" || (a == "rhythm" && b == "2")) part = Perc;
            else if (a == "basso" || a == "bass") part = Bass;
            else if (a == "pad") part = Pad;
            else if ((a == "acc" || a == "accordi" || a == "chord" || a == "chords") && (b == "1" || b == "2")) part = b == "1" ? Acc1 : Acc2;
            else if ((a == "frase" || a == "phrase") && (b == "1" || b == "2")) part = b == "1" ? Phr1 : Phr2;
        }
    }
    return section >= 0;
}

bool buildStyle (const std::vector<StyleClip>& clips, const std::string& name, Style& st, std::vector<std::string>& log, std::string& error)
{
    st = Style();
    st.name = name;
    st.format = "CLIP";
    bool haveTiming = false;
    struct Pending { int sec; double length; std::map<int, Track> parts; };
    std::map<int, Pending> secs;

    // Main A per primo: dà tempo e tempo in chiave a tutto lo stile
    std::vector<const StyleClip*> order;
    for (auto& c : clips) order.push_back (&c);
    std::stable_sort (order.begin(), order.end(), [] (const StyleClip* a, const StyleClip* b)
    {
        int sa, pa, sb, pb;
        clipTarget (a->fileName, sa, pa);
        clipTarget (b->fileName, sb, pb);
        return (sa == MainA) > (sb == MainA);
    });

    for (const auto* c : order)
    {
        int sec, part;
        if (! clipTarget (c->fileName, sec, part)) { log.push_back (c->fileName + ": nome senza sezione, saltato"); continue; }
        Song sg;
        std::string err;
        if (! loadSong (c->data.data(), c->data.size(), c->fileName, false, sg, err)) { log.push_back (c->fileName + ": " + err); continue; }
        if (! haveTiming)
        {
            st.tempo = sg.tempos.empty() ? 120.0 : sg.tempos.front().bpm;
            st.sigNum = sg.sigNum;
            st.sigDen = sg.sigDen;
            haveTiming = true;
        }
        const double bpb = st.beatsPerBar();
        auto& pend = secs[sec];
        pend.sec = sec;
        // durata: battute intere che contengono la clip
        double end = sg.length;
        for (auto& e : sg.events) end = std::max (end, e.beat);
        pend.length = std::max (pend.length, std::max (1.0, std::ceil (end / bpb - 1e-6)) * bpb);

        // (canale, nota) -> note accese in attesa dello spegnimento: la stessa nota può ripartire prima di spegnersi
        std::map<std::pair<int, int>, std::deque<std::pair<double, uint8_t>>> open;
        int ignored = 0, notes = 0;
        for (auto& e : sg.events)
        {
            const int hi = e.bytes[0] & 0xf0, ch = e.bytes[0] & 15;
            const int p = part >= 0 ? part : partOfChannel (ch);
            if (p < 0) { ignored += hi == 0x90; continue; }
            auto& tr = pend.parts[p];
            if (hi == 0x90 && e.bytes[2] > 0) { open[{ ch, e.bytes[1] }].push_back ({ e.beat, e.bytes[2] }); continue; }
            if (hi == 0x80 || (hi == 0x90 && e.bytes[2] == 0))
            {
                auto it = open.find ({ ch, e.bytes[1] });
                if (it == open.end() || it->second.empty()) continue;
                const auto on = it->second.front();
                it->second.pop_front();
                tr.notes.push_back ({ on.first, std::max (1.0 / 480, e.beat - on.first), e.bytes[1], on.second });
                ++notes;
                continue;
            }
            if (hi == 0xb0 || hi == 0xc0 || hi == 0xe0)
            {
                const uint8_t d2 = e.size >= 3 ? e.bytes[2] : 0;
                // i suoni all'inizio della prima clip di ogni parte diventano il setup dello stile
                if (e.beat < 0.01 && setupCtrl ((uint8_t) hi, e.bytes[1]))
                {
                    auto& su = st.setup[(size_t) p];
                    if (std::none_of (su.begin(), su.end(), [&] (const Ctrl& x) { return x.status == hi && (hi == 0xc0 || x.d1 == e.bytes[1]); }))
                        su.push_back ({ 0.0, (uint8_t) hi, e.bytes[1], d2 });
                    continue;
                }
                tr.ctrls.push_back ({ e.beat, (uint8_t) hi, e.bytes[1], d2 });
            }
        }
        for (auto& [k, q] : open)   // note mai spente: fino alla fine della sezione
            for (auto& v : q)
            {
                const int p = part >= 0 ? part : partOfChannel (k.first);
                if (p >= 0) { pend.parts[p].notes.push_back ({ v.first, std::max (1.0 / 480, pend.length - v.first), (uint8_t) k.second, v.second }); ++notes; }
            }
        log.push_back (c->fileName + ": " + std::string (secName (sec)) + (part >= 0 ? std::string (", ") + partName (part) : std::string())
                       + ", " + std::to_string (notes) + " note" + (ignored > 0 ? ", " + std::to_string (ignored) + " note su canali fuori da 9-16 saltate" : std::string()));
    }

    for (auto& [sec, pend] : secs)
    {
        auto& s = st.secs[(size_t) sec];
        s.length = pend.length;
        for (auto& [part, tr] : pend.parts)
        {
            if (tr.notes.empty() && tr.ctrls.empty()) continue;
            std::sort (tr.notes.begin(), tr.notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
            std::sort (tr.ctrls.begin(), tr.ctrls.end(), [] (const Ctrl& a, const Ctrl& b) { return a.beat < b.beat; });
            Source so;
            so.part = part;
            so.channel = destChannel (part);
            const PartRule r = defaultPartRule (part, sec);
            so.zone[0] = so.zone[1] = so.zone[2] = r;
            so.lowT = 0;
            so.highT = 127;
            so.track = std::move (tr);
            s.sources.push_back (std::move (so));
        }
        s.present = ! s.sources.empty();
    }
    if (! st.secs[(size_t) MainA].present) { error = "manca Main A (un file che si chiami per esempio \"Main A.mid\")"; return false; }
    return true;
}
}
