#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "MBStudioLookAndFeel.h"
#include "MBStudioMidi.h"

class BellafrateEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BellafrateEditor (BellafrateProcessor&);
    ~BellafrateEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    struct ArrButton
    {
        juce::TextButton b;
        bfa::Cmd cmd;
        int sec;                  // sezione che accende il LED (o -1)
    };
    struct Knob
    {
        juce::Slider s { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::String label;
        std::unique_ptr<APVTS::SliderAttachment> a;
    };
    struct Toggle
    {
        juce::TextButton b;
        std::unique_ptr<APVTS::ButtonAttachment> a;
    };
    struct Strip
    {
        juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
        juce::TextButton mute { "MUTE" };
        std::unique_ptr<APVTS::SliderAttachment> fa;
        std::unique_ptr<APVTS::ButtonAttachment> ma;
        float level = 0;
    };

    void timerCallback() override;
    ArrButton& arr (const char* text, bfa::Cmd, int sec, const char* paramId);
    Knob& knob (const char* id, const char* label);
    Toggle& toggle (const char* id, const char* text, const char* led = "ff3ee05c");
    void refreshStyles();
    void paintDisplay (juce::Graphics&, juce::Rectangle<float>);
    void showChannels();

    BellafrateProcessor& proc;
    mbstudio::ui::HardwareLookAndFeel lnf;

    juce::ComboBox styleBox;
    juce::TextButton loadButton { "CARICA" }, folderButton { "CARTELLA" }, channelsButton { "PARTI" }, panicButton { "PANIC" }, tapButton { "TAP" }, exportButton { "ESPORTA" };
    juce::OwnedArray<ArrButton> arrButtons;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<Toggle> toggles;
    juce::ComboBox modeBox, chordChBox, rightBox, lowerBox;
    std::unique_ptr<APVTS::ComboBoxAttachment> modeA, chordChA, rightA, lowerA;
    juce::TextButton soundFontButton { "SOUNDFONT" };
    // registrazioni
    juce::TextButton regStore { "MEMORIZZA" }, regBankButton, regPrev { "<" }, regNext { ">" }, padButton { "PAD" };
    juce::OwnedArray<juce::TextButton> regButtons;
    juce::Rectangle<int> regArea;
    void refreshRegs();
    void showRegBankMenu();
    void showPadMenu();
    // base MIDI / karaoke
    juce::ComboBox songBox, songBankBox, songDestBox;
    juce::TextButton songLoad { "CARICA" }, songFolder { "CARTELLA" }, songPlay { "PLAY / STOP" }, songPause { "PAUSA" },
                     songPrev { "PREC" }, songNext { "SUCC" }, songList { "PLAYLIST" };
    juce::Slider songSpeed { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight }, songLevel { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    std::unique_ptr<APVTS::ComboBoxAttachment> songBankA, songDestA;
    std::unique_ptr<APVTS::SliderAttachment> songSpeedA, songLevelA;
    juce::Rectangle<int> songArea;
    int lastSongCount = -1, lastSongState = 0;
    void refreshSongs();
    void paintLyrics (juce::Graphics&, juce::Rectangle<float>);
    juce::OwnedArray<Strip> strips;
    juce::MidiKeyboardComponent keyboard;
    std::unique_ptr<juce::FileChooser> chooser;
    mbstudio::midi::MidiControls midiButtons { proc.midiMap };
    mbstudio::midi::MidiLearnOverlay midiOverlay { proc.midiMap };

    juce::Rectangle<int> brandArea, header, display, arrArea, setArea, soundArea, mixArea, keysArea, tempoArea;
    int panicFlash = 0, blink = 0, lastState = 0, lastStyleCount = -1;
    double lastTap = 0;
    juce::String message;
    int messageTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BellafrateEditor)
};
