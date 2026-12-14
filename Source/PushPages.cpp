// Il Push 2 usato per intero, sul modello di MBStudio91 Consolle:
// tasti sopra il display = pagine, rotativi con il loro nome sul display, tasti sotto il display e
// colonna a destra sempre uguali, tasti con il nome stampato usati per quello che dicono.
// Numeri dei controlli: Ableton push-interface (doc/Push2-map.json), gli stessi di Consolle.

#include "ControlSurface.h"
#include "PluginProcessor.h"
#include "push2/Push2Display.h"
#include "push2/Push2Protocol.h"
#include "MBStudioLookAndFeel.h"

#include <cmath>

namespace ui = mbstudio::ui;
using bfa::Cmd;
using bfa::partParam;

namespace
{
// tavolozza: 0 nero, 122 bianco, 124 grigio scuro, 125 blu, 126 verde, 127 rosso (documentati);
// 1-6 riscritti come in Consolle: blu tenue, verde tenue, bianco tenue, ambra, ambra tenue, rosso tenue
constexpr int black = 0, white = 122, greyDark = 124, blue = 125, green = 126, red = 127;
constexpr int dimBlue = 1, dimGreen = 2, dimWhite = 3, amber = 4, dimAmber = 5, dimRed = 6;
constexpr int wDim = 16, wOn = 127;
const juce::Colour paletteRgb[7] = { {}, juce::Colour (0, 22, 80), juce::Colour (0, 60, 12), juce::Colour (34, 34, 34),
                                     juce::Colour (255, 110, 0), juce::Colour (70, 26, 0), juce::Colour (80, 0, 0) };

// tasti a colori (gli altri hanno il LED bianco)
bool rgbButton (int cc)
{
    return (cc >= 20 && cc <= 27) || (cc >= 102 && cc <= 109) || (cc >= 36 && cc <= 43) || cc == 60 || cc == 61 || cc == 29 || cc == 89 || cc == 86 || cc == 85;
}

const int allButtons[] = { 3, 9, 118, 119, 60, 61, 29, 35, 117, 116, 88, 87, 90, 89, 86, 85,
                           102, 103, 104, 105, 106, 107, 108, 109, 20, 21, 22, 23, 24, 25, 26, 27,
                           43, 42, 41, 40, 39, 38, 37, 36, 30, 59, 52, 53, 110, 112, 111, 113, 28,
                           46, 47, 44, 45, 56, 57, 58, 31, 50, 51, 55, 54, 62, 63, 49, 48 };

// le parti nell'ordine del mixer: batteria, percussioni, basso, accordi 1-2, pad, frasi 1-2
const int partOf[8] = { bfa::Drum, bfa::Perc, bfa::Bass, bfa::Acc1, bfa::Acc2, bfa::Pad, bfa::Phr1, bfa::Phr2 };
const char* partShort[8] = { "BATT.", "PERC", "BASSO", "ACC 1", "ACC 2", "PAD", "FRASE 1", "FRASE 2" };

// rotativi di ogni pagina: id del parametro (con %d = parte della colonna) e nome sul display
struct EncDef { const char* id; const char* label; };
const EncDef encPages[7][8] = {
    { { "tempo", "TEMPO" }, { "transpose", "TONO" }, { "split", "SPLIT" }, { "master", "VOLUME" },
      { "songvol", "VOL. BASE" }, { "songspeed", "VELOCITÀ BASE" }, { "rightvoice", "DESTRA" }, { "lowervoice", "SINISTRA" } },
    { { "vol_%d", nullptr }, { "vol_%d", nullptr }, { "vol_%d", nullptr }, { "vol_%d", nullptr },
      { "vol_%d", nullptr }, { "vol_%d", nullptr }, { "vol_%d", nullptr }, { "vol_%d", nullptr } },
    { { "voice_%d", nullptr }, { "voice_%d", nullptr }, { "voice_%d", nullptr }, { "voice_%d", nullptr },
      { "voice_%d", nullptr }, { "voice_%d", nullptr }, { "voice_%d", nullptr }, { "voice_%d", nullptr } },
    { { "songspeed", "VELOCITÀ" }, { "songvol", "VOLUME" }, { "transpose", "TONO" }, { "songbank", "BANCO" },
      { "songdest", "USCITA" }, { "master", "VOLUME GEN." }, { "tempo", "TEMPO STILE" }, { nullptr, nullptr } },
    { { "tempo", "TEMPO" }, { "transpose", "TONO" }, { "master", "VOLUME" }, { "split", "SPLIT" },
      { "rightvoice", "DESTRA" }, { "lowervoice", "SINISTRA" }, { nullptr, nullptr }, { nullptr, nullptr } },
    { { "tempo", "TEMPO" }, { "transpose", "TONO" }, { "master", "VOLUME" }, { "split", "SPLIT" },
      { nullptr, nullptr }, { nullptr, nullptr }, { nullptr, nullptr }, { nullptr, nullptr } },
    { { "split", "SPLIT" }, { "chordch", "ACCORDI DA" }, { "chordmode", "RICONOSCIMENTO" }, { "memory", "MEMORIA" },
      { "bassinv", "BASSO RIVOLT." }, { "lower", "SINISTRA SUONA" }, { "autofill", "AUTO FILL" }, { "transpose", "TONO" } },
};
// con Shift i rotativi di MIXER e SUONI cambiano canale MIDI e banco SoundFont della parte
const char* shiftMixer = "ch_%d";
const char* shiftSounds = "bank_%d";

juce::String paramId (const char* pattern, int col)
{
    juce::String s (pattern);
    return s.contains ("%d") ? partParam (s.upToFirstOccurrenceOf ("_", false, false).toRawUTF8(), partOf[col]) : s;
}

juce::String U (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

const char* pageNames[8] = { "ARRANGER", "MIXER", "SUONI", "BASI", "REGISTRAZ.", "STILI", "ACCORDI", "AIUTO" };
}

const char* ControlSurface::pushPageName (int i) { return i >= 0 && i < 8 ? pageNames[i] : ""; }

//==============================================================================
void ControlSurface::flash (const juce::String& t)
{
    flashText = t;
    flashUntil = juce::Time::getMillisecondCounterHiRes() / 1000.0 + 1.8;
}

void ControlSurface::writeStandardPalette()
{
    for (int i = 1; i <= 6; ++i)
    {
        const auto& c = paletteRgb[i];
        sendSysEx (push2::setPaletteEntry (i, c.getRed(), c.getGreen(), c.getBlue(), i == dimWhite ? 24 : 0));
    }
    sendSysEx (push2::reapplyPalette());
    paletteSet = true;
    sent.clear();
}

void ControlSurface::suspendPush()
{
    // tasto User: il Push torna ad Ableton Live, le porte restano aperte; il prossimo User lo riprende
    for (int n = 36; n < 100; ++n) send (juce::MidiMessage::noteOn (1, n, (juce::uint8) 0));
    for (int cc : allButtons) send (juce::MidiMessage::controllerEvent (1, cc, 0));
    restorePalette();
    sendPushMode (false);
    if (display != nullptr) display->setResetOnClose (true);
    display.reset();
    suspended = true;
    intro = false;
    sent.clear();
    log ("Push restituito ad Ableton Live (tasto User)");
}

void ControlSurface::resumePush()
{
    suspended = false;
    sendPushMode (true);
    if (display == nullptr && juce::SystemStats::getEnvironmentVariable ("BFA_NO_PUSH_DISPLAY", {}).isEmpty())
        display = std::make_unique<Push2Display>();
    log ("Push ripreso (tasto User)");
    startIntro();
}

//==============================================================================
void ControlSurface::pushHandle (const juce::MidiMessage& m)
{
    if (m.isController())
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if (cc >= push2::trackEncoderCC && cc < push2::trackEncoderCC + 8) { pushEncoder (cc - push2::trackEncoderCC, push2::encoderDelta (v)); return; }
        if (cc == push2::tempoEncoderCC) { pushEncoder (8, push2::encoderDelta (v)); return; }
        if (cc == push2::swingEncoderCC) { pushEncoder (9, push2::encoderDelta (v)); return; }
        if (cc == push2::masterEncoderCC) { pushEncoder (10, push2::encoderDelta (v)); return; }
        pushButton (cc, v > 0);
        return;
    }
    if (m.isNoteOn())
        if (auto pos = push2::padPosition (m.getNoteNumber())) pushPad (pos->first, pos->second);
}

void ControlSurface::pushButton (int cc, bool down)
{
    // modificatori: contano finché sono tenuti
    if (cc == 49) { shift = down; return; }
    if (cc == 48) { select = down; return; }
    if (cc == 118) { deleteHeld = down; return; }
    if (! down) return;
    if (cc == 59) { suspended ? resumePush() : suspendPush(); return; }
    if (suspended) return;

    auto toggle = [this] (const char* id, const char* label)
    {
        if (auto* p = proc.params.getParameter (id))
        {
            p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f);
            flash (U (label) + (p->getValue() > 0.5f ? " ON" : " OFF"));
        }
    };
    auto cycle = [this] (const char* id, const char* label)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.params.getParameter (id)))
        {
            const int n = p->choices.size();
            *p = (p->getIndex() + 1) % n;
            flash (U (label) + ": " + ui::upper (p->getCurrentChoiceName()));
        }
    };
    auto nudge = [this] (const char* id, int steps, const char* label)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.params.getParameter (id)))
        {
            p->setValueNotifyingHost (p->convertTo0to1 (p->convertFrom0to1 (p->getValue()) + (float) steps));
            flash (U (label) + " " + p->getCurrentValueAsText());
        }
    };
    auto reg = [this] (int i)
    {
        if (deleteHeld) { proc.clearRegistration (i); flash ("REGISTRAZIONE " + juce::String (i + 1) + " CANCELLATA"); return; }
        if (storeArmed || storeHeld) { proc.storeRegistration (i); storeArmed = false; flash ("MEMORIZZATA LA REGISTRAZIONE " + juce::String (i + 1)); return; }
        if (! proc.registration (i).used) { flash ("REGISTRAZIONE " + juce::String (i + 1) + " VUOTA: DUPLICATE E POI IL NUMERO"); return; }
        proc.recallRegistration (i);
        flash ("REGISTRAZIONE " + juce::String (i + 1) + ": " + ui::upper (proc.registration (i).name));
    };

    if (cc >= 102 && cc <= 109) { page = cc - 102; listOffset = 0; return; }
    if (cc >= 36 && cc <= 43) { reg (43 - cc); return; }
    switch (cc)
    {
        // sotto il display: sempre uguali
        case 20: proc.sendCommand (Cmd::VarA); break;
        case 21: proc.sendCommand (Cmd::VarB); break;
        case 22: proc.sendCommand (Cmd::VarC); break;
        case 23: proc.sendCommand (Cmd::VarD); break;
        case 24: proc.sendCommand (Cmd::Fill); break;
        case 25: proc.sendCommand (Cmd::Break); break;
        case 26: proc.sendCommand (Cmd::SyncStart); break;
        case 27: proc.sendCommand (Cmd::StartStop); break;
        // trasporto
        case 85: proc.sendCommand (Cmd::StartStop); break;                                   // Play
        case 86: proc.sendCommand (Cmd::SyncStart); break;                                   // Record
        case 29:                                                                              // Stop Clip
            if (shift) { proc.requestPanic(); flash ("PANIC"); }
            else { proc.sendCommand (Cmd::Stop); proc.sendSongCommand (bfa::SongCmd::Stop); flash ("FERMO"); }
            break;
        case 3: proc.sendCommand (Cmd::TempoTap); break;                                     // Tap Tempo
        case 9: toggle ("autofill", "AUTO FILL"); break;                                     // Metronome
        case 88: storeArmed = ! storeArmed; flash (storeArmed ? "MEMORIZZA: PREMI UNA REGISTRAZIONE" : "MEMORIZZA ANNULLATO"); break;   // Duplicate
        case 87: proc.sendCommand (Cmd::Intro1); break;                                      // New
        case 90: toggle ("midiout", "USCITA MIDI"); break;                                   // Fixed Length
        case 89: toggle ("tempolock", "TEMPO LOCK"); break;                                  // Automate
        case 117: proc.sendCommand (Cmd::Ending1); break;                                    // Double Loop
        case 116: proc.sendCommand (Cmd::Ending2); break;                                    // Quantize
        case 119: proc.sendCommand (Cmd::Intro2); break;                                     // Undo
        case 35: toggle ("synchost", "TEMPO DAW"); break;                                    // Convert
        case 60: toggle ("mute_1", "MUTE BATTERIA"); break;                                  // Mute
        case 61: toggle ("mute_2", "MUTE BASSO"); break;                                     // Solo
        case 57: toggle ("bassinv", "BASSO RIVOLTATO"); break;                               // Accent
        case 58: cycle ("chordmode", "RICONOSCIMENTO"); break;                               // Scale
        case 56: toggle ("memory", "MEMORIA"); break;                                        // Repeat
        case 31: toggle ("lower", "SINISTRA SUONA"); break;                                  // Layout
        case 30: toggle ("internal", "SUONI INTERNI"); break;                                // Setup
        case 55: nudge ("transpose", shift ? 12 : 1, "TONO"); break;                         // Octave Up
        case 54: nudge ("transpose", shift ? -12 : -1, "TONO"); break;                       // Octave Down
        case 46: case 47:                                                                     // Up / Down
        {
            const int d = cc == 47 ? 1 : -1;
            if (shift) { listOffset = juce::jmax (0, listOffset + d * 8); break; }
            const int n = proc.numStyles();
            if (n > 0)
            {
                proc.selectStyle ((proc.currentStyle() + d + n) % n);
                flash ("STILE: " + ui::upper (proc.styleEntryName (proc.currentStyle())));
            }
            break;
        }
        case 44: proc.playlistStep (-1); flash ("BASE PRECEDENTE"); break;                  // Left
        case 45: proc.playlistStep (1); flash ("BASE SUCCESSIVA"); break;                    // Right
        case 62: proc.stepRegBank (-1); flash ("BANCO " + ui::upper (proc.regBankName())); break;   // Page <
        case 63: proc.stepRegBank (1); flash ("BANCO " + ui::upper (proc.regBankName())); break;    // Page >
        case 52: proc.sendSongCommand (bfa::SongCmd::PlayStop); break;                        // Add Device
        case 53: proc.sendSongCommand (bfa::SongCmd::Pause); break;                           // Add Track
        // tasti con il nome di una pagina
        case 50: page = 0; break;    // Note
        case 112: page = 1; break;   // Mix
        case 110: page = 2; break;   // Device
        case 113: page = 3; break;   // Clip
        case 51: page = 4; break;    // Session
        case 111: page = 5; break;   // Browse
        case 28: page = 6; break;    // Master
        default: break;
    }
}

void ControlSurface::pushPad (int row, int col)
{
    if (suspended) return;
    auto param = [this] (const juce::String& id) { return proc.params.getParameter (id); };
    auto toggleId = [&] (const juce::String& id, const juce::String& label)
    {
        if (auto* p = param (id)) { p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f); flash (label + (p->getValue() > 0.5f ? " ON" : " OFF")); }
    };
    // riga in basso: la base, in tutte le pagine tranne le liste
    if (row == 7 && page != 3 && page != 4 && page != 5)
    {
        switch (col)
        {
            case 0: proc.playlistStep (-1); break;
            case 1: proc.sendSongCommand (bfa::SongCmd::PlayStop); break;
            case 2: proc.sendSongCommand (bfa::SongCmd::Pause); break;
            case 3: proc.playlistStep (1); break;
            case 7: proc.sendSongCommand (bfa::SongCmd::Stop); break;
            default: break;
        }
        return;
    }
    switch (page)
    {
        case 0:   // ARRANGER
        {
            static const Cmd r0[8] = { Cmd::Intro1, Cmd::Intro2, Cmd::Intro3, Cmd::Stop, Cmd::Stop, Cmd::Ending1, Cmd::Ending2, Cmd::Ending3 };
            static const Cmd r1[8] = { Cmd::VarA, Cmd::VarB, Cmd::VarC, Cmd::VarD, Cmd::Fill, Cmd::Break, Cmd::TempoTap, Cmd::SyncStart };
            static const char* r2[8] = { "autofill", "memory", "bassinv", "lower", "internal", "midiout", "tempolock", "synchost" };
            static const char* r2n[8] = { "AUTO FILL", "MEMORIA", "BASSO RIVOLTATO", "SINISTRA SUONA", "SUONI INTERNI", "USCITA MIDI", "TEMPO LOCK", "TEMPO DAW" };
            if (row == 0 && (col < 3 || col > 4)) proc.sendCommand (r0[col]);
            else if (row == 1) proc.sendCommand (r1[col]);
            else if (row == 2) toggleId (r2[col], r2n[col]);
            else if (row == 3)
            {
                auto* tr = dynamic_cast<juce::RangedAudioParameter*> (param ("transpose"));
                auto* tp = dynamic_cast<juce::RangedAudioParameter*> (param ("tempo"));
                auto add = [&] (juce::RangedAudioParameter* p, float d, bool reset)
                {
                    if (p == nullptr) return;
                    p->setValueNotifyingHost (reset ? p->getDefaultValue() : p->convertTo0to1 (p->convertFrom0to1 (p->getValue()) + d));
                    flash (U (p == tr ? "TONO " : "TEMPO ") + p->getCurrentValueAsText());
                };
                if (col == 0) add (tr, -1, false); else if (col == 1) add (tr, 1, false); else if (col == 2) add (tr, 0, true);
                else if (col == 3) add (tp, -1, false); else if (col == 4) add (tp, 1, false);
                else if (col == 5)
                {
                    // tempo dello stile: lo stile si risceglie, e con lui torna il suo tempo
                    proc.selectStyle (proc.currentStyle());
                    flash ("TEMPO DELLO STILE");
                }
                else if (col == 7) { proc.requestPanic(); flash ("PANIC"); }
            }
            else if (row == 4) toggleId (partParam ("mute", partOf[col]), juce::String ("MUTE ") + partShort[col]);
            break;
        }
        case 1:   // MIXER: mute, uscita, banchi SoundFont 1-4 per parte
        {
            const int part = partOf[col];
            if (row == 0) toggleId (partParam ("mute", part), juce::String ("MUTE ") + partShort[col]);
            else if (row == 1)
            {
                if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (param (partParam ("dest", part))))
                { *p = (p->getIndex() + 1) % p->choices.size(); flash (juce::String (partShort[col]) + ": " + ui::upper (p->getCurrentChoiceName())); }
            }
            else if (row >= 2 && row <= 5)
            {
                if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (param (partParam ("bank", part))))
                { *p = row - 2; flash (juce::String (partShort[col]) + ": BANCO " + juce::String (row - 1)); }
            }
            break;
        }
        case 2:   // SUONI: riga 1 torna al suono dello stile, righe 2-7 suoni frequenti
        {
            const int part = partOf[col];
            auto* p = dynamic_cast<juce::AudioParameterChoice*> (param (partParam ("voice", part)));
            if (p == nullptr) break;
            if (row == 0) { *p = 0; flash (juce::String (partShort[col]) + ": DALLO STILE"); }
            else
            {
                // per le parti melodiche le righe scorrono le famiglie General MIDI (8 strumenti l'una)
                const bool drums = part == bfa::Drum || part == bfa::Perc;
                const int choice = drums ? juce::jmin (p->choices.size() - 1, row) : juce::jmin (p->choices.size() - 1, 1 + (row - 1) * 16 + listOffset);
                *p = choice;
                flash (juce::String (partShort[col]) + ": " + ui::upper (p->getCurrentChoiceName()));
            }
            break;
        }
        case 3:   // BASI: la playlist (8 per riga); Shift + Su/Giù scorre
        {
            if (row == 7)
            {
                if (col == 0) proc.playlistStep (-1); else if (col == 1) proc.sendSongCommand (bfa::SongCmd::PlayStop);
                else if (col == 2) proc.sendSongCommand (bfa::SongCmd::Pause); else if (col == 3) proc.playlistStep (1);
                else if (col == 5) toggleId ("autonext", "AUTO");
                else if (col == 7) proc.sendSongCommand (bfa::SongCmd::Stop);
                break;
            }
            const int i = listOffset + row * 8 + col;
            if (i < proc.playlist().size())
            {
                proc.playlistSelect (i, true);
                flash ("BASE " + juce::String (i + 1) + ": " + ui::upper (juce::File (proc.playlist()[i]).getFileNameWithoutExtension()));
            }
            break;
        }
        case 4:   // REGISTRAZIONI: riga 1 le 8 del banco, righe 2-8 i banchi salvati
        {
            if (row == 0)
            {
                if (deleteHeld) proc.clearRegistration (col);
                else if (storeArmed || storeHeld) { proc.storeRegistration (col); storeArmed = false; flash ("MEMORIZZATA LA REGISTRAZIONE " + juce::String (col + 1)); }
                else if (proc.registration (col).used) { proc.recallRegistration (col); flash ("REGISTRAZIONE " + juce::String (col + 1) + ": " + ui::upper (proc.registration (col).name)); }
                break;
            }
            const auto files = proc.regBankFiles();
            const int i = listOffset + (row - 1) * 8 + col;
            if (i < files.size()) { proc.loadRegBank (files[i]); flash ("BANCO " + ui::upper (files[i].getFileNameWithoutExtension())); }
            break;
        }
        case 5:   // STILI: 64 per volta, Shift + Su/Giù scorre
        {
            const int i = listOffset + row * 8 + col;
            if (i < proc.numStyles()) { proc.selectStyle (i); flash ("STILE: " + ui::upper (proc.styleEntryName (i))); }
            break;
        }
        case 6:   // ACCORDI
        {
            static const char* r0[8] = { "memory", "bassinv", "lower", "autofill", "internal", "midiout", "tempolock", "synchost" };
            static const char* r0n[8] = { "MEMORIA", "BASSO RIVOLTATO", "SINISTRA SUONA", "AUTO FILL", "SUONI INTERNI", "USCITA MIDI", "TEMPO LOCK", "TEMPO DAW" };
            if (row == 0) toggleId (r0[col], r0n[col]);
            else if (row == 1 && col < 2)
            {
                if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (param ("chordmode"))) { *p = juce::jmin (col, p->choices.size() - 1); flash ("RICONOSCIMENTO: " + ui::upper (p->getCurrentChoiceName())); }
            }
            else if (row >= 2 && row <= 3)
            {
                // ACCORDI DA: split oppure canale 1-15 (righe 3-4)
                if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (param ("chordch")))
                { *p = juce::jmin ((row - 2) * 8 + col, p->choices.size() - 1); flash ("ACCORDI DA: " + ui::upper (p->getCurrentChoiceName())); }
            }
            break;
        }
        default: break;
    }
}

void ControlSurface::pushEncoder (int index, int delta)
{
    if (suspended || delta == 0) return;
    juce::String id;
    if (index == 8) id = "tempo";
    else if (index == 9) id = "transpose";
    else if (index == 10) id = shift ? "songvol" : "master";
    else if (page < 7)
    {
        const char* pat = encPages[page][index].id;
        if (page == 1 && shift) pat = shiftMixer;
        if (page == 2 && shift) pat = shiftSounds;
        if (pat == nullptr) return;
        id = paramId (pat, index);
    }
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.params.getParameter (id));
    if (p == nullptr) return;
    const auto& r = p->getNormalisableRange();
    const bool stepped = dynamic_cast<juce::AudioParameterChoice*> (p) != nullptr || dynamic_cast<juce::AudioParameterBool*> (p) != nullptr
                         || dynamic_cast<juce::AudioParameterInt*> (p) != nullptr || r.interval >= 1.f;
    const bool fine = select || (shift && index != 10);
    auto& acc = encAccum[(size_t) juce::jlimit (0, 15, index)];
    if (stepped)
    {
        // un passo ogni 3 scatti (ogni 6 se piano): i rotativi del Push mandano molti scatti per giro
        acc += delta;
        const double per = fine ? 6.0 : 3.0;
        const int steps = (int) (acc / per);
        if (steps == 0) return;
        acc -= steps * per;
        const float step = r.interval >= 1.f ? r.interval : 1.f;
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, p->convertFrom0to1 (p->getValue()) + (float) steps * step)));
    }
    else
    {
        // continui: un giro intero (circa 210 scatti) copre tutta la corsa; piano = un quinto
        const float span = r.end - r.start;
        const float d = (float) delta * span / (fine ? 1000.f : 200.f);
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, p->convertFrom0to1 (p->getValue()) + d)));
    }
}

//==============================================================================
void ControlSurface::pushLeds (bool force)
{
    if (suspended) return;
    if (! force && --fullRefresh <= 0) { fullRefresh = 150; force = true; }   // ogni 5 s tutto da capo, come Consolle
    auto& s = proc.shown;
    const bool playing = s.playing.load(), blinkOn = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    const int sec = s.section.load(), pend = s.pending.load(), mainVar = s.mainVar.load();
    auto pv = [this] (const juce::String& id) { auto* p = proc.params.getRawParameterValue (id); return p != nullptr ? p->load() : 0.f; };
    auto dim = [this] (int c) { return paletteSet ? c : greyDark; };
    auto secCol = [&] (int which, bool intro)
    {
        if (sec == which && playing) return green;
        if (pend == which) return blinkOn ? amber : dim (dimAmber);
        return dim (intro ? dimBlue : dimAmber);
    };
    auto set = [this, force] (int key, int value)
    {
        auto it = sent.find (key);
        if (! force && it != sent.end() && it->second == value) return;
        sent[key] = value;
        if (key >= 1000) send (juce::MidiMessage::controllerEvent (1, key - 1000, value));
        else send (juce::MidiMessage::noteOn (1, key, (juce::uint8) value));
    };
    const bool songOn = s.songPlaying.load(), songPaused = s.songPaused.load();
    auto baseRow = [&] (int col)
    {
        switch (col)
        {
            case 0: case 3: return dim (dimWhite);
            case 1: return songOn && ! songPaused ? green : dim (dimGreen);
            case 2: return songPaused ? (blinkOn ? amber : dim (dimAmber)) : dim (dimAmber);
            case 7: return dim (dimRed);
            default: return black;
        }
    };

    for (int row = 0; row < 8; ++row)
        for (int col = 0; col < 8; ++col)
        {
            int v = black;
            const int part = partOf[col];
            if (row == 7 && page != 3 && page != 4 && page != 5) v = baseRow (col);
            else switch (page)
            {
                case 0:
                    if (row == 0)
                    {
                        static const int secs[8] = { bfa::Intro1, bfa::Intro2, bfa::Intro3, -1, -1, bfa::Ending1, bfa::Ending2, bfa::Ending3 };
                        v = secs[col] < 0 ? black : secCol (secs[col], col < 3);
                    }
                    else if (row == 1)
                    {
                        if (col < 4)
                        {
                            const int var = bfa::MainA + col;
                            v = pend == var ? (blinkOn ? amber : dim (dimAmber)) : mainVar == var ? green : dim (dimGreen);
                        }
                        else if (col == 4) v = (sec >= bfa::FillA && sec <= bfa::FillD && playing) ? amber : dim (dimAmber);
                        else if (col == 5) v = (sec == bfa::Break && playing) ? amber : dim (dimAmber);
                        else if (col == 6) v = dim (dimWhite);
                        else v = s.syncArmed.load() ? (blinkOn ? green : dim (dimGreen)) : dim (dimBlue);
                    }
                    else if (row == 2)
                    {
                        static const char* r2[8] = { "autofill", "memory", "bassinv", "lower", "internal", "midiout", "tempolock", "synchost" };
                        v = pv (r2[col]) > 0.5f ? blue : dim (dimBlue);
                    }
                    else if (row == 3) v = col == 6 ? black : col == 7 ? red : col == 2 || col == 5 ? dim (dimWhite) : dim (dimAmber);
                    else if (row == 4) v = pv (partParam ("mute", part)) > 0.5f ? dim (dimRed) : ((s.activity.load() >> part) & 1 ? green : dim (dimGreen));
                    break;
                case 1:
                    if (row == 0) v = pv (partParam ("mute", part)) > 0.5f ? red : ((s.activity.load() >> part) & 1 ? green : dim (dimGreen));
                    else if (row == 1) { const int d = juce::roundToInt (pv (partParam ("dest", part))); v = d == 0 ? dim (dimBlue) : d == 1 ? amber : blue; }
                    else if (row >= 2 && row <= 5) v = juce::roundToInt (pv (partParam ("bank", part))) == row - 2 ? blue : dim (dimWhite);
                    break;
                case 2:
                    if (row == 0) v = juce::roundToInt (pv (partParam ("voice", part))) == 0 ? green : dim (dimGreen);
                    else v = dim (part == bfa::Drum || part == bfa::Perc ? dimAmber : dimBlue);
                    break;
                case 3:
                    if (row == 7) v = col == 5 ? (pv ("autonext") > 0.5f ? blue : dim (dimBlue)) : baseRow (col);
                    else
                    {
                        const int i = listOffset + row * 8 + col;
                        v = i >= proc.playlist().size() ? black : i == proc.playlistPos() ? (songOn ? green : amber) : dim (dimWhite);
                    }
                    break;
                case 4:
                    if (row == 0) v = storeArmed ? (blinkOn ? red : dim (dimRed)) : col == proc.lastRegistration() ? green : proc.registration (col).used ? blue : black;
                    else
                    {
                        const auto files = proc.regBankFiles();
                        const int i = listOffset + (row - 1) * 8 + col;
                        v = i >= files.size() ? black : files[i] == proc.regBankFile() ? green : dim (dimBlue);
                    }
                    break;
                case 5:
                {
                    const int i = listOffset + row * 8 + col;
                    v = i >= proc.numStyles() ? black : i == proc.currentStyle() ? green : dim (dimWhite);
                    break;
                }
                case 6:
                    if (row == 0)
                    {
                        static const char* r0[8] = { "memory", "bassinv", "lower", "autofill", "internal", "midiout", "tempolock", "synchost" };
                        v = pv (r0[col]) > 0.5f ? blue : dim (dimBlue);
                    }
                    else if (row == 1 && col < 2) v = juce::roundToInt (pv ("chordmode")) == col ? green : dim (dimGreen);
                    else if (row >= 2 && row <= 3) v = juce::roundToInt (pv ("chordch")) == (row - 2) * 8 + col ? green : dim (dimWhite);
                    break;
                default: break;
            }
            set (push2::padNote (row, col), v);
        }

    // colonna a destra: le registrazioni
    for (int i = 0; i < 8; ++i)
        set (1000 + 43 - i, storeArmed ? (blinkOn ? red : dim (dimRed)) : i == proc.lastRegistration() ? green : proc.registration (i).used ? blue : dim (dimWhite));
    // sotto il display: varianti, fill, break, sync, start
    for (int i = 0; i < 4; ++i)
    {
        const int var = bfa::MainA + i;
        set (1020 + i, pend == var ? (blinkOn ? amber : dim (dimAmber)) : mainVar == var ? green : dim (dimGreen));
    }
    set (1024, (sec >= bfa::FillA && sec <= bfa::FillD && playing) ? amber : dim (dimAmber));
    set (1025, (sec == bfa::Break && playing) ? amber : dim (dimAmber));
    set (1026, s.syncArmed.load() ? (blinkOn ? green : dim (dimGreen)) : dim (dimBlue));
    set (1027, playing ? green : dim (dimRed));
    // pagine
    for (int i = 0; i < 8; ++i) set (1102 + i, i == page ? white : dim (dimWhite));
    set (1085, playing ? green : dim (dimGreen));
    set (1086, s.syncArmed.load() ? red : dim (dimRed));
    set (1029, dim (dimRed));
    set (1089, pv ("tempolock") > 0.5f ? white : dim (dimWhite));
    set (1060, pv ("mute_1") > 0.5f ? red : dim (dimWhite));
    set (1061, pv ("mute_2") > 0.5f ? red : dim (dimWhite));
    // tasti bianchi: accesi pieni quando la loro funzione è attiva
    auto w = [&] (int cc, bool on) { set (1000 + cc, on ? wOn : wDim); };
    w (3, false); w (9, pv ("autofill") > 0.5f); w (88, storeArmed); w (87, false); w (90, pv ("midiout") > 0.5f);
    w (117, false); w (116, false); w (119, false); w (35, pv ("synchost") > 0.5f); w (118, deleteHeld);
    w (57, pv ("bassinv") > 0.5f); w (58, juce::roundToInt (pv ("chordmode")) == 1); w (56, pv ("memory") > 0.5f);
    w (31, pv ("lower") > 0.5f); w (30, pv ("internal") > 0.5f); w (55, false); w (54, false);
    w (46, false); w (47, false); w (44, false); w (45, false); w (62, false); w (63, false);
    w (52, songOn); w (53, songPaused); w (49, shift); w (48, select); w (59, false);
    w (50, page == 0); w (112, page == 1); w (110, page == 2); w (113, page == 3); w (51, page == 4); w (111, page == 5); w (28, page == 6);
}

//==============================================================================
juce::Image ControlSurface::renderPage() const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (ui::colours::recess);
    const int colW = push2::displayWidth / 8;
    auto chip = [&] (juce::Rectangle<int> r, const juce::String& t, bool lit, juce::Colour litCol, float fh)
    {
        if (lit) { g.setColour (litCol); g.fillRect (r); g.setColour (ui::colours::chipText); }
        else { g.setColour (ui::colours::recessEdge); g.drawRect (r); g.setColour (ui::colours::print); }
        g.setFont (ui::Fonts::bold (fh));
        g.drawFittedText (t, r.reduced (3, 0), juce::Justification::centred, 1, 0.7f);
    };
    auto& s = proc.shown;

    // in alto: le pagine (tasti sopra il display)
    for (int i = 0; i < 8; ++i) chip ({ i * colW + 4, 2, colW - 8, 18 }, pageNames[i], i == page, i == 7 ? ui::colours::ledBlue : ui::colours::chip, 14.f);

    // riga di stato: stile, sezione, tempo, tono, banco
    const auto styleName = proc.currentStyle() >= 0 ? proc.styleEntryName (proc.currentStyle()) : juce::String ("NESSUNO STILE");
    const int sec = s.section.load();
    const int tr = juce::roundToInt (proc.params.getRawParameterValue ("transpose")->load());
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    g.setColour (ui::colours::print);
    g.setFont (ui::Fonts::display (26.f));
    if (now < flashUntil && flashText.isNotEmpty())
    {
        g.setColour (ui::colours::ledGreen);
        g.drawFittedText (flashText, 10, 24, 700, 30, juce::Justification::centredLeft, 1, 0.7f);
    }
    else g.drawFittedText (ui::upper (styleName), 10, 24, 520, 30, juce::Justification::centredLeft, 1, 0.7f);
    g.setColour (ui::colours::printDim);
    g.setFont (ui::Fonts::label (14.f));
    if (! (now < flashUntil))
        g.drawText ((s.playing.load() && sec >= 0 && sec < bfa::NumSecs ? juce::String (bfa::secName (sec)) : juce::String ("FERMO"))
                        + "   TONO " + (tr > 0 ? "+" : "") + juce::String (tr) + "   BANCO " + ui::upper (proc.regBankName()),
                    540, 30, 260, 20, juce::Justification::centredLeft, true);
    g.setColour (s.playing.load() ? ui::colours::ledGreen : ui::colours::print);
    g.setFont (ui::Fonts::thin (34.f));
    g.drawText (juce::String (juce::roundToInt (proc.params.getRawParameterValue ("tempo")->load())), 800, 22, 110, 34, juce::Justification::centredRight, false);
    g.setColour (ui::colours::printDim);
    g.setFont (ui::Fonts::label (13.f));
    g.drawText ("BPM", 914, 36, 40, 16, juce::Justification::centredLeft, false);
    g.setColour (ui::colours::recessEdge);
    g.drawHorizontalLine (58, 8.f, (float) push2::displayWidth - 8.f);

    if (page == 7)
    {
        static const char* lines[] = {
            "SOTTO IL DISPLAY: A B C D FILL BREAK SYNC START START/STOP   COLONNA A DESTRA: REGISTRAZIONI 1-8",
            "DUPLICATE + REGISTRAZIONE: MEMORIZZA   DELETE TENUTO + REGISTRAZIONE: CANCELLA   PAGE < >: BANCO",
            "SU/GIÙ: STILE (SHIFT: SCORRE LE LISTE)   LEFT/RIGHT: BASE   OCTAVE: TONO (SHIFT: OTTAVA)   TAP TEMPO",
            "ROTATIVI TEMPO, SWING, MASTER: TEMPO, TONO, VOLUME   SELECT O SHIFT + ROTATIVO: PIANO",
            "STOP CLIP: FERMA TUTTO (SHIFT: PANIC)   RIGA IN BASSO DEI PAD: BASE   USER: PUSH AD ABLETON LIVE" };
        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::label (14.f));
        for (int k = 0; k < 5; ++k) g.drawFittedText (U (lines[k]), 12, 62 + k * 15, 936, 15, juce::Justification::centredLeft, 1, 0.75f);
    }
    else
    {
        // rotativi: nome e valore, a piombo sopra ogni rotativo
        for (int i = 0; i < 8; ++i)
        {
            const char* pat = encPages[page][i].id;
            if (page == 1 && shift) pat = shiftMixer;
            if (page == 2 && shift) pat = shiftSounds;
            if (pat == nullptr) continue;
            const auto id = paramId (pat, i);
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.params.getParameter (id));
            if (p == nullptr) continue;
            juce::String label = encPages[page][i].label != nullptr ? U (encPages[page][i].label) : juce::String (partShort[i]);
            if (page == 1 && shift) label += " CANALE";
            if (page == 2 && shift) label += " BANCO";
            const int x = i * colW;
            g.setColour (ui::colours::printDim);
            g.setFont (ui::Fonts::label (13.f));
            g.drawText (label, x + 4, 62, colW - 8, 14, juce::Justification::centred, true);
            g.setColour (ui::colours::print);
            g.setFont (ui::Fonts::bold (16.f));
            g.drawFittedText (ui::upper (p->getCurrentValueAsText()), x + 4, 77, colW - 8, 20, juce::Justification::centred, 1, 0.6f);
            const juce::Rectangle<float> bar ((float) x + 12.f, 100.f, (float) colW - 24.f, 4.f);
            g.setColour (ui::colours::ledOff);
            g.fillRect (bar);
            g.setColour (page == 1 ? ui::colours::ledGreen : ui::colours::ledBlue);
            g.fillRect (bar.withWidth (bar.getWidth() * p->getValue()));
        }
        // liste: cosa c'è sotto le dita
        juce::String info;
        if (page == 3) info = "PLAYLIST " + juce::String (proc.playlist().size()) + " BASI, DA " + juce::String (listOffset + 1) + U ("   SHIFT + SU/GIÙ SCORRE");
        if (page == 4) info = "RIGA 1: REGISTRAZIONI   RIGHE 2-8: BANCHI SALVATI (" + juce::String (proc.regBankFiles().size()) + ")";
        if (page == 5) info = juce::String (proc.numStyles()) + " STILI, DAL " + juce::String (listOffset + 1) + U ("   SHIFT + SU/GIÙ SCORRE");
        if (page == 2) info = "RIGA 1: SUONO DELLO STILE   RIGHE 2-7: FAMIGLIE GM   SHIFT + ROTATIVO: BANCO SOUNDFONT";
        if (page == 1) info = "RIGA 1: MUTE   RIGA 2: USCITA   RIGHE 3-6: BANCO 1-4   SHIFT + ROTATIVO: CANALE MIDI";
        if (info.isNotEmpty())
        {
            g.setColour (ui::colours::printDim);
            g.setFont (ui::Fonts::label (12.f));
            g.drawText (info, 10, 108, 940, 14, juce::Justification::centredLeft, true);
        }
    }

    // in basso: i tasti sotto il display
    static const char* lower[8] = { "A", "B", "C", "D", "FILL", "BREAK", "SYNC", "START" };
    const int mainVar = s.mainVar.load();
    for (int i = 0; i < 8; ++i)
    {
        bool lit = false;
        auto col = ui::colours::ledGreen;
        if (i < 4) lit = mainVar == bfa::MainA + i;
        else if (i == 4) { lit = sec >= bfa::FillA && sec <= bfa::FillD && s.playing.load(); col = ui::colours::ledAmber; }
        else if (i == 5) { lit = sec == bfa::Break && s.playing.load(); col = ui::colours::ledAmber; }
        else if (i == 6) { lit = s.syncArmed.load(); col = ui::colours::ledBlue; }
        else lit = s.playing.load();
        chip ({ i * colW + 4, 138, colW - 8, 20 }, lower[i], lit, col, 15.f);
    }
    return img;
}
