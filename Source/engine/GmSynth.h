// Bellafrate Arranger - suoni GM/GS/XG da SoundFont con FluidSynth (LGPL 2.1).
// Ogni istanza è un sintetizzatore con il suo SoundFont: si crea fuori dal thread audio (create),
// poi nel thread audio si usano solo handle, render e panic (nessuna allocazione).
#pragma once
#include "Style.h"
#include <memory>
#include <string>
#include <vector>

struct _fluid_synth_t;
struct _fluid_hashtable_t;

namespace bfa
{
class GmSynth
{
public:
    static std::unique_ptr<GmSynth> create (const std::string& soundFontPath, double sampleRate, std::string& error);
    ~GmSynth();

    double sampleRate() const noexcept { return rate; }
    const std::string& path() const noexcept { return file; }

    // canale interno di ogni parte: destra 1, basso 2 ... sinistra 8, percussioni 9, batteria 10
    static int channelOf (int part) noexcept;

    void handle (int part, const uint8_t* bytes, int size) noexcept;
    void render (float* left, float* right, int numSamples) noexcept;   // somma nei buffer
    void panic() noexcept;
    void setMaster (float gain) noexcept;
    void program (int part, int bankMsb, int program) noexcept;          // suoni della destra e della sinistra

    static const char* gmName (int program);                              // nomi General MIDI in italiano/inglese

private:
    GmSynth() = default;
    _fluid_hashtable_t* settings = nullptr;
    _fluid_synth_t* synth = nullptr;
    double rate = 44100;
    std::string file;
    std::vector<float> tmpL, tmpR;
    bool sustain[16] = {};
    bool held[16][128] = {};       // tasti ancora premuti (per il pedale)
    bool pending[16][128] = {};    // note da spegnere quando si alza il pedale
};
}
