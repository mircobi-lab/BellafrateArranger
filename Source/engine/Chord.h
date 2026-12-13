// Bellafrate Arranger - accordi: riconoscimento dalla mano sinistra e trasposizione delle note dello stile.
#pragma once
#include "Style.h"
#include <string>

namespace bfa
{
enum ChordType : int
{
    Maj, Min, Sev, Maj7, Min7, Six, Min6, Dim, Dim7, Min7b5, Aug,
    Sus4, Sus2, Sev_Sus4, Add9, MinAdd9, MinMaj7, Nine, Min9, Maj9,
    NumChordTypes
};

struct Chord
{
    int root = 0;          // 0 = DO ... 11 = SI
    int type = Maj;
    int bass = -1;         // nota più bassa suonata, se diversa dalla fondamentale (accordi rivoltati)
    bool valid = false;
    bool operator== (const Chord& o) const { return valid == o.valid && root == o.root && type == o.type && bass == o.bass; }
    bool operator!= (const Chord& o) const { return ! (*this == o); }
};

enum class ChordMode { Fingered = 0, Single = 1 };

// held: 128 tasti premuti nella zona accordi (già trasposti)
Chord recognise (const bool* held, ChordMode mode);

// Nome all'italiana: "DO", "LA m7", "SIb 7+", "SOL/SI"
std::string chordName (const Chord&);
const char* noteName (int pitchClass);              // DO, DO#, RE, MIb ...

// Trasforma una nota dello stile (scritta sull'accordo sorgente) per l'accordo suonato.
// Restituisce -1 se la nota va tolta.
int transformNote (int srcPitch, const PartRule&, const Chord&, bool bassInversion);

// Codice Yamaha del tipo di accordo (0-33), 34 se non c'è accordo: serve per il chord mute degli stili
int yamahaCode (const Chord&);

// Nota fondamentale dell'accordo vicina a srcPitch (per i retrigger "to root")
int rootNear (int srcPitch, const PartRule&, const Chord&);
}
