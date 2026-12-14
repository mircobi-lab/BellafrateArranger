// SoundFont personalizzato: copia in un nuovo .sf2 solo i preset scelti, con i loro strumenti e campioni,
// anche da SoundFont diversi. I campioni si leggono dal file uno alla volta: un SoundFont da 500 MB
// non passa mai tutto in memoria.
#pragma once

#include <string>
#include <vector>

namespace bfa
{
struct Sf2Pick
{
    std::string file;      // SoundFont di origine (.sf2, non compresso)
    int bank = 0, prog = 0;
    int newBank = -1, newProg = -1;   // -1 = stesso numero
};

struct Sf2SubsetReport
{
    int presets = 0, instruments = 0, samples = 0;
    double megabytes = 0;
    std::vector<std::string> missing;    // preset chiesti e non trovati
};

bool writeSf2Subset (const std::vector<Sf2Pick>& picks, const std::string& outFile, const std::string& name,
                     Sf2SubsetReport& report, std::string& error);

// Esportazione in SFZ: cartella con un .sfz per preset e i campioni in WAV (samples/).
// Generatori tradotti: zone di tasti e velocity, intonazione (centro, transpose, tune, keytrack), loop,
// volume e pan, inviluppo del volume, filtro passa basso, esclusione (group/off_by), offset dei campioni.
// Restano fuori LFO, inviluppo di modulazione e modulatori: il suono è vicino, non identico.
bool writeSfz (const std::vector<Sf2Pick>& picks, const std::string& outDir, Sf2SubsetReport& report, std::string& error);

// elenco dei preset di un .sf2 senza caricare i campioni (per i test)
struct Sf2PresetInfo { int bank, prog; std::string name; };
bool listSf2Presets (const std::string& file, std::vector<Sf2PresetInfo>& out, std::string& error);
}
