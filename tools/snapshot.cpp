// Bellafrate Arranger - foto del pannello senza DAW, con l'arranger che suona LA m7 in ARRANGER B.
// Uso: BfaSnapshot <pannello.png> [indice stile]
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    BellafrateProcessor proc;
    const double sr = 48000.0; const int block = 512;
    proc.setPlayConfigDetails (0, 2, sr, block);
    proc.prepareToPlay (sr, block);
    if (argc > 2) proc.selectStyle (std::atoi (argv[2]));
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    proc.sendCommand (bfa::Cmd::VarB);
    proc.sendCommand (bfa::Cmd::StartStop);
    for (int n : { 45, 48, 52, 55 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 0);
    if (std::getenv ("BFA_MASTER")) if (auto* m = proc.params.getParameter ("master")) m->setValueNotifyingHost ((float) std::atof (std::getenv ("BFA_MASTER")));
    if (std::getenv ("BFA_PARTS"))
    {
        proc.params.getParameter ("dest_2")->setValueNotifyingHost (proc.params.getParameter ("dest_2")->convertTo0to1 (1));
        proc.params.getParameter ("voice_2")->setValueNotifyingHost (proc.params.getParameter ("voice_2")->convertTo0to1 (37));
        proc.params.getParameter ("voice_1")->setValueNotifyingHost (proc.params.getParameter ("voice_1")->convertTo0to1 (10));
    }
    float pk = 0;
    int outEvents = 0;
    for (int i = 0; i < 300; ++i)
    {
        if (i == 200) proc.sendCommand (bfa::Cmd::VarC);
        proc.processBlock (buf, midi);
        outEvents += midi.getNumEvents();
        midi.clear();
        pk = juce::jmax (pk, buf.getMagnitude (0, block));
    }
    std::printf ("picco %.3f, eventi MIDI in uscita %d, soundfont %s\n", pk, outEvents, proc.soundFontName().toRawUTF8());
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "pannello.png"));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
    return 0;
}
