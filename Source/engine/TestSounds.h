// Bellafrate Arranger - suoni interni di prova (fase 1): batteria sintetica e strumenti semplici,
// per sentire subito gli stili senza altri strumenti. Nella fase 2 arriva il motore SoundFont GM/XG.
#pragma once
#include "Style.h"
#include <array>
#include <cstdint>

namespace bfa
{
class TestSounds
{
public:
    void prepare (double sampleRate);
    void handle (int part, const uint8_t* bytes, int size) noexcept;
    void render (float* left, float* right, int numSamples) noexcept;   // somma nei buffer
    void panic() noexcept;
    void setPartGain (int part, float g) noexcept { gain[(size_t) part] = g; }
    void setMaster (float g) noexcept { master = g; }

private:
    enum class Kind : uint8_t { Drum, Bass, EPiano, Pluck, Pad, Lead, Flute, Organ };
    struct Voice
    {
        bool active = false, released = false;
        int part = 0, note = 0;
        Kind kind = Kind::Lead;
        float vel = 0, freq = 0, t = 0;
        float ph1 = 0, ph2 = 0, ph3 = 0;
        float env = 0, relLevel = 0, relT = 0;
        float lp1 = 0, lp2 = 0, hp = 0, prevIn = 0;
        float coef = 0.1f;
        uint32_t seed = 1, age = 0;
    };
    static constexpr int maxVoices = 64;
    std::array<Voice, maxVoices> voices;
    double sr = 44100;
    uint32_t clock = 0;
    std::array<float, NumOutParts> gain {}, chanVol {}, expr {}, pan {};
    std::array<bool, NumOutParts> sustain {};
    std::array<float, NumOutParts> bend {};
    float master = 0.55f;

    Kind kindFor (int part) const noexcept;
    void noteOn (int part, int note, int vel) noexcept;
    void noteOff (int part, int note) noexcept;
    float drum (Voice&) noexcept;
    float tone (Voice&) noexcept;
};
}
