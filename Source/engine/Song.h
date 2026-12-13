// Bellafrate Arranger - basi MIDI e karaoke (.mid, .kar): lettura e riproduzione (senza JUCE).
#pragma once
#include "Arranger.h"
#include <atomic>
#include <string>
#include <vector>

namespace bfa
{
// Le 16 tracce della base escono come parti SongBase + canale (0-15)
enum { SongBase = 16 };

struct SongEvent { double beat; uint8_t bytes[3]; uint8_t size; };
struct Syllable { double beat; std::string text; bool newLine; bool newPara; };
struct TempoPoint { double beat; double bpm; };

struct Song
{
    std::string name, title;
    std::vector<SongEvent> events;        // ordinati per beat
    std::vector<Syllable> lyrics;
    std::vector<TempoPoint> tempos;       // almeno uno
    int sigNum = 4, sigDen = 4;
    double length = 0;                    // in quarti
    double beatsPerBar() const { return sigNum * 4.0 / sigDen; }
    double tempoAt (double beat) const;
};

bool loadSong (const uint8_t* data, size_t size, const std::string& name, bool karaoke, Song& out, std::string& error);

enum class SongCmd : int { PlayStop = 100, Pause = 101, Stop = 102, Rewind = 103 };

class SongPlayer
{
public:
    void setSong (const Song* s, int sample, EventSink&) noexcept;     // dal thread audio
    const Song* song() const noexcept { return sg; }
    void command (SongCmd, int sample, EventSink&) noexcept;
    void run (int from, int to, double sampleRate, double speed, int transpose, EventSink&) noexcept;
    void allOff (int sample, EventSink&) noexcept;

    bool playing() const noexcept { return isPlaying; }
    bool paused() const noexcept { return isPaused; }
    double position() const noexcept { return beat; }
    int syllable() const noexcept { return syl; }              // ultima sillaba cantata, -1 prima della prima
    double bpm() const noexcept { return sg != nullptr ? sg->tempoAt (beat) : 0; }
    int endings() const noexcept { return ends; }              // quante volte una base è arrivata in fondo da sola

private:
    int ends = 0;
    const Song* sg = nullptr;
    bool isPlaying = false, isPaused = false;
    double beat = 0;
    size_t next = 0;
    int syl = -1;
    int lastTranspose = 0;
    int on[16][128] {};             // nota suonata + 1 (0 = spenta)
    bool drum[16] {};
    void reset() noexcept;
    void emit (const SongEvent&, int sample, int transpose, EventSink&) noexcept;
};
}
