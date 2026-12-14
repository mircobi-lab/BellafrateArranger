#include "ControlSurface.h"
#include "PluginProcessor.h"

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
    if (k == want) return;
    close();
    want = k;
    if (want != None) { open(); startTimerHz (15); }
    else stopTimer();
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
        }
    }
    if (in == nullptr && inInfo.identifier.isNotEmpty())
    {
        in = juce::MidiInput::openDevice (inInfo.identifier, this);
        log (in != nullptr ? "ingresso aperto: " + inInfo.name : "ingresso NON aperto: " + inInfo.name);
        if (in != nullptr) in->start();
    }
    if (out != nullptr) refreshLeds (true);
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
        else sendPushMode (false);
        log ("chiuso " + name);
    }
    if (in != nullptr) in->stop();
    in.reset();
    out.reset();
    liveOut.reset();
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
    if (! (m.isNoteOn() || (m.isController() && m.getControllerValue() > 0))) return;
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
    if (want != None && (! connected() || ! inputOpen()) && ++scanTicks >= 30) { scanTicks = 0; open(); }   // ricollegato: ogni 2 secondi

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
