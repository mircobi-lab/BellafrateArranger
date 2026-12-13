// Lettore di basi audio (WAV, MP3, AIFF, FLAC): velocità e tonalità con Rubber Band in tempo reale.
// Il file arriva già decodificato in memoria (AudioClip); il thread audio non alloca.
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace RubberBand { class RubberBandStretcher; }

namespace bfa
{

struct AudioClip
{
    std::string name;
    std::vector<float> left, right;   // stessa lunghezza; mono = due canali uguali
    double sampleRate = 44100;
    size_t frames() const noexcept { return left.size(); }
    double seconds() const noexcept { return sampleRate > 0 ? (double) frames() / sampleRate : 0; }
};

class AudioPlayer
{
public:
    AudioPlayer();
    ~AudioPlayer();

    // thread dei messaggi, prima di suonare
    void prepare (double hostRate, int maxBlock);

    // thread audio
    void setClip (const AudioClip*) noexcept;               // ferma il brano in corso
    const AudioClip* clip() const noexcept { return cl; }
    void play() noexcept;
    void stop() noexcept;
    void pause() noexcept;                                    // premuto di nuovo riprende
    void toggle() noexcept { if (isPlaying) stop(); else play(); }
    void rewind() noexcept;
    // somma la base in out (non sovrascrive); speed 0.5-1.5, transpose in semitoni
    void run (float* outL, float* outR, int n, double speed, int transpose, float gain) noexcept;

    bool playing() const noexcept { return isPlaying; }
    bool paused() const noexcept { return isPaused; }
    double position() const noexcept { return cl != nullptr ? clipPos / cl->sampleRate : 0; }   // secondi del brano
    double length() const noexcept { return cl != nullptr ? cl->seconds() : 0; }
    int endings() const noexcept { return ends; }
    bool stretching() const noexcept { return usedStretch; }   // Rubber Band usato da quando è partito

private:
    std::unique_ptr<RubberBand::RubberBandStretcher> rb;
    const AudioClip* cl = nullptr;
    double hostRate = 44100;
    int chunk = 1024;
    std::vector<float> inL, inR, outBufL, outBufR;
    bool isPlaying = false, isPaused = false, stretch = false, usedStretch = false;
    size_t srcPos = 0;        // prossimo campione da dare a Rubber Band (o da copiare)
    double clipPos = 0;       // posizione ascoltata, in campioni del brano
    int toDrop = 0;           // ritardo iniziale di Rubber Band da scartare
    int ends = 0;
    double lastRatio = 1, lastPitch = 1;
    float lastGain = -1;

    void startStretch (double ratio, double pitch) noexcept;
    void finish() noexcept;
};

}
