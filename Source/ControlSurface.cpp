#include "ControlSurface.h"
#include "PluginProcessor.h"
#include "push2/Push2Display.h"
#include "push2/Push2Protocol.h"
#include "MBStudioLookAndFeel.h"
#include "MBStudioUIFonts.h"

#include <cmath>

namespace ui = mbstudio::ui;

// Dati dei controller, dai manuali dei produttori:
// - Launchpad Mini prima generazione: protocollo della Launchpad S (Novation, "Launchpad S Programmer's Reference
//   Manual" 1.02). Griglia X-Y: nota = riga*16 + colonna, riga 0 in alto; colonna 8 = tasti rotondi a destra;
//   tasti rotondi in alto = CC 104-111. Colore = velocity: rosso 0-3 + 16 * verde 0-3 + 12 (copia e cancella).
//   B0 00 00 spegne tutto, B0 00 01 sceglie la griglia X-Y. Il manuale non nomina la Mini: da verificare sull'hardware.
// - Push 2 (Ableton, github.com/Ableton/push-interface): "Set MIDI Mode" F0 00 21 1D 01 01 0A <0 Live, 1 User> F7,
//   pad note 36-99 (36 in basso a sinistra), tasti sopra il display CC 102-109, colonna RGB CC 36-43.
//   Colori documentati della tavolozza: 0 nero, 122 bianco, 123 grigio chiaro, 124 grigio scuro, 125 blu, 126 verde, 127 rosso.
//   L'ordine della colonna 36-43 (43 in alto) è da verificare sull'hardware.

namespace
{
using A = ControlSurface::Action;

enum Led { Off, GreenDim, Green, AmberDim, Amber, RedDim, Red, Blue };

// griglia logica 8x8 (riga 0 in alto), più colonna destra (8 tasti) e fila in alto (8 tasti)
const A grid[8][8] = {
    { A::Reg1, A::Reg2, A::Reg3, A::Reg4, A::Reg5, A::Reg6, A::Reg7, A::Reg8 },
    { A::VarA, A::VarB, A::VarC, A::VarD, A::Fill, A::Break, A::Tap, A::SyncStart },
    { A::Intro1, A::Intro2, A::Intro3, A::NoAction, A::NoAction, A::Ending1, A::Ending2, A::Ending3 },
    { A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction },
    { A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction },
    { A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction },
    { A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction },
    { A::SongPrev, A::SongPlay, A::SongPause, A::SongNext, A::NoAction, A::NoAction, A::NoAction, A::SongStop },
};
const A side[8] = { A::Store, A::StartStop, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::NoAction, A::Panic };
const A topRow[8] = { A::BankDown, A::BankUp, A::TransposeDown, A::TransposeUp, A::TempoDown, A::TempoUp, A::NoAction, A::NoAction };

constexpr int ccKey (int cc) { return 1000 + cc; }

int launchpadColour (Led l)
{
    switch (l)
    {
        case GreenDim: return 28; case Green: return 60;
        case AmberDim: return 29; case Amber: return 63;
        case RedDim: return 13;   case Red: return 15;
        case Blue: return 62;     // niente blu: giallo
        case Off: default: return 12;
    }
}

int pushPadColour (Led l)
{
    switch (l)
    {
        case GreenDim: return 124; case Green: return 126;
        case AmberDim: return 123; case Amber: return 122;
        case RedDim: return 124;   case Red: return 127;
        case Blue: return 125;
        case Off: default: return 0;
    }
}

int pushWhiteButton (Led l) { return l == Off ? 0 : (l == Green || l == Amber || l == Red) ? 127 : 16; }
}

ControlSurface::ControlSurface (BellafrateProcessor& p) : proc (p) {}

ControlSurface::~ControlSurface()
{
    stopTimer();
    close();
}

void ControlSurface::setKind (Kind k)
{
    if (k == choice && (k == Auto || k == want)) return;
    close();
    choice = k;
    want = k == Auto ? None : k;
    if (choice == None) { stopTimer(); return; }
    scanTicks = 1000;          // con AUTOMATICO si cerca subito
    if (want != None) open();
    startTimerHz (30);
}

juce::StringArray ControlSurface::controllerPorts() const
{
    juce::StringArray r;
    auto look = [&r] (const juce::String& dir, const juce::String& n)
    {
        const auto s = n.toLowerCase();
        if (s.contains ("push") || s.contains ("launchpad")) r.addIfNotAlreadyThere (dir + n);
    };
    for (auto& d : juce::MidiInput::getAvailableDevices()) look ("IN: ", d.name);
    for (auto& d : juce::MidiOutput::getAvailableDevices()) look ("OUT: ", d.name);
    return r;
}

bool ControlSurface::stillPresent() const
{
    if (out == nullptr) return false;
    for (auto& d : juce::MidiOutput::getAvailableDevices()) if (d.name == name) return true;
    return false;
}

void ControlSurface::log (const juce::String& line)
{
    // ~/Library/Logs/MBStudio91/BellafrateArranger-Pad.log (Mac): porte viste, porte aperte, modalità inviate
    auto f = juce::FileLogger::getSystemLogFileFolder().getChildFile ("MBStudio91").getChildFile ("BellafrateArranger-Pad.log");
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 512 * 1024) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  " + line + "\n");
}

bool ControlSurface::isPort (const juce::String& n, bool input, bool userPort) const
{
    const auto s = n.toLowerCase();
    if (want == LaunchpadMini)
        return s.contains ("launchpad mini") && ! s.contains ("mk3") && ! s.contains ("lpmini");
    if (! (s.contains ("push 2") || s.contains ("push2"))) return false;
    if (! userPort) return true;
    // porta User: sul Mac "Ableton Push 2 User Port" oppure "Ableton Push 2 Port 2", su Windows MIDIIN2 / MIDIOUT2
    return s.contains ("user") || s.contains ("port 2") || s.contains (input ? "midiin2" : "midiout2");
}

void ControlSurface::sendPushMode (bool user)
{
    const juce::uint8 body[] = { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x0A, (juce::uint8) (user ? 0x01 : 0x00) };
    const auto msg = juce::MidiMessage::createSysExMessage (body, sizeof (body));
    send (msg);
    // il comando vale da tutte e due le porte: lo mandiamo anche dalla porta Live, se la porta User non lo prende
    if (liveOut == nullptr && user)
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            if (isPort (d.name, false, false) && ! isPort (d.name, false, true))
                if ((liveOut = juce::MidiOutput::openDevice (d.identifier)) != nullptr) { log ("porta Live aperta per il comando: " + d.name); break; }
    if (liveOut != nullptr) liveOut->sendMessageNow (msg);
    log (juce::String::fromUTF8 ("modalità ") + (user ? "User" : "Live") + " mandata" + (liveOut != nullptr ? " (porta User e porta Live)" : ""));
    if (! user) liveOut.reset();
}

void ControlSurface::open()
{
    if (want == None) return;
    juce::StringArray seen;
    juce::MidiDeviceInfo inInfo, outInfo;
    for (auto& d : juce::MidiInput::getAvailableDevices()) { seen.add ("in: " + d.name); if (inInfo.identifier.isEmpty() && isPort (d.name, true, true)) inInfo = d; }
    for (auto& d : juce::MidiOutput::getAvailableDevices()) { seen.add ("out: " + d.name); if (outInfo.identifier.isEmpty() && isPort (d.name, false, true)) outInfo = d; }
    const auto seenText = seen.joinIntoString (" | ");
    if (seenText != lastSeen) { log ("porte MIDI: " + seenText); lastSeen = seenText; }
    if (out == nullptr && outInfo.identifier.isNotEmpty())
    {
        out = juce::MidiOutput::openDevice (outInfo.identifier);
        log (out != nullptr ? "uscita aperta: " + outInfo.name : "uscita NON aperta: " + outInfo.name);
        if (out != nullptr)
        {
            name = outInfo.name;
            sent.clear();
            if (want == LaunchpadMini)
            {
                send (juce::MidiMessage::controllerEvent (1, 0, 0));   // spegne tutto
                send (juce::MidiMessage::controllerEvent (1, 0, 1));   // griglia X-Y
            }
            else sendPushMode (true);
            if (want == Push2 && display == nullptr && juce::SystemStats::getEnvironmentVariable ("BFA_NO_PUSH_DISPLAY", {}).isEmpty())
            {
                display = std::make_unique<Push2Display>();
                display->onLog = [] (const juce::String& line)
                {
                    auto f = juce::FileLogger::getSystemLogFileFolder().getChildFile ("MBStudio91").getChildFile ("BellafrateArranger-Pad.log");
                    f.appendText ("display: " + line + "\n");
                };
            }
            if (juce::SystemStats::getEnvironmentVariable ("BFA_NO_PAD_INTRO", {}).isEmpty()) startIntro();
        }
    }
    if (in == nullptr && inInfo.identifier.isNotEmpty())
    {
        in = juce::MidiInput::openDevice (inInfo.identifier, this);
        log (in != nullptr ? "ingresso aperto: " + inInfo.name : "ingresso NON aperto: " + inInfo.name);
        if (in != nullptr) in->start();
    }
    if (out != nullptr && ! intro) refreshLeds (true);
}

void ControlSurface::close()
{
    if (out != nullptr)
    {
        // luci spente e controller restituito com'era
        for (auto& [key, c] : sent)
        {
            juce::ignoreUnused (c);
            if (key >= 1000) send (juce::MidiMessage::controllerEvent (1, key - 1000, 0));
            else send (juce::MidiMessage::noteOn (1, key, (juce::uint8) 0));
        }
        if (want == LaunchpadMini) send (juce::MidiMessage::controllerEvent (1, 0, 0));
        else { restorePalette(); sendPushMode (false); juce::Thread::sleep (100); }
        log ("chiuso " + name);
    }
    if (in != nullptr) in->stop();
    in.reset();
    out.reset();
    liveOut.reset();
    intro = false;
    if (display != nullptr) display->setResetOnClose (true);
    display.reset();     // libera il display e azzera l'USB: il Push riparte da solo
    sent.clear();
    name.clear();
}

void ControlSurface::send (const juce::MidiMessage& m)
{
    if (sendHook) sendHook (m);
    if (out != nullptr) out->sendMessageNow (m);
}

void ControlSurface::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    // thread MIDI: l'azione si esegue nel thread dei messaggi
    if (! (m.isNoteOn() || m.isSysEx() || (m.isController() && m.getControllerValue() > 0))) return;
    juce::MessageManager::callAsync ([w = juce::WeakReference<ControlSurface> (this), m]
    {
        if (auto* s = w.get()) s->handle (m);
    });
}

std::vector<std::pair<int, ControlSurface::Action>> ControlSurface::layout() const
{
    std::vector<std::pair<int, Action>> l;
    for (int r = 0; r < 8; ++r)
    {
        for (int c = 0; c < 8; ++c)
            l.emplace_back (want == Push2 ? 36 + (7 - r) * 8 + c : r * 16 + c, grid[r][c]);
        l.emplace_back (want == Push2 ? ccKey (43 - r) : r * 16 + 8, side[r]);
        l.emplace_back (ccKey (want == Push2 ? 102 + r : 104 + r), topRow[r]);
    }
    return l;
}

ControlSurface::Action ControlSurface::actionFor (int key) const
{
    for (auto& [k, a] : layout()) if (k == key) return a;
    return NoAction;
}

void ControlSurface::handle (const juce::MidiMessage& m)
{
    if (m.isSysEx()) { parseSysEx (m); return; }
    if (intro)
    {
        // durante l'animazione un pad (o un tasto della griglia) la chiude e non fa altro
        const bool pad = m.isNoteOn() && (want == Push2 ? (m.getNoteNumber() >= 36 && m.getNoteNumber() < 100) : true);
        if (pad) endIntro();
        return;
    }
    int key = -1;
    if (m.isNoteOn()) key = m.getNoteNumber();
    else if (m.isController() && m.getControllerValue() > 0) key = ccKey (m.getControllerNumber());
    if (key < 0) return;
    act (actionFor (key));
    refreshLeds (false);
}

void ControlSurface::act (Action a)
{
    using bfa::Cmd;
    auto nudge = [this] (const char* id, float delta)
    {
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (proc.params.getParameter (id)))
            prm->setValueNotifyingHost (prm->convertTo0to1 (prm->convertFrom0to1 (prm->getValue()) + delta));
    };
    if (a >= Reg1 && a <= Reg8)
    {
        const int i = (int) a - (int) Reg1;
        if (storeArmed) { proc.storeRegistration (i); storeArmed = false; }
        else proc.recallRegistration (i);
        return;
    }
    switch (a)
    {
        case Store: storeArmed = ! storeArmed; break;
        case VarA: proc.sendCommand (Cmd::VarA); break;
        case VarB: proc.sendCommand (Cmd::VarB); break;
        case VarC: proc.sendCommand (Cmd::VarC); break;
        case VarD: proc.sendCommand (Cmd::VarD); break;
        case Fill: proc.sendCommand (Cmd::Fill); break;
        case Break: proc.sendCommand (Cmd::Break); break;
        case Tap: proc.sendCommand (Cmd::TempoTap); break;
        case SyncStart: proc.sendCommand (Cmd::SyncStart); break;
        case StartStop: proc.sendCommand (Cmd::StartStop); break;
        case Intro1: proc.sendCommand (Cmd::Intro1); break;
        case Intro2: proc.sendCommand (Cmd::Intro2); break;
        case Intro3: proc.sendCommand (Cmd::Intro3); break;
        case Ending1: proc.sendCommand (Cmd::Ending1); break;
        case Ending2: proc.sendCommand (Cmd::Ending2); break;
        case Ending3: proc.sendCommand (Cmd::Ending3); break;
        case SongPrev: proc.playlistStep (-1); break;
        case SongNext: proc.playlistStep (1); break;
        case SongPlay: proc.sendSongCommand (bfa::SongCmd::PlayStop); break;
        case SongPause: proc.sendSongCommand (bfa::SongCmd::Pause); break;
        case SongStop: proc.sendSongCommand (bfa::SongCmd::Stop); break;
        case BankDown: proc.stepRegBank (-1); break;
        case BankUp: proc.stepRegBank (1); break;
        case TransposeDown: nudge ("transpose", -1.f); break;
        case TransposeUp: nudge ("transpose", 1.f); break;
        case TempoDown: nudge ("tempo", -1.f); break;
        case TempoUp: nudge ("tempo", 1.f); break;
        case Panic: proc.requestPanic(); break;
        default: break;
    }
}

void ControlSurface::timerCallback()
{
    if (intro) { tickIntro(); return; }
    if (display != nullptr && ++pageTicks >= 6) { pageTicks = 0; updatePage(); }
    if (choice != None && ++scanTicks >= 60)    // ogni 2 secondi
    {
        scanTicks = 0;
        if (connected() && ! stillPresent())
        {
            log ("controller scollegato: " + name);
            close();
            if (choice == Auto) want = None;
        }
        if (choice == Auto && want == None)
        {
            const auto seen = controllerPorts().joinIntoString (" | ");
            if (seen != lastSeen) { log ("AUTOMATICO, porte dei controller: " + (seen.isEmpty() ? juce::String ("nessuna") : seen)); lastSeen = seen; }
            // come gli altri programmi MBStudio91: prima il Push 2, poi la Launchpad Mini
            for (Kind k : { Push2, LaunchpadMini })
            {
                want = k;
                bool found = false;
                for (auto& d : juce::MidiOutput::getAvailableDevices()) found = found || isPort (d.name, false, true);
                if (found) { log (juce::String ("AUTOMATICO: trovato ") + (k == Push2 ? "Push 2" : "Launchpad Mini")); break; }
                want = None;
            }
        }
        if (want != None && (! connected() || ! inputOpen())) open();
    }

    if (connected() || sendHook) refreshLeds (false);
}

void ControlSurface::refreshLeds (bool force)
{
    if (! connected() && ! sendHook) return;
    auto& s = proc.shown;
    const bool playing = s.playing.load(), blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    const int sec = s.section.load(), pend = s.pending.load(), mainVar = s.mainVar.load();
    auto secLed = [&] (int which)
    {
        if (sec == which && playing) return Green;
        if (pend == which || s.introArmed.load() == which) return blink ? Amber : AmberDim;
        return AmberDim;
    };
    auto ledFor = [&] (Action a) -> Led
    {
        if (a >= Reg1 && a <= Reg8)
        {
            const int i = (int) a - (int) Reg1;
            if (storeArmed) return blink ? Red : RedDim;
            if (i == proc.lastRegistration()) return Green;
            return proc.registration (i).used ? Blue : Off;
        }
        switch (a)
        {
            case Store: return storeArmed ? Red : RedDim;
            case VarA: case VarB: case VarC: case VarD:
            {
                const int v = bfa::MainA + (int) a - (int) VarA;
                if (pend == v) return blink ? Amber : AmberDim;
                return mainVar == v ? Green : AmberDim;
            }
            case Fill: return (sec >= bfa::FillA && sec <= bfa::FillD) && playing ? Amber : AmberDim;
            case Break: return sec == bfa::Break && playing ? Amber : AmberDim;
            case Tap: return AmberDim;
            case SyncStart: return s.syncArmed.load() ? (blink ? Green : GreenDim) : AmberDim;
            case StartStop: return playing ? Green : RedDim;
            case Intro1: return secLed (bfa::Intro1);
            case Intro2: return secLed (bfa::Intro2);
            case Intro3: return secLed (bfa::Intro3);
            case Ending1: return secLed (bfa::Ending1);
            case Ending2: return secLed (bfa::Ending2);
            case Ending3: return secLed (bfa::Ending3);
            case SongPlay: return s.songPlaying.load() && ! s.songPaused.load() ? Green : GreenDim;
            case SongPause: return s.songPaused.load() ? (blink ? Amber : AmberDim) : AmberDim;
            case SongPrev: case SongNext: return AmberDim;
            case SongStop: return RedDim;
            case BankDown: case BankUp: case TransposeDown: case TransposeUp: case TempoDown: case TempoUp: return AmberDim;
            case Panic: return Red;
            default: return Off;
        }
    };
    for (auto& [key, a] : layout())
    {
        const Led l = ledFor (a);
        int value = 0;
        if (want == LaunchpadMini) value = launchpadColour (l);
        else if (key >= 1000 && (key - 1000) >= 102) value = pushWhiteButton (l);   // tasti bianchi sopra il display
        else value = pushPadColour (l);
        auto it = sent.find (key);
        if (! force && it != sent.end() && it->second == value) continue;
        sent[key] = value;
        if (key >= 1000) send (juce::MidiMessage::controllerEvent (1, key - 1000, value));
        else send (juce::MidiMessage::noteOn (1, key, (juce::uint8) value));
    }
}

//==============================================================================
// Avvio: come Sample Forge, con i colori blu e verde

void ControlSurface::sendSysEx (const std::vector<uint8_t>& b)
{
    if (b.size() >= 2) send (juce::MidiMessage::createSysExMessage (b.data() + 1, (int) b.size() - 2));
}

void ControlSurface::startIntro()
{
    intro = true;
    paletteSet = false;
    paletteGot = 0;
    introStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    sent.clear();
    if (want == Push2)
    {
        for (auto& [key, a] : layout()) { juce::ignoreUnused (a); if (key >= 1000) send (juce::MidiMessage::controllerEvent (1, key - 1000, 0)); }
        // "Get LED Color Palette Entry": i colori di fabbrica 1-16, da rimettere all'uscita
        for (int i = 1; i <= 16; ++i)
        {
            const uint8_t get[] = { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x04, (uint8_t) i };
            send (juce::MidiMessage::createSysExMessage (get, (int) sizeof (get)));
        }
    }
}

void ControlSurface::parseSysEx (const juce::MidiMessage& m)
{
    const auto* d = m.getSysExData();
    if (m.getSysExDataSize() < 15 || d[0] != 0x00 || d[1] != 0x21 || d[2] != 0x1D || d[5] != 0x04) return;
    const int idx = d[6];
    if (idx < 1 || idx > 16) return;
    auto v = [&] (int k) { return (uint8_t) ((d[k] & 0x7F) | ((d[k + 1] & 0x01) << 7)); };
    paletteBackup[(size_t) idx] = { v (7), v (9), v (11), v (13) };
    paletteGot |= 1u << idx;
}

void ControlSurface::setIntroPalette()
{
    // 16 sfumature: blu notte, blu MBStudio, azzurro, verde acqua, verde LED
    const juce::Colour stops[] = { juce::Colour (0, 10, 50), juce::Colour (0, 70, 210), juce::Colour (40, 150, 255),
                                   juce::Colour (20, 200, 170), juce::Colour (62, 224, 92) };
    for (int i = 1; i <= 16; ++i)
    {
        const float x = (float) (i - 1) / 15.f * 4.f;
        const int k = juce::jmin (3, (int) x);
        const auto c = stops[k].interpolatedWith (stops[k + 1], x - (float) k);
        sendSysEx (push2::setPaletteEntry (i, c.getRed(), c.getGreen(), c.getBlue(), 0));
    }
    sendSysEx (push2::reapplyPalette());
    paletteSet = true;
}

void ControlSurface::restorePalette()
{
    if (! paletteSet) return;
    for (int i = 1; i <= 16; ++i)
        if (paletteGot & (1u << i))
        {
            const auto& b = paletteBackup[(size_t) i];
            sendSysEx (push2::setPaletteEntry (i, b[0], b[1], b[2], b[3]));
        }
    sendSysEx (push2::reapplyPalette());
    paletteSet = false;
}

int ControlSurface::introShade (int row, int col, double t)
{
    // onda che parte dal centro della griglia
    const double dist = std::hypot (col - 3.5, row - 3.5);
    const double v = 0.5 + 0.5 * std::sin (t * 3.2 - dist * 1.1);
    return 1 + juce::jlimit (0, 15, (int) std::lround (v * 15.0));
}

void ControlSurface::tickIntro()
{
    const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0 - introStart;
    if (want == Push2)
    {
        if (! paletteSet && (paletteGot == 0x1FFFEu || t > 0.4)) setIntroPalette();
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c)
                send (juce::MidiMessage::noteOn (1, push2::padNote (r, c), (juce::uint8) (paletteSet ? introShade (r, c, t) : 125)));
        if (display != nullptr) display->setImage (renderIntro (t));
    }
    else
    {
        // Launchpad prima serie: niente blu, l'onda è verde (spento, verde basso, medio, pieno)
        static const int greens[4] = { 12, 28, 44, 60 };
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c)
                send (juce::MidiMessage::noteOn (1, r * 16 + c, (juce::uint8) greens[(introShade (r, c, t) - 1) / 4]));
    }
}

void ControlSurface::endIntro()
{
    intro = false;
    restorePalette();
    sent.clear();
    refreshLeds (true);
    pageTicks = 0;
    updatePage();
}

juce::Image ControlSurface::renderIntro (double t) const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (juce::Colours::black);
    const float cx = push2::displayWidth * 0.5f, cy = push2::displayHeight * 0.45f;
    // esplosione di triangoli blu e verdi che zoomano uscendo dal display
    juce::Random rnd (91);
    const juce::Colour cols[] = { juce::Colours::white, ui::colours::ledBlue, ui::colours::ledGreen, juce::Colour (110, 210, 255), juce::Colour (20, 200, 170) };
    for (int i = 0; i < 70; ++i)
    {
        const float ang = rnd.nextFloat() * juce::MathConstants<float>::twoPi;
        const float speed = 260.f + rnd.nextFloat() * 520.f;
        const float spin = (rnd.nextFloat() - 0.5f) * 9.f;
        const float size0 = 3.f + rnd.nextFloat() * 6.f;
        const float delay = rnd.nextFloat() * 0.45f;
        const auto col = cols[i % 5];
        const float tau = (float) t - delay;
        if (tau < 0) continue;
        const float r = speed * tau * (0.6f + tau);
        const float size = size0 * (1.f + tau * 9.f);
        const float x = cx + std::cos (ang) * r * 1.6f, y = cy + std::sin (ang) * r * 0.55f;
        if (x < -size * 2 || x > push2::displayWidth + size * 2 || y < -size * 2 || y > push2::displayHeight + size * 2) continue;
        juce::Path tri;
        tri.addTriangle (0, -size, size * 0.87f, size * 0.5f, -size * 0.87f, size * 0.5f);
        tri.applyTransform (juce::AffineTransform::rotation (ang + spin * tau).translated (x, y));
        g.setColour (col.withAlpha (juce::jlimit (0.f, 1.f, 1.2f - tau * 0.6f)));
        if (i % 3 == 0) g.strokePath (tri, juce::PathStrokeType (1.5f + tau * 2.f)); else g.fillPath (tri);
    }
    // il logo bianco entra rimpicciolendo fino alla sua misura e resta
    int size = 0;
    if (const char* data = MBStudioUIFonts::getNamedResource ("mbstudio91logo_png", size))
    {
        const auto logo = juce::ImageCache::getFromMemory (data, size);
        const float a = (float) juce::jlimit (0.0, 1.0, (t - 0.35) / 0.9);
        const float ease = 1.f - (1.f - a) * (1.f - a);
        const float w = 440.f * (1.35f - 0.35f * ease), h = w * (float) logo.getHeight() / (float) logo.getWidth();
        g.setOpacity (ease);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> (cx - w * 0.5f, 50.f - h * 0.5f, w, h));
        g.setOpacity (1.f);
    }
    if (t > 1.0)
    {
        g.setColour (ui::colours::ledGreen.withAlpha ((float) juce::jmin (1.0, (t - 1.0) / 0.5)));
        g.setFont (ui::Fonts::display (20.f));
        g.drawText ("BELLAFRATE ARRANGER", 0, 102, push2::displayWidth, 22, juce::Justification::centred, false);
    }
    // poi l'invito, che lampeggia piano (fermo con "Riduci movimento")
    if (t > 1.8)
    {
        const bool still = ui::systemReducesMotion();
        const float blink = still ? 1.f : (float) (0.55 + 0.45 * std::sin ((t - 1.8) * 4.0));
        g.setColour (juce::Colours::white.withAlpha (juce::jlimit (0.f, 1.f, blink * (float) juce::jmin (1.0, (t - 1.8) / 0.4))));
        g.setFont (ui::Fonts::display (24.f));
        g.drawText ("PREMI UN PAD PER CONTINUARE", 0, 130, push2::displayWidth, 26, juce::Justification::centred, false);
    }
    return img;
}

juce::Image ControlSurface::renderPage() const
{
    // in alto le funzioni dei tasti sopra il display, al centro stile e stato, in basso le registrazioni
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (ui::colours::recess);
    const char* top[8] = { "BANCO -", "BANCO +", "TONO -", "TONO +", "TEMPO -", "TEMPO +", "", "" };
    for (int i = 0; i < 8; ++i)
    {
        if (*top[i] == 0) continue;
        g.setColour (ui::colours::chip);
        g.fillRoundedRectangle (juce::Rectangle<float> (i * 120.f + 8.f, 4.f, 104.f, 20.f), 2.f);
        g.setColour (ui::colours::chipText);
        g.setFont (ui::Fonts::display (17.f));
        g.drawText (top[i], i * 120 + 8, 4, 104, 20, juce::Justification::centred, false);
    }
    auto& s = proc.shown;
    const auto styleName = proc.currentStyle() >= 0 ? proc.styleEntryName (proc.currentStyle()) : juce::String ("NESSUNO STILE");
    g.setColour (ui::colours::print);
    g.setFont (ui::Fonts::display (40.f));
    g.drawText (ui::upper (styleName), 16, 32, 560, 46, juce::Justification::centredLeft, true);
    g.setFont (ui::Fonts::label (18.f));
    g.setColour (ui::colours::printDim);
    const int sec = s.section.load();
    const int tr = juce::roundToInt (proc.params.getRawParameterValue ("transpose")->load());
    g.drawText ((s.playing.load() && sec >= 0 && sec < bfa::NumSecs ? juce::String (bfa::secName (sec)) : juce::String ("FERMO"))
                    + "   BANCO " + ui::upper (proc.regBankName()) + "   TONO " + (tr > 0 ? "+" : "") + juce::String (tr),
                16, 80, 640, 24, juce::Justification::centredLeft, true);
    g.setColour (s.playing.load() ? ui::colours::ledGreen : ui::colours::print);
    g.setFont (ui::Fonts::thin (60.f));
    g.drawText (juce::String (juce::roundToInt (proc.params.getRawParameterValue ("tempo")->load())), 700, 30, 170, 70, juce::Justification::centredRight, false);
    g.setColour (ui::colours::printDim);
    g.setFont (ui::Fonts::label (16.f));
    g.drawText ("BPM", 876, 64, 70, 24, juce::Justification::centredLeft, false);
    for (int i = 0; i < 8; ++i)
    {
        const auto& r = proc.registration (i);
        const bool cur = i == proc.lastRegistration();
        const auto area = juce::Rectangle<float> (i * 120.f + 8.f, 116.f, 104.f, 38.f);
        g.setColour (cur ? ui::colours::ledGreen : (r.used ? ui::colours::ledBlue.withAlpha (0.35f) : ui::colours::key));
        g.fillRoundedRectangle (area, 3.f);
        g.setColour (cur ? ui::colours::chipText : ui::colours::print);
        g.setFont (ui::Fonts::display (16.f));
        g.drawFittedText (juce::String (i + 1) + (r.used ? " " + ui::upper (r.name) : juce::String()), area.reduced (4.f).toNearestInt(), juce::Justification::centred, 2);
    }
    return img;
}

void ControlSurface::updatePage()
{
    if (display != nullptr && ! intro) display->setImage (renderPage());
}
