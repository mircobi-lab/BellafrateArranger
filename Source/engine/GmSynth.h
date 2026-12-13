// Bellafrate Arranger - suoni GM/GS/XG da SoundFont con FluidSynth (LGPL 2.1).
// Ogni istanza è un sintetizzatore con il suo SoundFont: si crea fuori dal thread audio (create),
// poi nel thread audio si usano solo handle, render e panic (nessuna allocazione).
#pragma once
#include "Style.h"
#include <array>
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
    static constexpr int maxBanks = 4;
    // banks[0] è il banco principale (obbligatorio); gli altri possono essere vuoti
    static std::unique_ptr<GmSynth> create (const std::vector<std::string>& banks, double sampleRate, std::string& error);
    ~GmSynth();

    double sampleRate() const noexcept { return rate; }
    const std::string& path (int bank = 0) const noexcept { return files[(size_t) bank]; }
    bool hasBank (int bank) const noexcept { return bank >= 0 && bank < maxBanks && sfId[bank] >= 0; }
    std::string bankError (int bank) const { return bank >= 0 && bank < maxBanks ? errors[(size_t) bank] : std::string(); }

    void setBank (int part, int bank) noexcept;                       // da quale banco suona la parte
    void setSongBank (int bank) noexcept;                             // banco dei 16 canali della base MIDI

    // canale interno di ogni parte: destra 1, basso 2 ... sinistra 8, percussioni 9, batteria 10;
    // la base MIDI usa i canali 17-32, separati dall'arranger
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
    std::array<std::string, maxBanks> files, errors;
    int sfId[maxBanks] = { -1, -1, -1, -1 };
    struct Chan { int msb = 0, lsb = 0, prog = 0, bank = 0; } chan[32];
    void apply (int ch) noexcept;
    std::vector<float> tmpL, tmpR;
    static constexpr int numChannels = 32;
    bool sustain[numChannels] = {};
    bool held[numChannels][128] = {};       // tasti ancora premuti (per il pedale)
    bool pending[numChannels][128] = {};    // note da spegnere quando si alza il pedale
};
}
