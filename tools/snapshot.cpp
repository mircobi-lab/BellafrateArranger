// Bellafrate Arranger - foto del pannello senza DAW, con l'arranger che suona LA m7 in ARRANGER B.
// Uso: BfaSnapshot <pannello.png> [indice stile]
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include "../Source/push2/Push2Protocol.h"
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
    if (std::getenv ("BFA_REGTEST"))
    {
        // registrazioni: memorizza, cambia tutto, richiama; poi banco su file; poi Launchpad e Push finti
        auto setP = [&] (const char* id, float v) { auto* p = proc.params.getParameter (id); p->setValueNotifyingHost (proc.params.getParameterRange (id).convertTo0to1 (v)); };
        auto getP = [&] (const char* id) { return proc.params.getRawParameterValue (id)->load(); };
        auto pump = [&] { for (int i = 0; i < 4; ++i) { proc.processBlock (buf, midi); midi.clear(); } juce::MessageManager::getInstance()->runDispatchLoopUntil (120); };
        proc.selectStyle (1); setP ("tempo", 171); setP ("transpose", -2); setP ("vol_2", 0.33f); proc.sendCommand (bfa::Cmd::VarC); pump();
        proc.storeRegistration (2);
        proc.selectStyle (0); setP ("tempo", 99); setP ("transpose", 0); setP ("vol_2", 0.9f); proc.sendCommand (bfa::Cmd::VarA); pump();
        proc.recallRegistration (2); pump();
        std::printf ("richiamo: stile %d tempo %.0f transpose %.0f vol basso %.2f variante %d (attesi 1 171 -2 0.33 %d)\n",
                     proc.currentStyle(), getP ("tempo"), getP ("transpose"), getP ("vol_2"), proc.shown.mainVar.load(), (int) bfa::MainC);
        const auto f = bfa::userRegFolder().getChildFile ("Prova.bfareg");
        std::printf ("salva %d\n", (int) proc.saveRegBank (f));
        proc.newRegBank();
        std::printf ("dopo NUOVO: usata %d\n", (int) proc.registration (2).used);
        const bool loaded = proc.loadRegBank (f);
        std::printf ("carica %d: usata %d stile %s\n", (int) loaded, (int) proc.registration (2).used, proc.registration (2).styleName.toRawUTF8());
        for (int kind : { 1, 2 })
        {
            auto& pad = proc.surface();
            pad.setKind ((ControlSurface::Kind) kind);
            int leds = 0;
            pad.sendHook = [&] (const juce::MidiMessage&) { ++leds; };
            pad.refreshNow();
            const int all = leds;
            setP ("tempo", 99); proc.selectStyle (0); pump();
            leds = 0;
            // tasto registrazione 3: Launchpad nota 2 (riga 0), Push nota 36+7*8+2 = 94
            pad.inject (juce::MidiMessage::noteOn (1, kind == 1 ? 2 : 94, (juce::uint8) 127)); pump();
            std::printf ("%s: %d luci al via, %d cambiate dopo il tasto 3, tempo %.0f stile %d\n", kind == 1 ? "Launchpad" : "Push 2", all, leds, getP ("tempo"), proc.currentStyle());
            // tasto in alto TEMPO+ (Launchpad CC 109, Push CC 107)
            pad.inject (juce::MidiMessage::controllerEvent (1, kind == 1 ? 109 : 107, 127)); pump();
            std::printf ("  tempo+ -> %.0f\n", getP ("tempo"));
            pad.sendHook = nullptr;
            pad.setKind (ControlSurface::None);
        }
    }
    if (const char* padDir = std::getenv ("BFA_PADSHOT"))
    {
        // display del Push senza hardware: fotogrammi dell'avvio e la pagina, in PNG
        auto& pad = proc.surface();
        pad.setKind (ControlSurface::Push2);
        proc.storeRegistration (0); proc.storeRegistration (3);
        juce::PNGImageFormat png;
        for (double t : { 0.5, 1.2, 2.6 })
        {
            juce::FileOutputStream o (juce::File (padDir).getChildFile ("intro_" + juce::String (t, 1) + ".png"));
            o.setPosition (0); o.truncate();
            png.writeImageToStream (pad.renderIntro (t), o);
        }
        int notes = 0, cc = 0, sysex = 0;
        pad.sendHook = [&] (const juce::MidiMessage& m) { notes += m.isNoteOn(); cc += m.isController(); sysex += m.isSysEx(); };
        pad.startIntroForTest();
        for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
        std::printf ("avvio: in corso %d, note %d, sysex %d\n", (int) pad.introRunning(), notes, sysex);
        pad.inject (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
        std::printf ("dopo un pad: in corso %d, registrazione richiamata %d\n", (int) pad.introRunning(), proc.lastRegistration());
        {
            juce::FileOutputStream o (juce::File (padDir).getChildFile ("pagina.png"));
            o.setPosition (0); o.truncate();
            png.writeImageToStream (pad.renderPage(), o);
        }
        // Push usato per intero: pagine, rotativi, tasti, User
        auto ccm = [&] (int n, int v) { pad.inject (juce::MidiMessage::controllerEvent (1, n, v)); };
        auto getP = [&] (const char* id) { return proc.params.getRawParameterValue (id)->load(); };
        const float t0 = getP ("tempo");
        ccm (71, 5); ccm (71, 5);                           // pagina ARRANGER, rotativo 1 = TEMPO
        std::printf ("rotativo TEMPO +10 scatti: %.0f -> %.0f\n", t0, getP ("tempo"));
        ccm (55, 127); ccm (55, 0);                         // Octave Up
        std::printf ("Octave Up: tono %.0f\n", getP ("transpose"));
        ccm (103, 127);                                    // pagina MIXER
        const float v0 = getP ("vol_2");
        ccm (73, 127 - 9);                                 // rotativo 3 (BASSO) -10 scatti
        std::printf ("MIXER rotativo basso: %.3f -> %.3f\n", v0, getP ("vol_2"));
        pad.inject (juce::MidiMessage::noteOn (1, push2::padNote (0, 2), (juce::uint8) 100));
        std::printf ("MIXER pad mute basso: %.0f\n", getP ("mute_2"));
        pad.inject (juce::MidiMessage::noteOn (1, push2::padNote (0, 2), (juce::uint8) 100));
        ccm (88, 127); ccm (88, 0); ccm (41, 127); ccm (41, 0); // Duplicate + registrazione 3 (colonna, terza dall'alto)
        std::printf ("Duplicate + colonna 3: registrazione 3 usata %d\n", (int) proc.registration (2).used);
        ccm (118, 127); ccm (41, 127); ccm (41, 0); ccm (118, 0);
        std::printf ("Delete + colonna 3: usata %d\n", (int) proc.registration (2).used);
        ccm (63, 127);                                     // banco successivo
        int leds = 0; pad.sendHook = [&] (const juce::MidiMessage&) { ++leds; };
        for (int pg = 0; pg < 8; ++pg)
        {
            ccm (102 + pg, 127); ccm (102 + pg, 0);
            if (pg == 2) ccm (49, 127);                    // SUONI con Shift: banchi SoundFont
            juce::FileOutputStream o (juce::File (padDir).getChildFile ("pagina_" + juce::String (pg) + ".png"));
            o.setPosition (0); o.truncate();
            png.writeImageToStream (pad.renderPage(), o);
            if (pg == 2) ccm (49, 0);
        }
        std::printf ("cambi di pagina: %d luci mandate\n", leds);
        leds = 0; int sx = 0;
        pad.sendHook = [&] (const juce::MidiMessage& m) { ++leds; sx += m.isSysEx(); };
        ccm (59, 127);
        std::printf ("User: ripreso da Live %d, messaggi %d, sysex %d\n", (int) ! pad.introRunning(), leds, sx);
        pad.sendHook = nullptr;
        pad.setKind (ControlSurface::None);
    }
    if (const char* clipDir = std::getenv ("BFA_CLIPS"))
    {
        bool ok = false;
        const auto files = juce::File (clipDir).findChildFiles (juce::File::findFiles, false, "*.mid");
        const auto rep = proc.buildStyleFromClips (files, juce::File (clipDir).getFileName(), ok);
        std::printf ("stile da clip: %d %s; scelto %s, sezioni A %d\n", (int) ok, rep.toRawUTF8(), proc.styleEntryName (proc.currentStyle()).toRawUTF8(),
                     (int) ok);
    }
    if (const char* sfOut = std::getenv ("BFA_SFTEST"))
    {
        std::vector<bfa::Sf2Pick> picks;
        std::printf ("voci da copiare: %d\n", proc.soundFontPicks (picks));
        bool finished = false;
        auto make = [&] (const juce::File& f, bool sfz)
        {
            finished = false;
            proc.createSoundFont (f, sfz, [&] (juce::String m) { std::printf ("%s\n", m.toRawUTF8()); finished = true; });
            for (int i = 0; i < 400 && ! finished; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        };
        make (juce::File (sfOut), false);
        // voci scelte a mano: due preset del banco 1, il secondo rinumerato
        const auto pr = proc.presetsOfBank (0);
        for (int k : { 10, 40 })
            if (k < (int) pr.size())
                proc.addCustomVoice ({ proc.soundFontFile (0).getFullPathName(), pr[(size_t) k].bank, pr[(size_t) k].prog, juce::String (pr[(size_t) k].name), -1, -1, 0 });
        proc.setCustomNumber (1, 5, 99);
        std::printf ("voci scelte: %zu\n", proc.customVoices().size());
        make (juce::File (sfOut).getSiblingFile ("scelte.sf2"), false);
        make (juce::File (sfOut).getSiblingFile ("scelte.sfz"), true);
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
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
        if (const char* second = std::getenv ("BFA_PANEL_BUTTON2"))
        {
            // secondo tasto dentro una finestra aperta (CallOutBox): si cerca su tutto il desktop
            std::function<juce::Button* (juce::Component&)> find2 = [&] (juce::Component& c) -> juce::Button*
            {
                if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && b->getButtonText() == second) return b;
                for (auto* ch : c.getChildren()) if (auto* r = find2 (*ch)) return r;
                return nullptr;
            };
            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* b = find2 (*juce::Desktop::getInstance().getComponent (i))) { b->triggerClick(); break; }
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (6000);
        return 0;
    }
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "pannello.png"));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
    return 0;
}
