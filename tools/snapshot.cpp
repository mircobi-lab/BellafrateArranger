// Bellafrate Arranger - foto del pannello senza DAW, con l'arranger che suona LA m7 in ARRANGER B.
// Uso: BfaSnapshot <pannello.png> [indice stile]
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include <functional>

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
    if (const char* b2 = std::getenv ("BFA_BANK2"))
    {
        const auto err = proc.loadSoundFont (juce::File (b2), 1);
        std::printf ("banco 2: %s %s\n", proc.soundFontName (1).toRawUTF8(), err.toRawUTF8());
        auto* bp = proc.params.getParameter ("bank_3");
        bp->setValueNotifyingHost (bp->convertTo0to1 (1));
    }
    const char* songFile = std::getenv ("BFA_SONG");
    if (songFile != nullptr)
    {
        // base karaoke: parte la base, l'arranger si ferma
        std::printf ("base: %s\n", proc.addSongFile (juce::File (songFile)).toRawUTF8());
        proc.playlistAdd (juce::File (songFile));
        proc.playlistAdd (juce::File (songFile));
        if (const char* sp = std::getenv ("BFA_SPEED")) proc.params.getParameter ("songspeed")->setValueNotifyingHost (proc.params.getParameterRange ("songspeed").convertTo0to1 ((float) std::atof (sp)));
        if (const char* tr = std::getenv ("BFA_TRANSPOSE")) proc.params.getParameter ("transpose")->setValueNotifyingHost (proc.params.getParameterRange ("transpose").convertTo0to1 ((float) std::atof (tr)));
        proc.playlistSelect (0, true);
        // le basi audio si decodificano in un altro thread: il timer del processore le raccoglie
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        while (proc.songLoading() && juce::Time::getMillisecondCounterHiRes() - t0 < 20000)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        std::printf ("base pronta in %.0f ms, audio %d\n", juce::Time::getMillisecondCounterHiRes() - t0, (int) proc.songEntry (proc.currentSong()).audio);
    }
    float pk = 0;
    int outEvents = 0;
    const int blocks = songFile != nullptr ? std::atoi (std::getenv ("BFA_SONG_BLOCKS") ? std::getenv ("BFA_SONG_BLOCKS") : "1500") : 300;
    for (int i = 0; i < blocks; ++i)
    {
        if (i == 200 && songFile == nullptr) proc.sendCommand (bfa::Cmd::VarC);
        proc.processBlock (buf, midi);
        outEvents += midi.getNumEvents();
        midi.clear();
        pk = juce::jmax (pk, buf.getMagnitude (0, block));
    }
    std::printf ("picco %.3f, eventi MIDI in uscita %d, soundfont %s, base audio a %.2f s su %.2f s\n", pk, outEvents, proc.soundFontName().toRawUTF8(), proc.shown.audioPos.load(), proc.shown.audioLen.load());
    if (songFile != nullptr && std::getenv ("BFA_SONG_END"))
    {
        // la base arriva in fondo: con AUTO deve partire la seconda della playlist
        int guard = 0;
        while (proc.shown.songPlaying.load() && ++guard < 20000) { proc.processBlock (buf, midi); midi.clear(); }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        for (int i = 0; i < 20; ++i) { proc.processBlock (buf, midi); midi.clear(); }
        std::printf ("fine base dopo %d blocchi: playlist alla %d, suona %d\n", guard, proc.playlistPos() + 1, (int) proc.shown.songPlaying.load());
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
    if (std::getenv ("BFA_PANEL"))
    {
        // mostra la finestra PARTI sul desktop virtuale: la foto la fa uno strumento esterno
        ed->addToDesktop (0);
        ed->setVisible (true);
        std::function<juce::Button* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && b->getButtonText() == "PARTI") return b;
            for (auto* ch : c.getChildren()) if (auto* r = find (*ch)) return r;
            return nullptr;
        };
        const juce::String which = std::getenv ("BFA_PANEL_BUTTON") ? std::getenv ("BFA_PANEL_BUTTON") : "PARTI";
        std::function<juce::Button* (juce::Component&)> findT = [&] (juce::Component& c) -> juce::Button*
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && b->getButtonText() == which) return b;
            for (auto* ch : c.getChildren()) if (auto* r = findT (*ch)) return r;
            return nullptr;
        };
        if (auto* b = findT (*ed)) b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (6000);
        return 0;
    }
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "pannello.png"));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
    return 0;
}
