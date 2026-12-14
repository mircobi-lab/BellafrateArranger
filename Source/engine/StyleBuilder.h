// Stile costruito da clip MIDI separate: un file per sezione (tutte le parti, canali Yamaha 9-16)
// oppure un file per sezione e parte ("Main A - Basso.mid"). Le clip vanno scritte su DO 7+.
#pragma once

#include "Style.h"

#include <string>
#include <vector>

namespace bfa
{
struct StyleClip
{
    std::string fileName;            // solo il nome: dice sezione e, se c'è, parte
    std::vector<uint8_t> data;       // file MIDI
};

// sezione e parte dal nome del file; parte -1 = file con tutte le parti
bool clipTarget (const std::string& fileName, int& section, int& part);

bool buildStyle (const std::vector<StyleClip>& clips, const std::string& name, Style& out,
                 std::vector<std::string>& log, std::string& error);
}
