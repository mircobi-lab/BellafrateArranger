// Struttura del SoundFont 2 (specifica SoundFont 2.04, E-mu/Creative):
// RIFF 'sfbk' { LIST 'INFO' { ifil, isng, INAM, ... }, LIST 'sdta' { smpl [, sm24] },
//               LIST 'pdta' { phdr(38) pbag(4) pmod(10) pgen(4) inst(22) ibag(4) imod(10) igen(4) shdr(46) } }
// Ogni elenco termina con un record finale (EOP, EOI, EOS). Il generatore 41 di un preset sceglie lo strumento,
// il 53 di uno strumento sceglie il campione. Dopo ogni campione servono almeno 46 campioni a zero.

#include "Sf2Subset.h"

#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>

namespace bfa
{
namespace
{
struct Phdr { char name[20]; uint16_t prog, bank, bag; uint32_t library, genre, morph; };
struct Bag { uint16_t gen, mod; };
struct Mod { uint8_t raw[10]; };
struct Gen { uint16_t oper, amount; };
struct Inst { char name[20]; uint16_t bag; };
struct Shdr { char name[20]; uint32_t start, end, loopStart, loopEnd, rate; uint8_t pitch; int8_t corr; uint16_t link, type; };

uint16_t le16 (const uint8_t* p) { return (uint16_t) (p[0] | p[1] << 8); }
uint32_t le32 (const uint8_t* p) { return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24; }

struct Source
{
    std::string file;
    std::ifstream in;
    uint64_t smplOff = 0, smplSize = 0, sm24Off = 0, sm24Size = 0;
    std::vector<Phdr> phdr;
    std::vector<Bag> pbag, ibag;
    std::vector<Mod> pmod, imod;
    std::vector<Gen> pgen, igen;
    std::vector<Inst> inst;
    std::vector<Shdr> shdr;
    std::map<int, int> instMap, sampleMap;   // indice nel file di origine -> indice nel nuovo file

    bool open (const std::string& path, std::string& err)
    {
        file = path;
        in.open (path, std::ios::binary);
        if (! in) { err = "non riesco ad aprire " + path; return false; }
        uint8_t h[12];
        if (! in.read ((char*) h, 12) || std::memcmp (h, "RIFF", 4) != 0 || std::memcmp (h + 8, "sfbk", 4) != 0)
        { err = path + " non è un SoundFont 2"; return false; }
        const uint64_t riffEnd = 8 + (uint64_t) le32 (h + 4);
        uint64_t pos = 12;
        std::vector<uint8_t> pdta;
        while (pos + 12 <= riffEnd)
        {
            uint8_t c[12];
            in.seekg ((std::streamoff) pos);
            if (! in.read ((char*) c, 12)) break;
            const uint32_t size = le32 (c + 4);
            if (std::memcmp (c, "LIST", 4) == 0)
            {
                if (std::memcmp (c + 8, "sdta", 4) == 0)
                {
                    uint64_t q = pos + 12;
                    while (q + 8 <= pos + 8 + size)
                    {
                        uint8_t s[8];
                        in.seekg ((std::streamoff) q);
                        if (! in.read ((char*) s, 8)) break;
                        const uint32_t sz = le32 (s + 4);
                        if (std::memcmp (s, "smpl", 4) == 0) { smplOff = q + 8; smplSize = sz; }
                        if (std::memcmp (s, "sm24", 4) == 0) { sm24Off = q + 8; sm24Size = sz; }
                        q += 8 + sz + (sz & 1);
                    }
                }
                else if (std::memcmp (c + 8, "pdta", 4) == 0)
                {
                    pdta.resize (size - 4);
                    in.seekg ((std::streamoff) (pos + 12));
                    in.read ((char*) pdta.data(), (std::streamsize) pdta.size());
                }
            }
            pos += 8 + size + (size & 1);
        }
        in.clear();
        if (pdta.empty() || smplSize == 0) { err = path + ": SoundFont senza preset o senza campioni"; return false; }
        size_t p = 0;
        while (p + 8 <= pdta.size())
        {
            const uint8_t* c = pdta.data() + p;
            const uint32_t sz = le32 (c + 4);
            const uint8_t* b = c + 8;
            if (p + 8 + sz > pdta.size()) break;
            auto each = [&] (size_t rec, auto fn) { for (size_t k = 0; k + rec <= sz; k += rec) fn (b + k); };
            if (! std::memcmp (c, "phdr", 4)) each (38, [&] (const uint8_t* r) { Phdr x; std::memcpy (x.name, r, 20); x.prog = le16 (r + 20); x.bank = le16 (r + 22); x.bag = le16 (r + 24); x.library = le32 (r + 26); x.genre = le32 (r + 30); x.morph = le32 (r + 34); phdr.push_back (x); });
            else if (! std::memcmp (c, "pbag", 4)) each (4, [&] (const uint8_t* r) { pbag.push_back ({ le16 (r), le16 (r + 2) }); });
            else if (! std::memcmp (c, "pmod", 4)) each (10, [&] (const uint8_t* r) { Mod m; std::memcpy (m.raw, r, 10); pmod.push_back (m); });
            else if (! std::memcmp (c, "pgen", 4)) each (4, [&] (const uint8_t* r) { pgen.push_back ({ le16 (r), le16 (r + 2) }); });
            else if (! std::memcmp (c, "inst", 4)) each (22, [&] (const uint8_t* r) { Inst x; std::memcpy (x.name, r, 20); x.bag = le16 (r + 20); inst.push_back (x); });
            else if (! std::memcmp (c, "ibag", 4)) each (4, [&] (const uint8_t* r) { ibag.push_back ({ le16 (r), le16 (r + 2) }); });
            else if (! std::memcmp (c, "imod", 4)) each (10, [&] (const uint8_t* r) { Mod m; std::memcpy (m.raw, r, 10); imod.push_back (m); });
            else if (! std::memcmp (c, "igen", 4)) each (4, [&] (const uint8_t* r) { igen.push_back ({ le16 (r), le16 (r + 2) }); });
            else if (! std::memcmp (c, "shdr", 4)) each (46, [&] (const uint8_t* r) { Shdr x; std::memcpy (x.name, r, 20); x.start = le32 (r + 20); x.end = le32 (r + 24); x.loopStart = le32 (r + 28); x.loopEnd = le32 (r + 32); x.rate = le32 (r + 36); x.pitch = r[40]; x.corr = (int8_t) r[41]; x.link = le16 (r + 42); x.type = le16 (r + 44); shdr.push_back (x); });
            p += 8 + sz + (sz & 1);
        }
        if (phdr.size() < 2 || inst.size() < 2 || shdr.size() < 2) { err = path + ": tabelle dei preset incomplete"; return false; }
        for (auto& s : shdr)
            if ((s.type & 0x10) != 0) { err = path + " è un SoundFont compresso (SF3): per ora si copiano solo gli SF2"; return false; }
        return true;
    }
};

struct Job { Source* src; uint32_t start, len; };

struct Out
{
    std::vector<Phdr> phdr;
    std::vector<Bag> pbag, ibag;
    std::vector<Mod> pmod, imod;
    std::vector<Gen> pgen, igen;
    std::vector<Inst> inst;
    std::vector<Shdr> shdr;
    std::vector<Job> jobs;
    uint32_t cursor = 0;     // in campioni
    bool rom = false;

    int sample (Source& s, int si)
    {
        if (si < 0 || si >= (int) s.shdr.size() - 1) return 0;
        if (auto it = s.sampleMap.find (si); it != s.sampleMap.end()) return it->second;
        const Shdr& o = s.shdr[(size_t) si];
        const int idx = (int) shdr.size();
        s.sampleMap[si] = idx;
        Shdr n = o;
        if ((o.type & 0x8000) != 0) { rom = true; n.start = n.end = n.loopStart = n.loopEnd = 0; shdr.push_back (n); return idx; }
        const uint32_t len = o.end > o.start ? o.end - o.start : 0;
        n.start = cursor;
        n.end = cursor + len;
        n.loopStart = o.loopStart >= o.start ? cursor + (o.loopStart - o.start) : cursor;
        n.loopEnd = o.loopEnd >= o.start ? cursor + (o.loopEnd - o.start) : cursor;
        jobs.push_back ({ &s, o.start, len });
        cursor += len + 46;
        shdr.push_back (n);
        // campioni stereo: anche l'altro canale, e il collegamento rifatto
        if ((o.type & 0x0e) != 0 && o.link != si) shdr[(size_t) idx].link = (uint16_t) sample (s, o.link);
        else shdr[(size_t) idx].link = 0;
        return idx;
    }

    int instrument (Source& s, int ii)
    {
        if (ii < 0 || ii >= (int) s.inst.size() - 1) return 0;
        if (auto it = s.instMap.find (ii); it != s.instMap.end()) return it->second;
        const int idx = (int) inst.size();
        s.instMap[ii] = idx;
        Inst n = s.inst[(size_t) ii];
        n.bag = (uint16_t) ibag.size();
        inst.push_back (n);
        for (int b = s.inst[(size_t) ii].bag; b < s.inst[(size_t) ii + 1].bag && b + 1 < (int) s.ibag.size(); ++b)
        {
            ibag.push_back ({ (uint16_t) igen.size(), (uint16_t) imod.size() });
            for (int m = s.ibag[(size_t) b].mod; m < s.ibag[(size_t) b + 1].mod && m < (int) s.imod.size(); ++m) imod.push_back (s.imod[(size_t) m]);
            for (int g = s.ibag[(size_t) b].gen; g < s.ibag[(size_t) b + 1].gen && g < (int) s.igen.size(); ++g)
            {
                Gen x = s.igen[(size_t) g];
                if (x.oper == 53) { const size_t at = igen.size(); igen.push_back (x); igen[at].amount = (uint16_t) sample (s, x.amount); continue; }
                igen.push_back (x);
            }
        }
        return idx;
    }

    void preset (Source& s, int pi, int bank, int prog)
    {
        Phdr n = s.phdr[(size_t) pi];
        n.bank = (uint16_t) bank;
        n.prog = (uint16_t) prog;
        n.bag = (uint16_t) pbag.size();
        phdr.push_back (n);
        for (int b = s.phdr[(size_t) pi].bag; b < s.phdr[(size_t) pi + 1].bag && b + 1 < (int) s.pbag.size(); ++b)
        {
            pbag.push_back ({ (uint16_t) pgen.size(), (uint16_t) pmod.size() });
            for (int m = s.pbag[(size_t) b].mod; m < s.pbag[(size_t) b + 1].mod && m < (int) s.pmod.size(); ++m) pmod.push_back (s.pmod[(size_t) m]);
            for (int g = s.pbag[(size_t) b].gen; g < s.pbag[(size_t) b + 1].gen && g < (int) s.pgen.size(); ++g)
            {
                Gen x = s.pgen[(size_t) g];
                if (x.oper == 41) { const size_t at = pgen.size(); pgen.push_back (x); pgen[at].amount = (uint16_t) instrument (s, x.amount); continue; }
                pgen.push_back (x);
            }
        }
    }
};

struct W
{
    std::ofstream& f;
    void u16 (uint32_t x) { const uint8_t b[2] = { (uint8_t) x, (uint8_t) (x >> 8) }; f.write ((const char*) b, 2); }
    void u32 (uint32_t x) { const uint8_t b[4] = { (uint8_t) x, (uint8_t) (x >> 8), (uint8_t) (x >> 16), (uint8_t) (x >> 24) }; f.write ((const char*) b, 4); }
    void tag (const char* t) { f.write (t, 4); }
    void raw (const void* p, size_t n) { f.write ((const char*) p, (std::streamsize) n); }
    void zeros (size_t n) { static const char z[256] = {}; while (n > 0) { const size_t k = std::min (n, sizeof (z)); f.write (z, (std::streamsize) k); n -= k; } }
};

std::string zstr (const std::string& s) { std::string z = s; z.push_back ('\0'); if (z.size() & 1) z.push_back ('\0'); return z; }
}

bool listSf2Presets (const std::string& file, std::vector<Sf2PresetInfo>& out, std::string& error)
{
    Source s;
    if (! s.open (file, error)) return false;
    out.clear();
    for (size_t i = 0; i + 1 < s.phdr.size(); ++i) out.push_back ({ s.phdr[i].bank, s.phdr[i].prog, std::string (s.phdr[i].name, strnlen (s.phdr[i].name, 20)) });
    return true;
}

bool writeSf2Subset (const std::vector<Sf2Pick>& picks, const std::string& outFile, const std::string& name,
                     Sf2SubsetReport& rep, std::string& error)
{
    rep = {};
    std::map<std::string, std::unique_ptr<Source>> sources;
    Out o;
    std::set<std::pair<int, int>> taken;
    for (auto& pk : picks)
    {
        auto& src = sources[pk.file];
        if (src == nullptr)
        {
            src = std::make_unique<Source>();
            if (! src->open (pk.file, error)) return false;
        }
        const int nb = pk.newBank >= 0 ? pk.newBank : pk.bank, np = pk.newProg >= 0 ? pk.newProg : pk.prog;
        if (taken.count ({ nb, np }) != 0) continue;   // stesso numero già preso da una scelta precedente
        int found = -1;
        for (size_t i = 0; i + 1 < src->phdr.size(); ++i)
            if (src->phdr[i].bank == pk.bank && src->phdr[i].prog == pk.prog) { found = (int) i; break; }
        if (found < 0) { rep.missing.push_back (std::to_string (pk.bank) + "/" + std::to_string (pk.prog)); continue; }
        taken.insert ({ nb, np });
        o.preset (*src, found, nb, np);
    }
    if (o.phdr.empty()) { error = "nessuno dei preset scelti è nei SoundFont"; return false; }

    // record finali
    { Phdr e {}; std::strncpy (e.name, "EOP", 20); e.bag = (uint16_t) o.pbag.size(); o.phdr.push_back (e); }
    o.pbag.push_back ({ (uint16_t) o.pgen.size(), (uint16_t) o.pmod.size() });
    o.pmod.push_back (Mod {});
    o.pgen.push_back ({ 0, 0 });
    { Inst e {}; std::strncpy (e.name, "EOI", 20); e.bag = (uint16_t) o.ibag.size(); o.inst.push_back (e); }
    o.ibag.push_back ({ (uint16_t) o.igen.size(), (uint16_t) o.imod.size() });
    o.imod.push_back (Mod {});
    o.igen.push_back ({ 0, 0 });
    { Shdr e {}; std::strncpy (e.name, "EOS", 20); o.shdr.push_back (e); }
    if (o.pbag.size() > 65535 || o.pgen.size() > 65535 || o.igen.size() > 65535 || o.shdr.size() > 65535) { error = "troppi preset per un solo SoundFont"; return false; }

    bool with24 = true;
    for (auto& [f, s] : sources) with24 = with24 && s->sm24Size > 0;

    const std::string inam = zstr (name), icmt = zstr ("Creato con BellafrateArranger (MBStudio91). Solo per uso personale."), isng = zstr ("EMU8000");
    const uint32_t infoSize = 4 + (8 + 4) + (8 + (uint32_t) isng.size()) + (8 + (uint32_t) inam.size()) + (8 + (uint32_t) icmt.size());
    const uint32_t smplBytes = o.cursor * 2;
    const uint32_t sm24Bytes = with24 ? o.cursor + (o.cursor & 1) : 0;
    const uint32_t sdtaSize = 4 + 8 + smplBytes + (with24 ? 8 + sm24Bytes : 0);
    auto rec = [] (size_t n, size_t sz) { return (uint32_t) (8 + n * sz); };
    const uint32_t pdtaSize = 4 + rec (o.phdr.size(), 38) + rec (o.pbag.size(), 4) + rec (o.pmod.size(), 10) + rec (o.pgen.size(), 4)
                            + rec (o.inst.size(), 22) + rec (o.ibag.size(), 4) + rec (o.imod.size(), 10) + rec (o.igen.size(), 4) + rec (o.shdr.size(), 46);
    const uint64_t total = 4ull + 8 + infoSize + 8 + sdtaSize + 8 + pdtaSize;
    if (total > 0xffffffffull) { error = "il SoundFont verrebbe più grande di 4 GB"; return false; }

    std::ofstream f (outFile, std::ios::binary | std::ios::trunc);
    if (! f) { error = "non riesco a scrivere " + outFile; return false; }
    W w { f };
    w.tag ("RIFF"); w.u32 ((uint32_t) total); w.tag ("sfbk");
    w.tag ("LIST"); w.u32 (infoSize); w.tag ("INFO");
    w.tag ("ifil"); w.u32 (4); w.u16 (2); w.u16 (1);
    w.tag ("isng"); w.u32 ((uint32_t) isng.size()); w.raw (isng.data(), isng.size());
    w.tag ("INAM"); w.u32 ((uint32_t) inam.size()); w.raw (inam.data(), inam.size());
    w.tag ("ICMT"); w.u32 ((uint32_t) icmt.size()); w.raw (icmt.data(), icmt.size());

    w.tag ("LIST"); w.u32 (sdtaSize); w.tag ("sdta");
    w.tag ("smpl"); w.u32 (smplBytes);
    std::vector<char> buf;
    for (auto& j : o.jobs)
    {
        buf.resize ((size_t) j.len * 2);
        if (j.len > 0)
        {
            j.src->in.seekg ((std::streamoff) (j.src->smplOff + (uint64_t) j.start * 2));
            if (! j.src->in.read (buf.data(), (std::streamsize) buf.size())) { error = "campioni non leggibili in " + j.src->file; return false; }
            w.raw (buf.data(), buf.size());
        }
        w.zeros (46 * 2);
    }
    if (with24)
    {
        w.tag ("sm24"); w.u32 (sm24Bytes);
        for (auto& j : o.jobs)
        {
            buf.resize (j.len);
            if (j.len > 0)
            {
                j.src->in.seekg ((std::streamoff) (j.src->sm24Off + j.start));
                if (! j.src->in.read (buf.data(), (std::streamsize) buf.size())) { error = "byte a 24 bit non leggibili in " + j.src->file; return false; }
                w.raw (buf.data(), buf.size());
            }
            w.zeros (46);
        }
        if (o.cursor & 1) w.zeros (1);
    }

    w.tag ("LIST"); w.u32 (pdtaSize); w.tag ("pdta");
    w.tag ("phdr"); w.u32 ((uint32_t) o.phdr.size() * 38);
    for (auto& x : o.phdr) { w.raw (x.name, 20); w.u16 (x.prog); w.u16 (x.bank); w.u16 (x.bag); w.u32 (x.library); w.u32 (x.genre); w.u32 (x.morph); }
    w.tag ("pbag"); w.u32 ((uint32_t) o.pbag.size() * 4);
    for (auto& x : o.pbag) { w.u16 (x.gen); w.u16 (x.mod); }
    w.tag ("pmod"); w.u32 ((uint32_t) o.pmod.size() * 10);
    for (auto& x : o.pmod) w.raw (x.raw, 10);
    w.tag ("pgen"); w.u32 ((uint32_t) o.pgen.size() * 4);
    for (auto& x : o.pgen) { w.u16 (x.oper); w.u16 (x.amount); }
    w.tag ("inst"); w.u32 ((uint32_t) o.inst.size() * 22);
    for (auto& x : o.inst) { w.raw (x.name, 20); w.u16 (x.bag); }
    w.tag ("ibag"); w.u32 ((uint32_t) o.ibag.size() * 4);
    for (auto& x : o.ibag) { w.u16 (x.gen); w.u16 (x.mod); }
    w.tag ("imod"); w.u32 ((uint32_t) o.imod.size() * 10);
    for (auto& x : o.imod) w.raw (x.raw, 10);
    w.tag ("igen"); w.u32 ((uint32_t) o.igen.size() * 4);
    for (auto& x : o.igen) { w.u16 (x.oper); w.u16 (x.amount); }
    w.tag ("shdr"); w.u32 ((uint32_t) o.shdr.size() * 46);
    for (auto& x : o.shdr)
    {
        w.raw (x.name, 20); w.u32 (x.start); w.u32 (x.end); w.u32 (x.loopStart); w.u32 (x.loopEnd); w.u32 (x.rate);
        const uint8_t pc[2] = { x.pitch, (uint8_t) x.corr };
        w.raw (pc, 2); w.u16 (x.link); w.u16 (x.type);
    }
    f.close();
    if (! f) { error = "scrittura non riuscita: " + outFile; return false; }
    rep.presets = (int) o.phdr.size() - 1;
    rep.instruments = (int) o.inst.size() - 1;
    rep.samples = (int) o.shdr.size() - 1;
    rep.megabytes = (double) total / (1024.0 * 1024.0);
    if (o.rom) rep.missing.push_back ("campioni ROM non copiati");
    return true;
}
}
