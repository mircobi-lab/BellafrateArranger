// Launchpad Mini (prima generazione) e Ableton Push 2 come pannello dell'arranger:
// registrazioni, varianti, intro/ending, base audio/MIDI. Apre direttamente le porte MIDI del controller.
#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include <array>
#include <atomic>

class Push2Display;

class BellafrateProcessor;

class ControlSurface : private juce::MidiInputCallback, private juce::Timer
{
public:
    enum Kind { None = 0, LaunchpadMini = 1, Push2 = 2, Auto = 3 };

    explicit ControlSurface (BellafrateProcessor&);
    ~ControlSurface() override;

    void setKind (Kind);
    Kind kind() const noexcept { return choice; }        // scelta nel menu PAD
    Kind activeKind() const noexcept { return want; }    // controller in uso (con AUTOMATICO: quello trovato)
    juce::StringArray controllerPorts() const;           // porte del Push e della Launchpad che il sistema vede
    bool connected() const noexcept { return out != nullptr; }            // luci e modalità: basta l'uscita
    bool inputOpen() const noexcept { return in != nullptr; }             // tasti: serve anche l'ingresso
    juce::String portName() const { return name; }

    // prove senza hardware: un messaggio come se arrivasse dal controller, e cosa gli mandiamo
    void inject (const juce::MidiMessage& m) { handle (m); }
    std::function<void (const juce::MidiMessage&)> sendHook;
    void refreshNow() { refreshLeds (true); }

    // azioni dei tasti, uguali sui due controller
    enum Action
    {
        NoAction,
        Reg1, Reg2, Reg3, Reg4, Reg5, Reg6, Reg7, Reg8, Store,
        VarA, VarB, VarC, VarD, Fill, Break, Tap, SyncStart, StartStop,
        Intro1, Intro2, Intro3, Ending1, Ending2, Ending3,
        SongPrev, SongPlay, SongPause, SongNext, SongStop,
        BankDown, BankUp, TransposeDown, TransposeUp, TempoDown, TempoUp, Panic
    };

private:
    BellafrateProcessor& proc;
    Kind want = None, choice = None;
    bool stillPresent() const;
    std::unique_ptr<juce::MidiInput> in;
    std::unique_ptr<juce::MidiOutput> out;
    juce::String name;
    bool storeArmed = false;
    std::map<int, int> sent;     // chiave del LED -> colore inviato (si manda solo ciò che cambia)
    int scanTicks = 0;
    std::unique_ptr<juce::MidiOutput> liveOut;   // porta Live del Push, solo per il comando di modalità

    // avvio come negli altri programmi MBStudio91: animazione, poi "premi un pad per continuare"
    std::unique_ptr<Push2Display> display;
    bool intro = false, paletteSet = false;
    double introStart = 0;
    uint32_t paletteGot = 0;
    std::array<std::array<uint8_t, 4>, 17> paletteBackup {};
    int pageTicks = 0;
    void startIntro();
    void tickIntro();
    void endIntro();
    void setIntroPalette();
    void restorePalette();
    void parseSysEx (const juce::MidiMessage&);
    void sendSysEx (const std::vector<uint8_t>& withF0F7);
    void updatePage();
public:
    juce::Image renderIntro (double t) const;     // pubbliche per le prove senza hardware
    juce::Image renderPage() const;
    bool introRunning() const noexcept { return intro; }
    void startIntroForTest() { startIntro(); }
    static int introShade (int row, int col, double t);   // 1-16 sulla tavolozza blu-verde
private:
    juce::String lastSeen;
    void log (const juce::String&);
    bool isPort (const juce::String& name, bool input, bool userPort) const;
    void sendPushMode (bool user);

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override;
    void open();
    void close();
    void send (const juce::MidiMessage&);
    void handle (const juce::MidiMessage&);
    void act (Action);
    void refreshLeds (bool force);

    // mappa: chiave = nota (0-127) o 1000 + CC
    Action actionFor (int key) const;
    std::vector<std::pair<int, Action>> layout() const;
    JUCE_DECLARE_WEAK_REFERENCEABLE (ControlSurface)
};
