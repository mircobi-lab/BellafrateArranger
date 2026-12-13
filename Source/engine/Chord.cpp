#include "Chord.h"
#include <algorithm>

namespace bfa
{
namespace
{
struct TypeInfo
{
    const char* suffix;
    std::initializer_list<std::initializer_list<int>> shapes;   // intervalli che riconoscono l'accordo
    int scale[7];       // scala usata per le note dello stile (gradi I..VII)
    int chordVII;       // dove va la settima maggiore della sorgente nelle parti di accordo
};

const int majS[7]   = { 0, 2, 4, 5, 7, 9, 11 };
const TypeInfo types[NumChordTypes] = {
    { "",        { { 0, 4, 7 }, { 0, 4 }, { 0, 7 } }, { 0, 2, 4, 5, 7, 9, 11 }, 12 },   // Maj
    { "m",       { { 0, 3, 7 }, { 0, 3 } },           { 0, 2, 3, 5, 7, 9, 10 }, 12 },   // Min
    { "7",       { { 0, 4, 7, 10 }, { 0, 4, 10 } },   { 0, 2, 4, 5, 7, 9, 10 }, 10 },   // Sev
    { "7+",      { { 0, 4, 7, 11 }, { 0, 4, 11 } },   { 0, 2, 4, 5, 7, 9, 11 }, 11 },   // Maj7
    { "m7",      { { 0, 3, 7, 10 }, { 0, 3, 10 } },   { 0, 2, 3, 5, 7, 9, 10 }, 10 },   // Min7
    { "6",       { { 0, 4, 7, 9 } },                  { 0, 2, 4, 5, 7, 9, 11 }, 9 },    // Six
    { "m6",      { { 0, 3, 7, 9 } },                  { 0, 2, 3, 5, 7, 9, 10 }, 9 },    // Min6
    { "dim",     { { 0, 3, 6 } },                     { 0, 2, 3, 5, 6, 8, 9 },  12 },   // Dim
    { "dim7",    { { 0, 3, 6, 9 } },                  { 0, 2, 3, 5, 6, 8, 9 },  9 },    // Dim7
    { "m7(b5)",  { { 0, 3, 6, 10 } },                 { 0, 1, 3, 5, 6, 8, 10 }, 10 },   // Min7b5
    { "aug",     { { 0, 4, 8 } },                     { 0, 2, 4, 5, 8, 9, 11 }, 12 },   // Aug
    { "sus4",    { { 0, 5, 7 } },                     { 0, 2, 5, 5, 7, 9, 10 }, 12 },   // Sus4
    { "sus2",    { { 0, 2, 7 } },                     { 0, 2, 2, 5, 7, 9, 10 }, 12 },   // Sus2
    { "7sus4",   { { 0, 5, 7, 10 }, { 0, 5, 10 } },   { 0, 2, 5, 5, 7, 9, 10 }, 10 },   // Sev_Sus4
    { "add9",    { { 0, 2, 4, 7 } },                  { 0, 2, 4, 5, 7, 9, 11 }, 12 },   // Add9
    { "m(add9)", { { 0, 2, 3, 7 } },                  { 0, 2, 3, 5, 7, 9, 10 }, 12 },   // MinAdd9
    { "m7+",     { { 0, 3, 7, 11 } },                 { 0, 2, 3, 5, 7, 9, 11 }, 11 },   // MinMaj7
    { "9",       { { 0, 2, 4, 7, 10 }, { 0, 2, 4, 10 } }, { 0, 2, 4, 5, 7, 9, 10 }, 10 }, // Nine
    { "m9",      { { 0, 2, 3, 7, 10 }, { 0, 2, 3, 10 } }, { 0, 2, 3, 5, 7, 9, 10 }, 10 }, // Min9
    { "7+(9)",   { { 0, 2, 4, 7, 11 }, { 0, 2, 4, 11 } }, { 0, 2, 4, 5, 7, 9, 11 }, 11 }, // Maj9
};

int mod12 (int v) { return ((v % 12) + 12) % 12; }

int maskOf (std::initializer_list<int> iv)
{
    int m = 0;
    for (int i : iv) m |= 1 << i;
    return m;
}

bool isMinorFamily (int t) { return t == Min || t == Min7 || t == Min6 || t == MinAdd9 || t == MinMaj7 || t == Min9; }

// accordo sorgente Yamaha (codice 0-34) -> nostro tipo
int fromYamahaType (int code)
{
    static const int map[35] = { Maj, Six, Maj7, Maj7, Add9, Maj9, Six, Aug, Min, Min6, Min7, Min7b5, MinAdd9, Min9, Min7,
                                 MinMaj7, MinMaj7, Dim, Dim7, Sev, Sev_Sus4, Sev, Nine, Sev, Sev, Sev, Sev, Sev, Maj7, Sev,
                                 Maj, Maj, Sus4, Sus2, Maj };
    return code >= 0 && code < 35 ? map[code] : Maj7;
}

// scala della sorgente: sette gradi tutti diversi, per riconoscere il grado di ogni nota
const int* sourceScale (int type)
{
    static const int dor[7] = { 0, 2, 3, 5, 7, 9, 10 }, mix[7] = { 0, 2, 4, 5, 7, 9, 10 }, dim[7] = { 0, 2, 3, 5, 6, 8, 9 },
                     loc[7] = { 0, 1, 3, 5, 6, 8, 10 }, aug[7] = { 0, 2, 4, 5, 8, 9, 11 }, mm[7] = { 0, 2, 3, 5, 7, 9, 11 };
    switch (type)
    {
        case Min: case Min7: case Min6: case MinAdd9: case Min9: return dor;
        case Sev: case Sev_Sus4: case Nine: case Sus4: case Sus2: return mix;
        case Dim: case Dim7: return dim;
        case Min7b5: return loc;
        case Aug: return aug;
        case MinMaj7: return mm;
        default: return majS;
    }
}

int fitLimits (int p, const PartRule& r)
{
    if (r.lo <= r.hi && r.hi - r.lo >= 11)
    {
        while (p < r.lo) p += 12;
        while (p > r.hi) p -= 12;
    }
    return std::clamp (p, 0, 127);
}

int rootShift (const PartRule& r, const Chord& c)
{
    int up = mod12 (c.root - r.srcRoot);
    return c.root > r.highKey ? up - 12 : up;
}
}

const char* noteName (int pc)
{
    static const char* n[12] = { "DO", "DO#", "RE", "MIb", "MI", "FA", "FA#", "SOL", "LAb", "LA", "SIb", "SI" };
    return n[mod12 (pc)];
}

std::string chordName (const Chord& c)
{
    if (! c.valid) return "--";
    std::string s = noteName (c.root);
    const char* suf = types[c.type].suffix;
    if (*suf) { s += " "; s += suf; }
    if (c.bass >= 0 && c.bass != c.root) { s += "/"; s += noteName (c.bass); }
    return s;
}

Chord recognise (const bool* held, ChordMode mode)
{
    Chord c;
    int lowest = -1, highest = -1, mask = 0, count = 0;
    for (int n = 0; n < 128; ++n)
        if (held[n])
        {
            if (lowest < 0) lowest = n;
            highest = n;
            const int bit = 1 << (n % 12);
            if (! (mask & bit)) { mask |= bit; ++count; }
        }
    if (count == 0) return c;

    if (mode == ChordMode::Single)
    {
        // fondamentale = tasto più acuto; nero a sinistra = minore, bianco = settima, tutti e due = minore settima
        bool black = false, white = false;
        for (int n = 0; n < highest; ++n)
            if (held[n])
            {
                const int pc = n % 12;
                const bool isBlack = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                (isBlack ? black : white) = true;
            }
        c.root = highest % 12;
        c.type = black && white ? Min7 : black ? Min : white ? Sev : Maj;
        c.valid = true;
        return c;
    }

    if (count == 1) { c.root = lowest % 12; c.type = Maj; c.valid = true; return c; }

    // prima la nota più bassa come fondamentale, poi le altre: C6 e Am7 si distinguono dal basso
    int order[12], n = 0;
    order[n++] = lowest % 12;
    for (int pc = 0; pc < 12; ++pc)
        if ((mask & (1 << pc)) && pc != lowest % 12) order[n++] = pc;

    for (int k = 0; k < n; ++k)
    {
        const int r = order[k];
        int rel = 0;
        for (int pc = 0; pc < 12; ++pc)
            if (mask & (1 << pc)) rel |= 1 << mod12 (pc - r);
        for (int t = 0; t < NumChordTypes; ++t)
            for (auto& shape : types[t].shapes)
                if (maskOf (shape) == rel)
                {
                    c.root = r; c.type = t; c.valid = true;
                    c.bass = (lowest % 12 != r) ? lowest % 12 : -1;
                    return c;
                }
    }
    return c;   // non riconosciuto: chi chiama tiene l'accordo precedente
}

int yamahaCode (const Chord& c)
{
    if (! c.valid) return 34;
    static const int code[NumChordTypes] = { 0, 8, 19, 2, 10, 1, 9, 17, 18, 11, 7, 32, 33, 20, 4, 12, 15, 22, 13, 5 };
    return code[c.type];
}

int transformNote (int src, const PartRule& r, const Chord& c, bool bassInversion)
{
    if (r.drum || ! c.valid) return src;
    const int i = mod12 (src - r.srcRoot);
    const int base = src - i;
    const int tgtType = c.type;

    int t = i;
    if (r.ntt != Ntt::Bypass)
    {
        const int* S = sourceScale (fromYamahaType (r.srcType));
        int T[8];
        for (int d = 0; d < 7; ++d) T[d] = types[tgtType].scale[d];
        T[7] = 12;
        if (isMinorFamily (tgtType))
        {
            if (r.ntt == Ntt::MelodicMinor) { T[5] = 9; T[6] = 11; }
            if (r.ntt == Ntt::HarmonicMinor) { T[5] = 8; T[6] = 11; }
            if (r.ntt == Ntt::NaturalMinor) { T[5] = 8; T[6] = 10; }
        }
        int d = -1;
        for (int k = 0; k < 7; ++k) if (S[k] == i) d = k;
        if (d >= 0)
        {
            t = T[d];
            if (r.ntt == Ntt::Chord && d == 6) t = types[tgtType].chordVII;
            if (r.ntt == Ntt::Bass && bassInversion && d == 0 && c.bass >= 0)
            {
                t = mod12 (c.bass - c.root);
                if (t > 6) t -= 12;
            }
        }
        else if (i == 10 && S[6] == 11)
        {
            t = T[6] == 11 ? 10 : T[6];          // settima minore "blue" su sorgente maggiore
        }
        else
        {
            int k = 0;                           // nota cromatica: avvicinamento al grado sopra
            while (k < 7 && S[k] < i) ++k;
            const int sAbove = k < 7 ? S[k] : 12;
            t = T[k] - (sAbove - i);
        }
    }

    int out;
    if (r.ntr == Ntr::RootFixed || r.ntr == Ntr::Guitar)
    {
        out = base + mod12 (c.root - r.srcRoot) + t;
        while (out - src > 6) out -= 12;
        while (src - out > 6) out += 12;
    }
    else
    {
        out = base + rootShift (r, c) + t;
    }
    return fitLimits (out, r);
}

int rootNear (int src, const PartRule& r, const Chord& c)
{
    if (r.drum || ! c.valid) return src;
    int pc = c.root;
    if (r.ntt == Ntt::Bass && c.bass >= 0) pc = c.bass;
    int out = src - mod12 (src) + pc;
    while (out - src > 6) out -= 12;
    while (src - out > 6) out += 12;
    return fitLimits (out, r);
}
}
