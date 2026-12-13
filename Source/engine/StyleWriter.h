// Esportazione degli stili in formato Yamaha .sty (SFF1 con Ctab, oppure SFF2 con Ctb2 a tre fasce).
#pragma once

#include "Style.h"

#include <string>
#include <vector>

namespace bfa
{
enum class StyleFormat { Sff1, Sff2 };

bool writeStyle (const Style&, StyleFormat, std::vector<uint8_t>& out, std::string& error);
}
