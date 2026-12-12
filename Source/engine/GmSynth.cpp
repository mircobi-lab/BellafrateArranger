#include "GmSynth.h"
#include <fluidsynth.h>
#include <algorithm>
#include <cstring>

namespace bfa
{
namespace
{
constexpr int blockMax = 4096;
}

int GmSynth::channelOf (int part) noexcept
{
    static const int map[NumOutParts] = { 8, 9, 1, 2, 3, 4, 5, 6, 0, 7 };
    return part >= 0 && part < NumOutParts ? map[part] : 0;
}

std::unique_ptr<GmSynth> GmSynth::create (const std::string& path, double sr, std::string& error)
{
    std::unique_ptr<GmSynth> g (new GmSynth());
    fluid_set_log_function (FLUID_PANIC, nullptr, nullptr);
    fluid_set_log_function (FLUID_ERR, nullptr, nullptr);
    fluid_set_log_function (FLUID_WARN, nullptr, nullptr);
    fluid_set_log_function (FLUID_INFO, nullptr, nullptr);
    fluid_set_log_function (FLUID_DBG, nullptr, nullptr);
    auto* s = new_fluid_settings();
    if (s == nullptr) { error = "FluidSynth non si avvia"; return nullptr; }
    g->settings = (_fluid_hashtable_t*) s;
    fluid_settings_setnum (s, "synth.sample-rate", sr);
    fluid_settings_setint (s, "synth.polyphony", 256);
    fluid_settings_setint (s, "synth.cpu-cores", 1);
    fluid_settings_setint (s, "synth.threadsafe-api", 0);      // tutto dal thread audio
    fluid_settings_setint (s, "synth.reverb.active", 1);
    fluid_settings_setint (s, "synth.chorus.active", 1);
    fluid_settings_setstr (s, "synth.midi-bank-select", "xg");  // stili Yamaha: MSB 127 = batteria, LSB = variante
    fluid_settings_setnum (s, "synth.gain", 0.5);
    auto* syn = new_fluid_synth (s);
    if (syn == nullptr) { error = "FluidSynth non crea il sintetizzatore"; return nullptr; }
    g->synth = (_fluid_synth_t*) syn;
    if (fluid_synth_sfload (syn, path.c_str(), 1) == FLUID_FAILED) { error = "SoundFont non valido o non leggibile"; return nullptr; }
    fluid_synth_set_channel_type (syn, 8, CHANNEL_TYPE_DRUM);
    fluid_synth_set_channel_type (syn, 9, CHANNEL_TYPE_DRUM);
    for (int ch = 0; ch < 16; ++ch) fluid_synth_program_reset (syn);
    // suoni di partenza: pianoforte a destra, archi a sinistra, poi li cambia lo stile
    fluid_synth_program_change (syn, 0, 0);
    fluid_synth_program_change (syn, 7, 48);
    fluid_synth_bank_select (syn, 8, 128); fluid_synth_program_change (syn, 8, 0);
    fluid_synth_bank_select (syn, 9, 128); fluid_synth_program_change (syn, 9, 0);
    g->rate = sr;
    g->file = path;
    g->tmpL.assign (blockMax, 0.f);
    g->tmpR.assign (blockMax, 0.f);
    return g;
}

GmSynth::~GmSynth()
{
    if (synth != nullptr) delete_fluid_synth ((fluid_synth_t*) synth);
    if (settings != nullptr) delete_fluid_settings ((fluid_settings_t*) settings);
}

void GmSynth::setMaster (float gain) noexcept
{
    fluid_synth_set_gain ((fluid_synth_t*) synth, std::clamp (gain, 0.f, 2.f));
}

void GmSynth::program (int part, int msb, int prog) noexcept
{
    auto* syn = (fluid_synth_t*) synth;
    const int ch = channelOf (part);
    fluid_synth_cc (syn, ch, 0, msb);
    fluid_synth_cc (syn, ch, 32, 0);
    fluid_synth_program_change (syn, ch, prog);
}

void GmSynth::handle (int part, const uint8_t* b, int size) noexcept
{
    if (size < 1) return;
    auto* syn = (fluid_synth_t*) synth;
    const int ch = channelOf (part);
    const int hi = b[0] & 0xf0;
    const int d1 = size > 1 ? b[1] & 127 : 0, d2 = size > 2 ? b[2] & 127 : 0;
    switch (hi)
    {
        case 0x90:
            if (d2 > 0)
            {
                if (pending[ch][d1]) { fluid_synth_noteoff (syn, ch, d1); pending[ch][d1] = false; }
                held[ch][d1] = true;
                fluid_synth_noteon (syn, ch, d1, d2);
                break;
            }
            [[fallthrough]];
        case 0x80:
            held[ch][d1] = false;
            if (sustain[ch]) pending[ch][d1] = true;
            else fluid_synth_noteoff (syn, ch, d1);
            break;
        case 0xb0:
            if (d1 == 64)        // pedale gestito qui: FluidSynth lo applica alle voci, noi alle note dello stile e della mano
            {
                sustain[ch] = d2 >= 64;
                if (! sustain[ch])
                    for (int n = 0; n < 128; ++n)
                        if (pending[ch][n]) { fluid_synth_noteoff (syn, ch, n); pending[ch][n] = false; }
                break;
            }
            if (d1 == 120 || d1 == 123) { fluid_synth_all_sounds_off (syn, ch); break; }
            fluid_synth_cc (syn, ch, d1, d2);
            break;
        case 0xc0: fluid_synth_program_change (syn, ch, d1); break;
        case 0xe0: fluid_synth_pitch_bend (syn, ch, d1 | d2 << 7); break;
        case 0xd0: fluid_synth_channel_pressure (syn, ch, d1); break;
        default: break;
    }
}

void GmSynth::render (float* L, float* R, int n) noexcept
{
    auto* syn = (fluid_synth_t*) synth;
    while (n > 0)
    {
        const int k = std::min (n, blockMax);
        fluid_synth_write_float (syn, k, tmpL.data(), 0, 1, tmpR.data(), 0, 1);
        for (int i = 0; i < k; ++i) { L[i] += tmpL[(size_t) i]; R[i] += tmpR[(size_t) i]; }
        L += k; R += k; n -= k;
    }
}

void GmSynth::panic() noexcept
{
    auto* syn = (fluid_synth_t*) synth;
    for (int ch = 0; ch < 16; ++ch)
    {
        fluid_synth_all_sounds_off (syn, ch);
        fluid_synth_pitch_bend (syn, ch, 8192);
        sustain[ch] = false;
    }
    std::memset (held, 0, sizeof (held));
    std::memset (pending, 0, sizeof (pending));
}

const char* GmSynth::gmName (int p)
{
    static const char* names[128] = {
        "Pianoforte a coda", "Pianoforte brillante", "Pianoforte elettrico a coda", "Honky-tonk", "Piano elettrico 1", "Piano elettrico 2", "Clavicembalo", "Clavinet",
        "Celesta", "Glockenspiel", "Carillon", "Vibrafono", "Marimba", "Xilofono", "Campane tubolari", "Dulcimer",
        "Organo drawbar", "Organo a percussione", "Organo rock", "Organo da chiesa", "Organo ad ance", "Fisarmonica", "Armonica", "Bandoneon",
        "Chitarra nylon", "Chitarra acciaio", "Chitarra jazz", "Chitarra elettrica pulita", "Chitarra muted", "Chitarra overdrive", "Chitarra distorta", "Armonici di chitarra",
        "Contrabbasso", "Basso elettrico dita", "Basso elettrico plettro", "Basso fretless", "Basso slap 1", "Basso slap 2", "Basso synth 1", "Basso synth 2",
        "Violino", "Viola", "Violoncello", "Contrabbasso ad arco", "Archi tremolo", "Archi pizzicato", "Arpa", "Timpani",
        "Archi", "Archi lenti", "Archi synth 1", "Archi synth 2", "Coro aah", "Voce ooh", "Voce synth", "Orchestra hit",
        "Tromba", "Trombone", "Tuba", "Tromba sordina", "Corno", "Sezione fiati", "Fiati synth 1", "Fiati synth 2",
        "Sax soprano", "Sax contralto", "Sax tenore", "Sax baritono", "Oboe", "Corno inglese", "Fagotto", "Clarinetto",
        "Ottavino", "Flauto", "Flauto dolce", "Flauto di Pan", "Bottiglia", "Shakuhachi", "Fischio", "Ocarina",
        "Lead quadra", "Lead dente di sega", "Lead calliope", "Lead chiff", "Lead charang", "Lead voce", "Lead quinte", "Lead basso e solista",
        "Pad new age", "Pad caldo", "Pad polysynth", "Pad coro", "Pad bowed", "Pad metallico", "Pad halo", "Pad sweep",
        "FX pioggia", "FX colonna sonora", "FX cristallo", "FX atmosfera", "FX brillante", "FX goblin", "FX eco", "FX sci-fi",
        "Sitar", "Banjo", "Shamisen", "Koto", "Kalimba", "Cornamusa", "Fiddle", "Shanai",
        "Campanella", "Agogo", "Steel drum", "Woodblock", "Taiko", "Tom melodico", "Batteria synth", "Piatto rovesciato",
        "Rumore di corde", "Respiro", "Mare", "Uccellini", "Telefono", "Elicottero", "Applausi", "Sparo" };
    return p >= 0 && p < 128 ? names[p] : "";
}
}
