// Bellafrate Arranger - motore dell'accompagnamento automatico (senza JUCE, nessuna allocazione nel thread audio).
#pragma once
#include "Chord.h"
#include <array>
#include <cstdint>

namespace bfa
{
struct OutEvent
{
    int sample;
    int part;            // 0..7 parti dello stile, Right, Lower
    uint8_t bytes[3];    // canale 0: chi riceve sceglie il canale della parte
    uint8_t size;
};

class EventSink
{
public:
    virtual ~EventSink() = default;
    virtual void add (const OutEvent&) noexcept = 0;
};

enum class Cmd : int
{
    StartStop, Start, Stop, SyncStart,
    Intro1, Intro2, Intro3,
    VarA, VarB, VarC, VarD,
    Fill, Break,
    Ending1, Ending2, Ending3,
    TempoTap
};

struct Settings
{
    int split = 54;                 // prima nota della mano destra (FA#3)
    int chordChannel = 0;           // 0 = accordi dal punto di split; 1-16 = accordi da quel canale MIDI (zone della tastiera)
    ChordMode chordMode = ChordMode::Fingered;
    bool memory = true;             // l'accordo resta quando si alzano le dita
    bool bassInversion = false;
    bool lowerOn = false;           // la sinistra suona anche il suo suono
    bool autoFill = true;
    int transpose = 0;
    std::array<bool, NumParts> mute {};
};

struct Status
{
    bool playing = false, syncArmed = false;
    int section = NoSec, pending = NoSec, mainVar = MainA, introArmed = NoSec;
    int bar = 0, beat = 0;
    Chord chord;
};

class Arranger
{
public:
    Arranger();

    void setStyle (const Style* s);            // dal thread audio
    const Style* style() const noexcept { return st; }
    void setSettings (const Settings& s) noexcept { set = s; }

    void command (Cmd, int sample, EventSink&) noexcept;
    void midiIn (const uint8_t* bytes, int size, int sample, EventSink&) noexcept;   // tastiera
    void run (int from, int to, double sampleRate, double bpm, EventSink&) noexcept; // avanza il tempo
    void panic (int sample, EventSink&) noexcept;
    void sendSetup (int sample, EventSink&) noexcept;   // suoni e volumi iniziali dello stile

    Status status() const noexcept;
    double tempoFromTap() const noexcept { return tapBpm; }

private:
    struct Active { int part; int out; int src; uint8_t vel; double offAt; bool on; };
    static constexpr int maxActive = 512;

    const Style* st = nullptr;
    Settings set;
    bool playing = false, syncArmed = false;
    int cur = NoSec, pending = NoSec, mainVar = MainA, introArmed = NoSec;
    bool pendingAtBar = false, stopAtBar = false;
    double secPos = 0, absBeat = 0;
    double bps = 0;          // quarti per campione nel blocco corrente
    int curSample = 0;       // campione dei comandi e delle note suonate
    int blockFrom = 0, blockTo = 1;
    double blockBeat = 0;    // absBeat all'inizio del tratto in corso

    std::array<Active, maxActive> act {};
    int nAct = 0;
    std::array<bool, 128> held {};
    std::array<int, 128> rhOut {};          // note della destra/sinistra già trasposte (per spegnerle uguali)
    std::array<int, 128> rhPart {};
    Chord chord;
    double lastTapMs = -1, tapBpm = 0, msClock = 0;

    int sampleAt (double beat) const noexcept;
    void noteOn (int part, int out, int src, uint8_t vel, double offAt, int sample, EventSink&) noexcept;
    void noteOff (int idx, int sample, EventSink&) noexcept;
    void allOff (int sample, EventSink&, bool drumsToo) noexcept;
    void startSection (int sec, double pos, int sample, EventSink&) noexcept;
    void startPlaying (int sample, EventSink&) noexcept;
    void stopPlaying (int sample, EventSink&) noexcept;
    void emitWindow (double from, double to, EventSink&) noexcept;
    void sectionEnded (EventSink&) noexcept;
    void applyPending (EventSink&) noexcept;
    void chordChanged (int sample, EventSink&) noexcept;
    void requestMain (int var, int sample, EventSink&) noexcept;
    void startFill (int sec, int returnVar, int sample, EventSink&) noexcept;
    int fallbackMain (int var) const noexcept;
    bool partSounds (int part) const noexcept;
    const PartRule& rule (int part) const noexcept;
};
}
