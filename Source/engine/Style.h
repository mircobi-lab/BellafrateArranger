// Bellafrate Arranger - dati di uno stile (senza JUCE: lo usano anche i test).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bfa
{
// Le otto parti dell'accompagnamento, nello stesso ordine dei canali 9-16 degli stili Yamaha
enum Part : int { Perc = 0, Drum, Bass, Acc1, Acc2, Pad, Phr1, Phr2, NumParts };
// Uscite in più per le mani: destra (melodia) e sinistra (lower)
enum { Right = NumParts, Lower, NumOutParts };

enum Sec : int
{
    Intro1, Intro2, Intro3,
    MainA, MainB, MainC, MainD,
    FillA, FillB, FillC, FillD,
    Break,
    Ending1, Ending2, Ending3,
    NumSecs,
    NoSec = -1
};

const char* partName (int part);     // "BATTERIA", "BASSO", ...
const char* secName (int sec);       // "INTRO 1", "ARRANGER A", ...
inline bool isIntro (int s)  { return s >= Intro1 && s <= Intro3; }
inline bool isMain (int s)   { return s >= MainA && s <= MainD; }
inline bool isFill (int s)   { return s >= FillA && s <= FillD; }
inline bool isEnding (int s) { return s >= Ending1 && s <= Ending3; }

// Regole di trasposizione, con gli stessi valori del CASM Yamaha (Ctab)
enum class Ntr : uint8_t { RootTrans = 0, RootFixed = 1, Guitar = 2, Bypass = 3 };
enum class Ntt : uint8_t { Bypass = 0, Melody = 1, Chord = 2, Bass = 3, MelodicMinor = 4, HarmonicMinor = 5, NaturalMinor = 6 };
enum class Rtr : uint8_t { Stop = 0, PitchShift = 1, PitchShiftRoot = 2, Retrigger = 3, RetriggerRoot = 4, NoteGenerator = 5 };

struct PartRule
{
    bool drum = false;          // niente trasposizione (batteria e percussioni)
    Ntr ntr = Ntr::RootTrans;
    Ntt ntt = Ntt::Melody;
    int highKey = 5;            // tonalità più alta trasposta in su (0 = DO ... 11 = SI); oltre si scende di un'ottava
    int lo = 0, hi = 127;       // limiti delle note
    Rtr rtr = Rtr::Retrigger;
    int srcRoot = 0;            // accordo sorgente: DO 7+ salvo diversa indicazione
    int srcType = 2;            // codice accordo Yamaha (2 = Maj7)
};

struct Note { double beat, len; uint8_t pitch, vel; };
struct Ctrl { double beat; uint8_t status, d1, d2; };   // status senza canale: 0xB0, 0xC0, 0xE0

struct Track
{
    std::vector<Note> notes;    // ordinate per beat
    std::vector<Ctrl> ctrls;
};

// Un canale sorgente dello stile: suona su una parte, solo con certi accordi, con regole che possono
// cambiare in tre fasce di note (come la tabella Ctb2 degli stili SFF2).
struct Source
{
    int part = 0;
    int channel = -1;                 // canale MIDI sorgente (0-15); -1 nel formato MBStudio91
    PartRule zone[3];                 // fasce basse, medie, alte
    int lowT = 0, highT = 127;        // soglie delle fasce (note sorgente)
    uint64_t chordMask = ~0ull;       // bit k acceso = suona con l'accordo Yamaha di codice k (34 = nessun accordo)
    uint16_t rootMask = 0xfff;        // bit k acceso = suona con la fondamentale k (0 = DO). Da verificare sugli stili veri
    Track track;

    const PartRule& ruleFor (int pitch) const noexcept
    {
        if (lowT > 0 && pitch <= lowT) return zone[0];
        if (pitch > highT) return zone[2];
        return zone[1];
    }
    bool isDrum() const noexcept { return zone[1].drum; }
};

struct Section
{
    bool present = false;
    double length = 0;                // in quarti
    std::vector<Source> sources;
    int notes() const { int n = 0; for (auto& s : sources) n += (int) s.track.notes.size(); return n; }
};

struct Style
{
    std::string name;
    std::string format;         // "MBSTUDIO91", "SFF1", "SFF2"
    double tempo = 120;
    int sigNum = 4, sigDen = 4;
    double beatsPerBar() const { return sigNum * 4.0 / sigDen; }
    std::array<std::vector<Ctrl>, NumParts> setup;   // suoni e controlli iniziali di ogni parte
    std::array<Section, NumSecs> secs;
    std::vector<std::string> warnings;

    bool has (int s) const { return s >= 0 && s < NumSecs && secs[(size_t) s].present; }
    int firstMain() const;
};

// Legge un file MIDI (formato MBStudio91) o uno stile Yamaha .sty/.prs/.sst (SFF1 e SFF2).
// Restituisce false con il motivo in "error".
bool loadStyle (const uint8_t* data, size_t size, const std::string& name, Style& out, std::string& error);

// tutte le voci che lo stile chiede: quelle iniziali e i cambi di programma dentro le sezioni
struct StyleVoice { int part, msb, lsb, prog; bool operator== (const StyleVoice& o) const { return part == o.part && msb == o.msb && lsb == o.lsb && prog == o.prog; } };
std::vector<StyleVoice> collectVoices (const Style&);

// regole predefinite di una parte in una sezione (quelle degli stili MBStudio91 senza CASM)
PartRule defaultPartRule (int part, int sec);
}
