#include "PluginProcessor.h"
#include <set>
#include "PluginEditor.h"
#include "BfaStyles.h"

namespace bfa
{
const char* const triggerIds[] = { "startstop", "syncstart", "intro1", "intro2", "intro3", "vara", "varb", "varc", "vard",
                                   "fill", "break", "ending1", "ending2", "ending3", "tap" };
const Cmd triggerCmds[] = { Cmd::StartStop, Cmd::SyncStart, Cmd::Intro1, Cmd::Intro2, Cmd::Intro3, Cmd::VarA, Cmd::VarB, Cmd::VarC, Cmd::VarD,
                            Cmd::Fill, Cmd::Break, Cmd::Ending1, Cmd::Ending2, Cmd::Ending3, Cmd::TempoTap };
const int numTriggers = (int) (sizeof (triggerIds) / sizeof (triggerIds[0]));

namespace
{
const char* triggerNames[] = { "Start/Stop", "Sync start", "Intro 1", "Intro 2", "Intro 3", "Arranger A", "Arranger B", "Arranger C", "Arranger D",
                               "Fill", "Break", "Ending 1", "Ending 2", "Ending 3", "Tap tempo" };
// canali MIDI di uscita predefiniti: batteria e percussioni sul 10 (GM), poi 2-7, destra 1, sinistra 8
const int defaultChannel[NumOutParts] = { 10, 10, 2, 3, 4, 5, 6, 7, 1, 8 };

juce::String noteWithOctave (int n)
{
    return juce::String (noteName (n % 12)) + juce::String (n / 12 - 1);
}
}

juce::String partParam (const char* prefix, int part) { return juce::String (prefix) + "_" + juce::String (part); }

namespace
{
// kit di batteria presenti in GeneralUser GS (banco 128, numeri di programma GS)
const int kitProgram[] = { 0, 1, 2, 8, 16, 24, 25, 26, 32, 40, 48, 56, 127 };
const char* kitName[] = { "STANDARD 1", "STANDARD 2", "STANDARD 3", "ROOM", "POWER", "ELECTRONIC", "808/909", "DANCE", "JAZZ", "BRUSH", "ORCHESTRAL", "SFX", "CM-64/32L" };
constexpr int numKits = 13;
}

juce::StringArray voiceChoices (int part)
{
    juce::StringArray c { "DALLO STILE" };
    if (part == Drum || part == Perc)
        for (int k = 0; k < numKits; ++k) c.add (juce::String ("KIT ") + kitName[k]);
    else
        for (int i = 0; i < 128; ++i) c.add (juce::String (i + 1).paddedLeft ('0', 3) + " " + juce::String::fromUTF8 (GmSynth::gmName (i)).toUpperCase());
    return c;
}

int voiceProgram (int part, int choice)
{
    if (choice <= 0) return -1;
    if (part == Drum || part == Perc) return kitProgram[juce::jlimit (0, numKits - 1, choice - 1)];
    return juce::jlimit (0, 127, choice - 1);
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto B = [&] (const String& id, const String& name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "tempo", 1 }, "Tempo", NormalisableRange<float> (30.f, 250.f, 1.f), 100.f,
                                                  AudioParameterFloatAttributes().withLabel ("BPM")));
    B ("tempolock", "Tempo lock", false);
    B ("synchost", "Tempo dalla DAW", false);
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "transpose", 1 }, "Transpose", -12, 12, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "split", 1 }, "Split", 24, 96, 54, AudioParameterIntAttributes()
                                                    .withStringFromValueFunction ([] (int v, int) { return noteWithOctave (v); })));
    StringArray chans { "SPLIT" };
    for (int c = 1; c <= 16; ++c) chans.add ("CANALE " + String (c));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "chordch", 1 }, "Accordi da", chans, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "chordmode", 1 }, "Riconoscimento accordi", StringArray { "FINGERED", "SINGLE FINGER" }, 0));
    B ("memory", "Memoria accordo", true);
    B ("bassinv", "Basso rivoltato", false);
    B ("lower", "Sinistra suona", false);
    B ("autofill", "Auto fill", true);
    B ("internal", "Suoni interni", true);
    B ("midiout", "Uscita MIDI", true);
    auto percent = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.f)) + "%"; })
                                                  .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 100.f; });
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "master", 1 }, "Volume generale", NormalisableRange<float> (0.f, 1.f), 0.8f, percent));
    for (int p = 0; p < NumOutParts; ++p)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { partParam ("vol", p), 1 }, String ("Volume ") + partName (p), NormalisableRange<float> (0.f, 1.f), 0.8f, percent));
        l.add (std::make_unique<AudioParameterInt> (ParameterID { partParam ("ch", p), 1 }, String ("Canale MIDI ") + partName (p), 1, 16, defaultChannel[p]));
        if (p < NumParts) B (partParam ("mute", p), String ("Mute ") + partName (p), false);
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { partParam ("bank", p), 1 }, String ("Banco ") + partName (p),
                                                       StringArray { "BANCO 1", "BANCO 2", "BANCO 3", "BANCO 4" }, 0));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { partParam ("dest", p), 1 }, String ("Uscita ") + partName (p),
                                                       StringArray { "INTERNO", "MIDI", "INTERNO + MIDI" }, 0));
        if (p < NumParts)
            l.add (std::make_unique<AudioParameterChoice> (ParameterID { partParam ("voice", p), 1 }, String ("Suono ") + partName (p), voiceChoices (p), 0));
    }
    for (int t = 0; t < numTriggers; ++t) B (triggerIds[t], triggerNames[t], false);
    StringArray gm;
    for (int i = 0; i < 128; ++i) gm.add (String (i + 1).paddedLeft ('0', 3) + " " + String::fromUTF8 (GmSynth::gmName (i)).toUpperCase());
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "rightvoice", 1 }, "Suono destra", gm, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "songspeed", 1 }, "Velocita base", NormalisableRange<float> (0.5f, 1.5f, 0.01f), 1.f,
                                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.f)) + "%"; })
                                                                                 .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 100.f; })));
    for (int i = 1; i <= 8; ++i)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "reg" + String (i), 1 }, "Registrazione " + String (i), false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "regbankdown", 1 }, "Banco registrazioni precedente", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "regbankup", 1 }, "Banco registrazioni successivo", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "autonext", 1 }, "Playlist: brano dopo da solo", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "songplay", 1 }, "Base play/stop", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "songnext", 1 }, "Base successiva", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "songprev", 1 }, "Base precedente", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "songbank", 1 }, "Banco base", StringArray { "BANCO 1", "BANCO 2", "BANCO 3", "BANCO 4" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "songdest", 1 }, "Uscita base", StringArray { "INTERNO", "MIDI", "INTERNO + MIDI" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "songvol", 1 }, "Volume base", NormalisableRange<float> (0.f, 1.f), 0.8f,
                                                  AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.f)) + "%"; })
                                                                                 .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 100.f; })));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lowervoice", 1 }, "Suono sinistra", gm, 48));
    return l;
}

juce::File userRegFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MBStudio91").getChildFile ("BellafrateArranger").getChildFile ("Registrazioni");
    f.createDirectory();
    return f;
}

juce::File userSongFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MBStudio91").getChildFile ("BellafrateArranger").getChildFile ("Basi");
    f.createDirectory();
    return f;
}

juce::File userStyleFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MBStudio91").getChildFile ("BellafrateArranger").getChildFile ("Stili");
    f.createDirectory();
    return f;
}
}

using namespace bfa;

BellafrateProcessor::BellafrateProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "BELLAFRATE", createLayout())
{
    auto g = [this] (const juce::String& id) { return params.getRawParameterValue (id); };
    raw.tempo = g ("tempo"); raw.syncHost = g ("synchost"); raw.transpose = g ("transpose"); raw.split = g ("split");
    raw.chordCh = g ("chordch"); raw.chordMode = g ("chordmode"); raw.memory = g ("memory"); raw.bassInv = g ("bassinv");
    raw.lower = g ("lower"); raw.autoFill = g ("autofill"); raw.internal = g ("internal"); raw.midiOut = g ("midiout"); raw.master = g ("master");
    raw.rightVoice = g ("rightvoice"); raw.lowerVoice = g ("lowervoice");
    raw.autoNext = g ("autonext");
    for (int i = 0; i < numRegs; ++i) raw.regTrig[i] = g ("reg" + juce::String (i + 1));
    raw.regTrig[numRegs] = g ("regbankdown"); raw.regTrig[numRegs + 1] = g ("regbankup");
    // cosa entra in una registrazione: niente tasti momentanei, niente comandi delle basi, niente sincronia col DAW
    for (auto* prm : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (prm))
        {
            const auto id = wp->paramID;
            static const juce::StringArray keep { "tempo", "transpose", "split", "chordch", "chordmode", "memory", "bassinv", "lower", "autofill",
                                                  "internal", "midiout", "master", "rightvoice", "lowervoice" };
            if (keep.contains (id) || id.startsWith ("vol_") || id.startsWith ("ch_") || id.startsWith ("mute_") || id.startsWith ("dest_")
                || id.startsWith ("bank_") || id.startsWith ("voice_"))
                regParamIds.add (id);
        }
    raw.songTrig[0] = g ("songplay"); raw.songTrig[1] = g ("songnext"); raw.songTrig[2] = g ("songprev");
    raw.songSpeed = g ("songspeed"); raw.songBank = g ("songbank"); raw.songDest = g ("songdest"); raw.songLevel = g ("songvol");
    songVol.fill (100);
    songSent.fill (-1);
    for (int p = 0; p < NumOutParts; ++p)
    {
        raw.vol[(size_t) p] = g (partParam ("vol", p));
        raw.ch[(size_t) p] = g (partParam ("ch", p));
        raw.dest[(size_t) p] = g (partParam ("dest", p));
        raw.bank[(size_t) p] = g (partParam ("bank", p));
        if (p < NumParts) { raw.mute[(size_t) p] = g (partParam ("mute", p)); raw.voice[(size_t) p] = g (partParam ("voice", p)); }
    }
    lastVoice.fill (-1);
    lastDest.fill (-1);
    lastBank.fill (-1);
    for (int t = 0; t < numTriggers; ++t) raw.trig[(size_t) t] = g (triggerIds[t]);

    // MIDI Learn: banco A i comandi principali, B le variazioni, C i volumi, D le impostazioni
    midiMap.setBanks ({ juce::StringArray { "startstop", "syncstart", "fill", "break", "intro1", "ending1", "tap", "tempo" },
                        juce::StringArray { "vara", "varb", "varc", "vard", "intro2", "intro3", "ending2", "ending3" },
                        juce::StringArray { "vol_1", "vol_0", "vol_2", "vol_3", "vol_4", "vol_5", "vol_6", "vol_7" },
                        juce::StringArray { "master", "transpose", "split", "vol_8", "vol_9", "memory", "autofill", "lower" } });
    midiMap.loadDefault();

    styleVol.fill (100);
    sentVol.fill (-1);
    lastChannel.fill (0);
    loadFactoryStyles();
    rescanUserFolder();
    selectStyle (0);
    formats.registerBasicFormats();
    pad = std::make_unique<ControlSurface> (*this);
    pad->setKind (ControlSurface::Auto);    // come gli altri programmi: il controller si trova da solo
    rescanSongs();
    startTimerHz (20);

    // SoundFont: il primo nella cartella Suoni, altrimenti GeneralUser GS dentro il pacchetto
    auto soundDir = userStyleFolder().getParentDirectory().getChildFile ("Suoni");
    soundDir.createDirectory();
    auto list = soundDir.findChildFiles (juce::File::findFiles, false, "*.sf2");
    list.sort();
    if (! list.isEmpty()) loadSoundFont (list[0]);
    if (gmActive.load() == nullptr && bundledSoundFont().existsAsFile()) loadSoundFont (bundledSoundFont());
}

juce::File BellafrateProcessor::bundledSoundFont()
{
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto dir : { exe.getParentDirectory().getParentDirectory().getChildFile ("Resources"), exe.getParentDirectory(),
                      exe.getParentDirectory().getChildFile ("Resources") })
    {
        const auto f = dir.getChildFile ("GeneralUser-GS.sf2");
        if (f.existsAsFile()) return f;
    }
    return {};
}

juce::String BellafrateProcessor::rebuildSynth (std::array<juce::File, GmSynth::maxBanks> files)
{
    std::vector<std::string> paths;
    for (auto& f : files) paths.push_back (f.existsAsFile() ? f.getFullPathName().toStdString() : std::string());
    std::string err;
    auto g = GmSynth::create (paths, sr, err);
    if (g == nullptr) return juce::String::fromUTF8 (err.c_str());
    juce::String bad;
    for (int i = 1; i < GmSynth::maxBanks; ++i)
        if (! paths[(size_t) i].empty() && ! g->hasBank (i)) { bad = "BANCO " + juce::String (i + 1) + ": " + juce::String::fromUTF8 (g->bankError (i).c_str()); files[(size_t) i] = juce::File(); }
    // libera i sintetizzatori che il thread audio non usa più
    for (auto it = gmPool.begin(); it != gmPool.end();)
        if (it->get() != gmActive.load() && it->get() != gmInUse.load()) it = gmPool.erase (it); else ++it;
    gmActive.store (g.get());
    gmPool.push_back (std::move (g));
    soundFontFiles = files;
    return bad;
}

juce::String BellafrateProcessor::loadSoundFont (const juce::File& f, int bank)
{
    if (bank < 0 || bank >= GmSynth::maxBanks) return "banco non valido";
    if (bank > 0 && gmActive.load() == nullptr) return "carica prima il banco 1";
    auto files = soundFontFiles;
    files[(size_t) bank] = f;
    return rebuildSynth (files);
}

juce::String BellafrateProcessor::removeSoundFont (int bank)
{
    if (bank <= 0 || bank >= GmSynth::maxBanks) return "il banco 1 non si toglie: caricane un altro al suo posto";
    auto files = soundFontFiles;
    files[(size_t) bank] = juce::File();
    return rebuildSynth (files);
}

juce::String BellafrateProcessor::soundFontName (int bank) const
{
    if (gmActive.load() == nullptr || bank < 0 || bank >= GmSynth::maxBanks) return {};
    return soundFontFiles[(size_t) bank].existsAsFile() ? soundFontFiles[(size_t) bank].getFileNameWithoutExtension() : juce::String();
}

void BellafrateProcessor::loadFactoryStyles()
{
    for (int i = 0; i < BfaStyles::namedResourceListSize; ++i)
    {
        int size = 0;
        const char* data = BfaStyles::getNamedResource (BfaStyles::namedResourceList[i], size);
        if (data == nullptr) continue;
        juce::String name = juce::String (BfaStyles::originalFilenames[i]).upToLastOccurrenceOf (".", false, false);
        if (name.length() > 3 && juce::CharacterFunctions::isDigit (name[0]) && name[2] == '_') name = name.substring (3);
        name = name.replaceCharacter ('_', ' ');
        StyleEntry e;
        e.name = name;
        e.source = "MBSTUDIO91";
        e.style = std::make_unique<Style>();
        std::string err;
        if (loadStyle ((const uint8_t*) data, (size_t) size, name.toStdString(), *e.style, err))
            library.push_back (std::move (e));
    }
}

juce::String BellafrateProcessor::addStyleFile (const juce::File& f)
{
    for (int i = 0; i < (int) library.size(); ++i)
        if (library[(size_t) i].source == f.getFullPathName()) { selectStyle (i); return {}; }
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb)) return "impossibile leggere il file";
    StyleEntry e;
    e.name = f.getFileNameWithoutExtension();
    e.source = f.getFullPathName();
    e.style = std::make_unique<Style>();
    std::string err;
    if (! loadStyle ((const uint8_t*) mb.getData(), mb.getSize(), e.name.toStdString(), *e.style, err))
        return juce::String::fromUTF8 (err.c_str());
    library.push_back (std::move (e));
    selectStyle ((int) library.size() - 1);
    return {};
}

void BellafrateProcessor::rescanUserFolder()
{
    auto files = userStyleFolder().findChildFiles (juce::File::findFiles, true, "*.mid;*.midi;*.sty;*.prs;*.sst;*.bcs");
    files.sort();
    const int keep = current;
    for (auto& f : files)
    {
        bool known = false;
        for (auto& e : library) known = known || e.source == f.getFullPathName();
        if (known) continue;
        juce::MemoryBlock mb;
        if (! f.loadFileAsData (mb)) continue;
        StyleEntry e;
        e.name = f.getFileNameWithoutExtension();
        e.source = f.getFullPathName();
        e.style = std::make_unique<Style>();
        std::string err;
        if (loadStyle ((const uint8_t*) mb.getData(), mb.getSize(), e.name.toStdString(), *e.style, err))
            library.push_back (std::move (e));
    }
    current = keep;
}

namespace
{
bool isKaraoke (const juce::File& f) { return f.hasFileExtension ("kar"); }
}

juce::String bfa::songWildcard()
{
#if JUCE_MAC
    return "*.mid;*.midi;*.kar;*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a";
#else
    return "*.mid;*.midi;*.kar;*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg";
#endif
}

bool bfa::isAudioSong (const juce::File& f) { return f.hasFileExtension ("wav;mp3;aif;aiff;flac;ogg;m4a"); }

void BellafrateProcessor::loadAudioAsync (const juce::String& path)
{
    if (loadingPaths.contains (path)) return;
    loadingPaths.add (path);
    const double rate = sr > 0 ? sr : 44100.0;
    loader.addJob ([this, path, rate]
    {
        // decodifica tutto il file e lo porta alla frequenza della scheda (sinc a finestra): così, senza cambi
        // di velocità o tonalità, la base esce com'è, senza passare da Rubber Band
        auto clip = std::make_shared<AudioClip>();
        clip->name = juce::File (path).getFileNameWithoutExtension().toStdString();
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (juce::File (path)));
        if (r != nullptr && r->lengthInSamples > 0 && r->lengthInSamples < (juce::int64) r->sampleRate * 60 * 30)
        {
            const int len = (int) r->lengthInSamples;
            juce::AudioBuffer<float> b (2, len);
            r->read (&b, 0, len, 0, true, true);
            if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, len);
            const double ratio = r->sampleRate / rate;
            if (std::abs (ratio - 1.0) < 1e-9)
            {
                clip->left.assign (b.getReadPointer (0), b.getReadPointer (0) + len);
                clip->right.assign (b.getReadPointer (1), b.getReadPointer (1) + len);
                clip->sampleRate = r->sampleRate;
            }
            else
            {
                const int outLen = (int) std::floor (len / ratio);
                clip->left.assign ((size_t) outLen, 0.f);
                clip->right.assign ((size_t) outLen, 0.f);
                juce::WindowedSincInterpolator il, ir;
                il.process (ratio, b.getReadPointer (0), clip->left.data(), outLen, len, 0);
                ir.process (ratio, b.getReadPointer (1), clip->right.data(), outLen, len, 0);
                clip->sampleRate = rate;
            }
        }
        else clip.reset();
        const juce::ScopedLock sl (readyLock);
        ready.emplace_back (path, std::move (clip));
    });
}

void BellafrateProcessor::collectLoaded()
{
    std::vector<std::pair<juce::String, std::shared_ptr<AudioClip>>> got;
    {
        const juce::ScopedLock sl (readyLock);
        got.swap (ready);
    }
    for (auto& [path, clip] : got)
    {
        loadingPaths.removeString (path);
        for (int i = 0; i < (int) songs.size(); ++i)
        {
            auto& e = songs[(size_t) i];
            if (e.path != path) continue;
            e.clip = clip;
            if (i != loadingIndex) continue;
            loadingIndex = -1;
            if (clip == nullptr) { curSong = -1; playWhenLoaded = false; break; }   // file non leggibile
            wantedClip.store (clip.get());
            if (std::exchange (playWhenLoaded, false)) sendSongCommand (SongCmd::PlayStop);
        }
    }
}

void BellafrateProcessor::releaseUnusedClips()
{
    // tiene in memoria solo la base scelta, quella che suona e la prossima della playlist
    juce::String next;
    if (playPos >= 0 && playPos + 1 < playlistPaths.size()) next = playlistPaths[playPos + 1];
    for (int i = 0; i < (int) songs.size(); ++i)
    {
        auto& e = songs[(size_t) i];
        if (e.clip == nullptr || i == curSong || e.path == next) continue;
        if (e.clip.get() == shown.clipInUse.load() || e.clip.get() == wantedClip.load()) continue;
        e.clip.reset();
    }
    if (next.isNotEmpty() && isAudioSong (juce::File (next)))
        for (auto& e : songs)
            if (e.path == next && e.clip == nullptr) loadAudioAsync (next);   // prepara la successiva
}

void BellafrateProcessor::rescanSongs()
{
    auto files = userSongFolder().findChildFiles (juce::File::findFiles, true, songWildcard());
    files.sort();
    for (auto& f : files)
    {
        bool known = false;
        for (auto& e : songs) known = known || e.path == f.getFullPathName();
        if (! known) { SongEntry e; e.name = f.getFileNameWithoutExtension(); e.path = f.getFullPathName(); songs.push_back (std::move (e)); }
    }
}

juce::String BellafrateProcessor::addSongFile (const juce::File& f)
{
    int idx = -1;
    for (int i = 0; i < (int) songs.size(); ++i) if (songs[(size_t) i].path == f.getFullPathName()) idx = i;
    if (idx < 0) { SongEntry e; e.name = f.getFileNameWithoutExtension(); e.path = f.getFullPathName(); songs.push_back (std::move (e)); idx = (int) songs.size() - 1; }
    selectSong (idx);
    return curSong == idx ? juce::String() : juce::String ("file non leggibile o senza note");
}

namespace
{
void markAudio (bfa::SongEntry& e) { e.audio = isAudioSong (juce::File (e.path)); }
}

void BellafrateProcessor::selectSong (int index)
{
    if (index < 0 || index >= (int) songs.size()) return;
    auto& e = songs[(size_t) index];
    markAudio (e);
    if (e.audio)
    {
        curSong = index;
        wantedSong.store (nullptr);
        playWhenLoaded = false;
        if (e.clip != nullptr) { loadingIndex = -1; wantedClip.store (e.clip.get()); return; }
        wantedClip.store (nullptr);   // la base di prima si ferma subito
        loadingIndex = index;
        loadAudioAsync (e.path);
        return;
    }
    if (e.song == nullptr)       // le basi si leggono quando servono
    {
        juce::MemoryBlock mb;
        if (! juce::File (e.path).loadFileAsData (mb)) return;
        auto sg = std::make_unique<Song>();
        std::string err;
        if (! loadSong ((const uint8_t*) mb.getData(), mb.getSize(), e.name.toStdString(), isKaraoke (juce::File (e.path)), *sg, err)) return;
        e.song = std::move (sg);
    }
    curSong = index;
    loadingIndex = -1;
    wantedClip.store (nullptr);
    wantedSong.store (e.song.get());
}

juce::String BellafrateProcessor::exportStyle (const juce::File& f, StyleFormat fmt)
{
    if (current < 0 || current >= (int) library.size() || library[(size_t) current].style == nullptr) return "nessuno stile scelto";
    std::vector<uint8_t> bytes;
    std::string err;
    if (! writeStyle (*library[(size_t) current].style, fmt, bytes, err)) return juce::String (err);
    // si rilegge subito: se il nostro lettore non lo capisce, non lo capirà nessuno
    Style check;
    if (! loadStyle (bytes.data(), bytes.size(), "verifica", check, err)) return "file scritto male: " + juce::String (err);
    if (! f.replaceWithData (bytes.data(), bytes.size())) return "non riesco a scrivere il file";
    return {};
}

juce::String BellafrateProcessor::buildStyleFromClips (const juce::Array<juce::File>& files, const juce::String& name, bool& ok)
{
    ok = false;
    std::vector<StyleClip> clips;
    for (auto& f : files)
    {
        juce::MemoryBlock mb;
        if (! f.loadFileAsData (mb)) continue;
        clips.push_back ({ f.getFileName().toStdString(), std::vector<uint8_t> ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize()) });
    }
    Style st;
    std::vector<std::string> log;
    std::string err;
    if (! buildStyle (clips, name.toStdString(), st, log, err)) return juce::String::fromUTF8 (err.c_str());
    std::vector<uint8_t> bytes;
    if (! writeStyle (st, StyleFormat::Sff1, bytes, err)) return juce::String::fromUTF8 (err.c_str());
    const auto out = userStyleFolder().getChildFile (juce::File::createLegalFileName (name) + ".sty");
    if (! out.replaceWithData (bytes.data(), bytes.size())) return "non riesco a scrivere " + out.getFileName();
    // stesso file già in libreria (stile ricostruito): si rilegge da capo
    for (int i = 0; i < (int) library.size(); ++i)
        if (library[(size_t) i].source == out.getFullPathName()) { library.erase (library.begin() + i); if (current >= i) current = juce::jmax (0, current - 1); break; }
    const auto e2 = addStyleFile (out);
    if (e2.isNotEmpty()) return e2;
    ok = true;
    int sections = 0;
    for (auto& sc : st.secs) sections += sc.present;
    juce::String r;
    r << out.getFileName() << ": " << (int) clips.size() << " clip, " << sections << " sezioni";
    int skipped = 0;
    for (auto& l : log) skipped += juce::String (l).contains ("saltat");
    if (skipped > 0) r << ", " << skipped << " file o note saltati (vedi Stili/" << juce::File::createLegalFileName (name) << ".txt)";
    juce::String text;
    for (auto& l : log) text << juce::String::fromUTF8 (l.c_str()) << "\n";
    userStyleFolder().getChildFile (juce::File::createLegalFileName (name) + ".txt").replaceWithText (text);
    return r;
}

void BellafrateProcessor::storeRegistration (int i)
{
    if (i < 0 || i >= numRegs) return;
    auto& r = regs[(size_t) i];
    r.used = true;
    r.values.clear();
    for (auto& id : regParamIds)
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (params.getParameter (id)))
            r.values.set (juce::Identifier (id), prm->convertFrom0to1 (prm->getValue()));
    if (current >= 0 && current < (int) library.size())
    {
        r.styleSource = library[(size_t) current].source;
        r.styleName = library[(size_t) current].name;
    }
    const int mv = shown.mainVar.load() - MainA;
    r.mainVar = mv >= 0 && mv < 4 ? mv : -1;
    r.name = r.styleName;
    lastReg = i;
    regDirty = true;
    regsChanged();
}

void BellafrateProcessor::clearRegistration (int i)
{
    if (i < 0 || i >= numRegs) return;
    regs[(size_t) i] = {};
    if (lastReg == i) lastReg = -1;
    regDirty = true;
    regsChanged();
}

void BellafrateProcessor::recallRegistration (int i)
{
    if (i < 0 || i >= numRegs || ! regs[(size_t) i].used) return;
    const auto& r = regs[(size_t) i];
    // prima lo stile (porta il suo tempo), poi i valori salvati, che vincono
    for (int k = 0; k < (int) library.size(); ++k)
        if (library[(size_t) k].source == r.styleSource && library[(size_t) k].name == r.styleName)
        {
            if (k != current) selectStyle (k);
            break;
        }
    for (auto& v : r.values)
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (params.getParameter (v.name.toString())))
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (double) v.value));
    if (r.mainVar >= 0) sendCommand ((Cmd) ((int) Cmd::VarA + r.mainVar));
    lastReg = i;
    regsChanged();
}

juce::XmlElement BellafrateProcessor::regBankToXml() const
{
    juce::XmlElement x ("BFAREG");
    x.setAttribute ("version", 1);
    for (int i = 0; i < numRegs; ++i)
    {
        const auto& r = regs[(size_t) i];
        if (! r.used) continue;
        auto* e = x.createNewChildElement ("REG");
        e->setAttribute ("index", i + 1);
        e->setAttribute ("name", r.name);
        e->setAttribute ("styleSource", r.styleSource);
        e->setAttribute ("style", r.styleName);
        e->setAttribute ("var", r.mainVar);
        for (auto& v : r.values)
        {
            auto* pv = e->createNewChildElement ("PARAM");
            pv->setAttribute ("id", v.name.toString());
            pv->setAttribute ("value", (double) v.value);
        }
    }
    return x;
}

void BellafrateProcessor::regBankFromXml (const juce::XmlElement& x)
{
    for (auto& r : regs) r = {};
    for (auto* e : x.getChildWithTagNameIterator ("REG"))
    {
        const int i = e->getIntAttribute ("index") - 1;
        if (i < 0 || i >= numRegs) continue;
        auto& r = regs[(size_t) i];
        r.used = true;
        r.name = e->getStringAttribute ("name");
        r.styleSource = e->getStringAttribute ("styleSource");
        r.styleName = e->getStringAttribute ("style");
        r.mainVar = e->getIntAttribute ("var", -1);
        for (auto* pv : e->getChildWithTagNameIterator ("PARAM"))
            r.values.set (juce::Identifier (pv->getStringAttribute ("id")), pv->getDoubleAttribute ("value"));
    }
    lastReg = -1;
}

juce::Array<juce::File> BellafrateProcessor::regBankFiles() const
{
    auto files = userRegFolder().findChildFiles (juce::File::findFiles, false, "*.bfareg");
    files.sort();
    return files;
}

bool BellafrateProcessor::saveRegBank (const juce::File& f)
{
    if (! regBankToXml().writeTo (f)) return false;
    regBank = f;
    regDirty = false;
    regsChanged();
    return true;
}

bool BellafrateProcessor::loadRegBank (const juce::File& f)
{
    auto x = juce::XmlDocument::parse (f);
    if (x == nullptr || ! x->hasTagName ("BFAREG")) return false;
    regBankFromXml (*x);
    regBank = f;
    regDirty = false;
    regsChanged();
    return true;
}

void BellafrateProcessor::newRegBank()
{
    for (auto& r : regs) r = {};
    regBank = juce::File();
    lastReg = -1;
    regDirty = false;
    regsChanged();
}

void BellafrateProcessor::stepRegBank (int delta)
{
    const auto files = regBankFiles();
    if (files.isEmpty()) return;
    int at = files.indexOf (regBank);
    at = at < 0 ? (delta > 0 ? 0 : files.size() - 1) : juce::jlimit (0, files.size() - 1, at + delta);
    if (files[at] != regBank) loadRegBank (files[at]);
}

BellafrateProcessor::VoiceInfo BellafrateProcessor::voiceInfo (int part) const
{
    VoiceInfo v;
    const auto* gm = gmActive.load();
    if (gm == nullptr || part < 0 || part >= NumOutParts) return v;
    const bool drums = part == Drum;     // le percussioni sono batteria solo se lo stile sceglie un banco batteria
    int msb = drums ? 127 : 0, lsb = 0, prog = -1;
    const int choice = part < NumParts ? juce::roundToInt (params.getRawParameterValue (partParam ("voice", part))->load()) : 0;
    if (part == Right || part == Lower)
        prog = voiceProgram (Bass, juce::roundToInt (params.getRawParameterValue (part == Right ? "rightvoice" : "lowervoice")->load()) + 1);
    else if (choice > 0)
        prog = voiceProgram (part, choice);
    else if (current >= 0 && current < (int) library.size() && library[(size_t) current].style != nullptr)
    {
        v.fromStyle = true;
        for (auto& c : library[(size_t) current].style->setup[(size_t) part])
        {
            if (c.status == 0xb0 && c.d1 == 0) msb = c.d2;
            if (c.status == 0xb0 && c.d1 == 32) lsb = c.d2;
            if (c.status == 0xc0) prog = c.d1;
        }
    }
    if (prog < 0) return v;
    const bool drumBank = drums || GmSynth::isDrumBank (msb);
    const int slot = juce::roundToInt (params.getRawParameterValue (partParam ("bank", part))->load());
    const auto m = gm->match (gm->hasBank (slot) ? slot : 0, drumBank && ! GmSynth::isDrumBank (msb) ? 127 : msb, lsb, prog, drumBank);
    v.msb = msb; v.lsb = lsb; v.prog = prog;
    v.quality = (int) m.quality;
    v.preset = juce::String::fromUTF8 (m.name);
    v.rule = m.rule;
    v.slot = m.slot; v.sfBank = m.bank; v.sfProg = m.prog;
    return v;
}

int BellafrateProcessor::soundFontPicks (std::vector<Sf2Pick>& picks) const
{
    picks.clear();
    const auto* gm = gmActive.load();
    if (gm == nullptr) return 0;
    std::set<std::pair<int, int>> seen;     // (bank, prog) nel nuovo file
    auto pick = [&] (int slot, int msb, int lsb, int prog, bool drumPart)
    {
        if (prog < 0) return;
        const bool drums = drumPart || GmSynth::isDrumBank (msb);
        const auto m = gm->match (gm->hasBank (slot) ? slot : 0, drums && ! GmSynth::isDrumBank (msb) ? 127 : msb, lsb, prog, drums);
        if (m.quality == GmSynth::None || m.slot < 0 || ! seen.insert ({ m.bank, m.prog }).second) return;
        picks.push_back ({ soundFontFiles[(size_t) m.slot].getFullPathName().toStdString(), m.bank, m.prog });
    };
    auto valueOf = [] (const juce::NamedValueSet* vals, const juce::RangedAudioParameter* prm, const juce::String& id)
    {
        if (vals != nullptr && vals->contains (juce::Identifier (id))) return (float) (double) (*vals)[juce::Identifier (id)];
        return prm != nullptr ? prm->convertFrom0to1 (prm->getValue()) : 0.f;
    };
    // uno "stato": lo stile e i valori dei parametri (quelli attuali, o quelli di una registrazione)
    auto collect = [&] (const Style* st, const juce::NamedValueSet* vals)
    {
        auto get = [&] (const juce::String& id) { return juce::roundToInt (valueOf (vals, dynamic_cast<juce::RangedAudioParameter*> (params.getParameter (id)), id)); };
        if (st != nullptr)
            for (auto& v : collectVoices (*st))
                if (get (partParam ("voice", v.part)) == 0) pick (get (partParam ("bank", v.part)), v.msb, v.lsb, v.prog, v.part == Drum);
        for (int p = 0; p < NumParts; ++p)
            if (const int c = get (partParam ("voice", p)); c > 0) pick (get (partParam ("bank", p)), p == Drum ? 127 : 0, 0, voiceProgram (p, c), p == Drum);
        pick (get (partParam ("bank", Right)), 0, 0, get ("rightvoice"), false);
        pick (get (partParam ("bank", Lower)), 0, 0, get ("lowervoice"), false);
    };
    collect (current >= 0 && current < (int) library.size() ? library[(size_t) current].style.get() : nullptr, nullptr);
    for (auto& r : regs)
    {
        if (! r.used) continue;
        const Style* st = nullptr;
        for (auto& e : library) if (e.source == r.styleSource && e.name == r.styleName) st = e.style.get();
        collect (st, &r.values);
    }
    pick (0, 0, 0, 0, false);       // riserve: pianoforte e kit standard
    pick (0, 127, 0, 0, true);
    return (int) picks.size();
}

std::vector<GmSynth::Preset> BellafrateProcessor::presetsOfBank (int slot) const
{
    const auto* gm = gmActive.load();
    if (gm == nullptr || ! gm->hasBank (slot)) return {};
    return gm->presets (slot);
}

void BellafrateProcessor::addCustomVoice (const CustomVoice& v)
{
    for (auto& c : custom) if (c.file == v.file && c.bank == v.bank && c.prog == v.prog) return;   // già scelta
    custom.push_back (v);
    customChanged();
}

void BellafrateProcessor::removeCustomVoice (int i)
{
    if (i < 0 || i >= (int) custom.size()) return;
    custom.erase (custom.begin() + i);
    customChanged();
}

void BellafrateProcessor::clearCustomVoices()
{
    custom.clear();
    customChanged();
}

void BellafrateProcessor::setCustomNumber (int i, int bank, int prog)
{
    if (i < 0 || i >= (int) custom.size()) return;
    auto& c = custom[(size_t) i];
    c.newBank = bank == c.bank && prog == c.prog ? -1 : juce::jlimit (0, 16383, bank);
    c.newProg = bank == c.bank && prog == c.prog ? -1 : juce::jlimit (0, 127, prog);
    customChanged();
}

int BellafrateProcessor::addVoicesInUse()
{
    std::vector<Sf2Pick> picks;
    soundFontPicks (picks);
    const size_t before = custom.size();
    for (auto& pk : picks)
    {
        CustomVoice v;
        v.file = juce::String (pk.file);
        v.bank = pk.bank;
        v.prog = pk.prog;
        for (int sl = 0; sl < GmSynth::maxBanks; ++sl)
            if (soundFontFiles[(size_t) sl].getFullPathName() == v.file)
            {
                v.slot = sl;
                for (auto& pr : presetsOfBank (sl)) if (pr.bank == v.bank && pr.prog == v.prog) v.name = juce::String::fromUTF8 (pr.name.c_str());
                break;
            }
        bool dup = false;
        for (auto& c : custom) dup = dup || (c.file == v.file && c.bank == v.bank && c.prog == v.prog);
        if (! dup) custom.push_back (v);
    }
    customChanged();
    return (int) (custom.size() - before);
}

void BellafrateProcessor::createSoundFont (const juce::File& out, bool sfz, std::function<void (juce::String)> done)
{
    std::vector<Sf2Pick> picks;
    if (! custom.empty())
        for (auto& c : custom) picks.push_back ({ c.file.toStdString(), c.bank, c.prog, c.newBank, c.newProg });
    else soundFontPicks (picks);
    if (picks.empty()) { done ("nessuna voce da copiare: carica prima un SoundFont"); return; }
    const auto name = out.getFileNameWithoutExtension().toStdString();
    loader.addJob ([picks, out, name, done, sfz]
    {
        Sf2SubsetReport rep;
        std::string err;
        juce::String msg;
        // SFZ: una cartella con il nome scelto, dentro un .sfz per voce e i WAV in samples/
        const auto target = sfz ? out.getParentDirectory().getChildFile (out.getFileNameWithoutExtension()) : out;
        const bool ok = sfz ? writeSfz (picks, target.getFullPathName().toStdString(), rep, err)
                            : writeSf2Subset (picks, target.getFullPathName().toStdString(), name, rep, err);
        if (ok)
            msg << "CREATO " << target.getFileName() << (sfz ? " (CARTELLA SFZ)" : "") << ": " << rep.presets << " VOCI, "
                << juce::String (rep.megabytes, 1) << " MB"
                << (rep.missing.empty() ? juce::String() : juce::String (", ") + juce::String ((int) rep.missing.size()) + " NON TROVATE");
        else msg << (sfz ? "SFZ NON CREATO: " : "SOUNDFONT NON CREATO: ") << juce::String (err);
        juce::MessageManager::callAsync ([done, msg] { done (msg); });
    });
}

juce::File BellafrateProcessor::writeSoundReport() const
{
    const char* q[] = { "SOSTITUITO", "PROBABILE", "ESATTO" };
    juce::String t;
    t << "Bellafrate Arranger - corrispondenza delle voci\n";
    if (current >= 0 && current < (int) library.size()) t << "Stile: " << library[(size_t) current].name << "\n";
    t << "\nParte        chiesta (MSB/LSB/PC)   suona\n";
    const char* names[NumOutParts] = { "PERCUSSIONI", "BATTERIA", "BASSO", "ACCORDI 1", "ACCORDI 2", "PAD", "FRASE 1", "FRASE 2", "DESTRA", "SINISTRA" };
    for (int p = 0; p < NumOutParts; ++p)
    {
        const auto v = voiceInfo (p);
        t << juce::String (names[p]).paddedRight (' ', 13);
        if (v.prog < 0) { t << "-\n"; continue; }
        t << (juce::String (v.msb) + "/" + juce::String (v.lsb) + "/" + juce::String (v.prog)).paddedRight (' ', 23)
          << v.preset << "  [banco " << (v.slot + 1) << ", bank " << v.sfBank << ", prog " << v.sfProg << "]  "
          << (v.quality >= 0 ? q[v.quality] : "NESSUNO") << " (" << v.rule << ")" << (v.fromStyle ? "" : "  scelto nel pannello") << "\n";
    }
    if (const auto* gm = gmActive.load())
        for (int b = 0; b < GmSynth::maxBanks; ++b)
        {
            if (! gm->hasBank (b)) continue;
            t << "\nBanco " << (b + 1) << ": " << soundFontFiles[(size_t) b].getFileName() << " - " << (int) gm->presets (b).size() << " preset, numerazione "
              << (gm->wideBanks (b) ? "a 14 bit (MSB*128+LSB)" : "banchi 0-128 (XG/GS)") << "\nbank\tprog\tnome\n";
            for (auto& pr : gm->presets (b)) t << pr.bank << "\t" << pr.prog << "\t" << juce::String::fromUTF8 (pr.name.c_str()) << "\n";
        }
    auto f = userStyleFolder().getParentDirectory().getChildFile ("Report-suoni.txt");
    f.replaceWithText (t);
    return f;
}

void BellafrateProcessor::timerCallback()
{
    collectLoaded();
    releaseUnusedClips();
    if (const int r = regRequest.exchange (-1); r >= 0) recallRegistration (r);
    if (const int d = regBankRequest.exchange (0); d != 0) stepRegBank (d);
    // fine di una base: si prepara la successiva della playlist e, con AUTO, parte
    if (const int e = shown.songEnds.load(); e != seenEnds)
    {
        seenEnds = e;
        if (playPos >= 0 && playPos + 1 < playlistPaths.size())
            playlistSelect (playPos + 1, raw.autoNext->load() > 0.5f);
    }
    if (const int d = stepRequest.exchange (0); d != 0) playlistStep (d);
}

void BellafrateProcessor::playlistAdd (const juce::File& f)
{
    if (! f.existsAsFile()) return;
    playlistPaths.add (f.getFullPathName());
    playlistChanged();
}

void BellafrateProcessor::playlistRemove (int i)
{
    if (i < 0 || i >= playlistPaths.size()) return;
    playlistPaths.remove (i);
    if (playPos == i) playPos = -1;
    else if (playPos > i) --playPos;
    playlistChanged();
}

void BellafrateProcessor::playlistMove (int i, int delta)
{
    const int j = i + delta;
    if (i < 0 || j < 0 || i >= playlistPaths.size() || j >= playlistPaths.size()) return;
    playlistPaths.move (i, j);
    if (playPos == i) playPos = j;
    else if (playPos == j) playPos = i;
    playlistChanged();
}

void BellafrateProcessor::playlistClear()
{
    playlistPaths.clear();
    playPos = -1;
    playlistChanged();
}

void BellafrateProcessor::playlistSelect (int i, bool play)
{
    if (i < 0 || i >= playlistPaths.size()) return;
    const bool wasPlaying = shown.songPlaying.load();
    if (wasPlaying && ! play) sendSongCommand (SongCmd::Stop);
    if (addSongFile (juce::File (playlistPaths[i])).isNotEmpty()) return;
    playPos = i;
    if (play && loadingIndex >= 0) playWhenLoaded = true;      // base audio ancora in decodifica
    else if (play) sendSongCommand (SongCmd::PlayStop);   // il cambio di base ferma la vecchia, il comando fa partire la nuova
    playlistChanged();
}

void BellafrateProcessor::playlistStep (int delta)
{
    if (playlistPaths.isEmpty()) return;
    const int to = playPos < 0 ? 0 : juce::jlimit (0, playlistPaths.size() - 1, playPos + delta);
    if (to == playPos) return;
    playlistSelect (to, shown.songPlaying.load());
}

bool BellafrateProcessor::savePlaylist (const juce::File& f) const
{
    juce::String text ("#EXTM3U\n");
    for (auto& p : playlistPaths) text << p << "\n";
    return f.replaceWithText (text, false, false, "\n");
}

int BellafrateProcessor::loadPlaylist (const juce::File& f)
{
    // .m3u: una riga per file, percorsi assoluti o relativi alla cartella della playlist
    juce::StringArray lines;
    lines.addLines (f.loadFileAsString());
    playlistPaths.clear();
    playPos = -1;
    for (auto l : lines)
    {
        l = l.trim();
        if (l.isEmpty() || l.startsWithChar ('#')) continue;
        const juce::File song = juce::File::isAbsolutePath (l) ? juce::File (l) : f.getParentDirectory().getChildFile (l);
        if (song.existsAsFile()) playlistPaths.add (song.getFullPathName());
    }
    playlistChanged();
    return playlistPaths.size();
}

void BellafrateProcessor::selectStyle (int index)
{
    if (index < 0 || index >= (int) library.size()) return;
    current = index;
    const Style* s = library[(size_t) index].style.get();
    wanted.store (s);
    if (! (params.getRawParameterValue ("tempolock")->load() > 0.5f))
        if (auto* t = params.getParameter ("tempo"))
            t->setValueNotifyingHost (t->convertTo0to1 ((float) juce::jlimit (30.0, 250.0, s->tempo)));
}

void BellafrateProcessor::sendCommand (Cmd c)
{
    const auto scope = cmdFifo.write (1);
    if (scope.blockSize1 > 0) cmdBuf[(size_t) scope.startIndex1] = (int) c;
    else if (scope.blockSize2 > 0) cmdBuf[(size_t) scope.startIndex2] = (int) c;
}

bool BellafrateProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BellafrateProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    sounds.prepare (sampleRate);
    if (auto* g = gmActive.load(); g != nullptr && std::abs (g->sampleRate() - sampleRate) > 1.0)
        rebuildSynth (soundFontFiles);     // FluidSynth lavora alla frequenza con cui è stato creato
    lastGm = nullptr;
    sentVol.fill (-1);
    outBuf.ensureSize (32768);
    audioPlayer.prepare (sampleRate, juce::jmax (getBlockSize(), 512));
}

Settings BellafrateProcessor::readSettings() const noexcept
{
    Settings s;
    s.split = iv (raw.split);
    s.chordChannel = iv (raw.chordCh);
    s.chordMode = iv (raw.chordMode) == 1 ? ChordMode::Single : ChordMode::Fingered;
    s.memory = on (raw.memory);
    s.bassInversion = on (raw.bassInv);
    s.lowerOn = on (raw.lower);
    s.autoFill = on (raw.autoFill);
    s.transpose = iv (raw.transpose);
    for (int p = 0; p < NumParts; ++p) s.mute[(size_t) p] = on (raw.mute[(size_t) p]);
    return s;
}

void BellafrateProcessor::pollTriggers (int sample) noexcept
{
    for (int t = 0; t < numTriggers; ++t)
    {
        const bool v = on (raw.trig[(size_t) t]);
        if (v && ! lastTrigger[(size_t) t]) engine.command (triggerCmds[t], sample, sink);
        lastTrigger[(size_t) t] = v;
    }
    for (int t = 0; t < numRegs + 2; ++t)
    {
        const bool v = raw.regTrig[t]->load() > 0.5f;
        if (v && ! lastRegTrig[(size_t) t])
        {
            if (t < numRegs) regRequest.store (t);
            else regBankRequest.fetch_add (t == numRegs ? -1 : 1);
        }
        lastRegTrig[(size_t) t] = v;
    }
    for (int t = 0; t < 3; ++t)
    {
        const bool v = raw.songTrig[t]->load() > 0.5f;
        if (v && ! lastSongTrig[(size_t) t])
        {
            if (t == 0 && audioPlayer.clip() != nullptr) audioPlayer.toggle();
            else if (t == 0) player.command (SongCmd::PlayStop, sample, sink);
            else stepRequest.fetch_add (t == 1 ? 1 : -1);
        }
        lastSongTrig[(size_t) t] = v;
    }
}

void BellafrateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    buffer.clear();
    sink.n = 0;

    midiMap.process (midi);
    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    const bool internalOn = on (raw.internal), midiOn = on (raw.midiOut);
    auto& out = outBuf;     // il MIDI che entra non esce così com'è: l'uscita si ricostruisce qui
    out.clear();
    GmSynth* gm = gmActive.load();
    gmInUse.store (gm);
    if (gm != lastGm) { lastGm = gm; lastRightVoice = lastLowerVoice = -1; lastVoice.fill (-1); lastBank.fill (-1); sentVol.fill (-1); lastSongBank = -1; songSent.fill (-1); }
    if (gm != nullptr && iv (raw.songBank) != lastSongBank) { lastSongBank = iv (raw.songBank); gm->setSongBank (gm->hasBank (lastSongBank) ? lastSongBank : 0); }
    if (gm != nullptr)
        for (int part = 0; part < NumOutParts; ++part)
        {
            const int b = iv (raw.bank[(size_t) part]);
            if (b != lastBank[(size_t) part]) { lastBank[(size_t) part] = b; gm->setBank (part, gm->hasBank (b) ? b : 0); }
        }
    if (! internalOn && lastInternal) { sounds.panic(); if (gm != nullptr) gm->panic(); }
    if (! midiOn && lastMidiOn)
        for (int c = 1; c <= 16; ++c) out.addEvent (juce::MidiMessage::allNotesOff (c), 0);
    lastInternal = internalOn;

    if (panicRequested.exchange (false))
    {
        engine.panic (0, sink);
        player.command (SongCmd::Stop, 0, sink);
        audioPlayer.stop();
        sounds.panic();
        if (gm != nullptr) gm->panic();
        sink.n = 0;
        midi.clear();
        for (int c = 1; c <= 16; ++c)
        {
            out.addEvent (juce::MidiMessage::allSoundOff (c), 0);
            out.addEvent (juce::MidiMessage::allNotesOff (c), 0);
            out.addEvent (juce::MidiMessage::controllerEvent (c, 64, 0), 0);
        }
    }

    if (const Style* w = wanted.load(); w != engine.style())
    {
        engine.setStyle (w);
        if (engine.status().playing) engine.sendSetup (0, sink);   // cambio di stile al volo: arrivano subito i suoi suoni
    }
    engine.setSettings (readSettings());

    double bpm = raw.tempo->load();
    if (on (raw.syncHost))
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto hb = pos->getBpm()) bpm = *hb;
    shown.bpm = bpm;

    pollTriggers (0);
    {
        if (const Song* ws = wantedSong.load(); ws != player.song()) player.setSong (ws, 0, sink);
        audioPlayer.setClip (wantedClip.load());
        auto run = [this] (int v)
        {
            if (v >= 100)
            {
                // una base che parte ferma l'arranger
                const bool songOn = player.playing() || audioPlayer.playing();
                if (v == (int) SongCmd::PlayStop && ! songOn && engine.status().playing) engine.command (Cmd::Stop, 0, sink);
                if (audioPlayer.clip() != nullptr)
                {
                    if (v == (int) SongCmd::PlayStop) audioPlayer.toggle();
                    else if (v == (int) SongCmd::Pause) audioPlayer.pause();
                    else if (v == (int) SongCmd::Stop) audioPlayer.stop();
                    else if (v == (int) SongCmd::Rewind) audioPlayer.rewind();
                }
                else player.command ((SongCmd) v, 0, sink);
                return;
            }
            if ((v == (int) Cmd::StartStop || v == (int) Cmd::Start) && ! engine.status().playing)
            {
                if (player.playing()) player.command (SongCmd::Stop, 0, sink);
                audioPlayer.stop();
            }
            engine.command ((Cmd) v, 0, sink);
        };
        const auto scope = cmdFifo.read (cmdFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) run (cmdBuf[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) run (cmdBuf[(size_t) (scope.startIndex2 + i)]);
    }

    int done = 0;
    for (const auto meta : midi)
    {
        const int pos = juce::jlimit (0, n, meta.samplePosition);
        if (pos > done) { engine.run (done, pos, sr, bpm, sink); done = pos; }
        const auto m = meta.getMessage();
        if (m.isSysEx() || m.isMetaEvent()) continue;
        if (m.isAllSoundOff() || m.isResetAllControllers()) { engine.panic (pos, sink); sounds.panic(); if (gm != nullptr) gm->panic(); continue; }
        engine.midiIn (m.getRawData(), m.getRawDataSize(), juce::jmin (pos, n - 1), sink);
    }
    if (done < n) engine.run (done, n, sr, bpm, sink);
    player.run (0, n, sr, (double) raw.songSpeed->load(), iv (raw.transpose), sink);
    if (engine.tempoFromTap() > 0) shown.tapBpm = engine.tempoFromTap();

    // ordina gli eventi per campione (ordinamento per inserimento: stabile e senza allocazioni)
    for (int i = 1; i < sink.n; ++i)
    {
        const auto e = sink.ev[(size_t) i];
        int k = i - 1;
        while (k >= 0 && sink.ev[(size_t) k].sample > e.sample) { sink.ev[(size_t) (k + 1)] = sink.ev[(size_t) k]; --k; }
        sink.ev[(size_t) (k + 1)] = e;
    }

    // uscita di ogni parte: interno, MIDI o tutte e due (sotto i due interruttori generali)
    bool toInt[NumOutParts], toMidi[NumOutParts];
    for (int part = 0; part < NumOutParts; ++part)
    {
        const int d = iv (raw.dest[(size_t) part]);
        toInt[part] = internalOn && d != DestMidi;
        toMidi[part] = midiOn && d != DestInternal;
        const int prev = lastDest[(size_t) part];
        if (prev >= 0 && prev != d)
        {
            // la parte smette di andare da una parte: spegne le sue note lì
            if (d == DestMidi) { const uint8_t off[3] = { 0xb0, 123, 0 }; if (gm != nullptr) gm->handle (part, off, 3); else sounds.handle (part, off, 3); }
            if (d == DestInternal && midiOn) out.addEvent (juce::MidiMessage::allNotesOff (juce::jlimit (1, 16, iv (raw.ch[(size_t) part]))), 0);
            sentVol[(size_t) part] = -1;
        }
        lastDest[(size_t) part] = d;
    }

    // volumi: guadagno per i suoni di prova, CC 7 scalato per FluidSynth e per l'uscita MIDI
    for (int part = 0; part < NumOutParts; ++part)
    {
        const float v = raw.vol[(size_t) part]->load();
        sounds.setPartGain (part, v / 0.8f);
        const int ch = juce::jlimit (1, 16, iv (raw.ch[(size_t) part]));
        if (lastChannel[(size_t) part] != 0 && lastChannel[(size_t) part] != ch && midiOn)
            out.addEvent (juce::MidiMessage::allNotesOff (lastChannel[(size_t) part]), 0);
        lastChannel[(size_t) part] = ch;
        const int cc = juce::jlimit (0, 127, juce::roundToInt (styleVol[(size_t) part] * v / 0.8f));
        if (cc != sentVol[(size_t) part])
        {
            if (toMidi[part]) out.addEvent (juce::MidiMessage::controllerEvent (ch, 7, cc), 0);
            if (gm != nullptr) { const uint8_t b[3] = { 0xb0, 7, (uint8_t) cc }; gm->handle (part, b, 3); }
        }
        sentVol[(size_t) part] = cc;
    }
    sounds.setMaster (raw.master->load() * 0.7f);
    if (gm != nullptr) gm->setMaster (raw.master->load() * 1.1f);
    if (player.playing())
        for (int c = 0; c < 16; ++c)
        {
            const int cc = juce::jlimit (0, 127, juce::roundToInt (songVol[(size_t) c] * raw.songLevel->load() / 0.8f));
            if (cc == songSent[(size_t) c]) continue;
            songSent[(size_t) c] = cc;
            const uint8_t b[3] = { 0xb0, 7, (uint8_t) cc };
            const int sd = iv (raw.songDest);
            if (gm != nullptr && internalOn && sd != DestMidi) gm->handle (SongBase + c, b, 3);
            if (midiOn && sd != DestInternal) out.addEvent (juce::MidiMessage::controllerEvent (c + 1, 7, cc), 0);
        }

    // suoni scelti nel pannello: destra, sinistra e parti dello stile con il suono cambiato
    const Style* curStyle = engine.style();
    if (curStyle != lastStyle) { lastStyle = curStyle; lastVoice.fill (-1); }
    auto sendProgram = [&] (int part, int msb, int prog)
    {
        if (gm != nullptr) gm->program (part, msb, prog);
        if (toMidi[part])
        {
            const int ch = lastChannel[(size_t) part];
            out.addEvent (juce::MidiMessage::controllerEvent (ch, 0, msb), 0);
            out.addEvent (juce::MidiMessage::controllerEvent (ch, 32, 0), 0);
            out.addEvent (juce::MidiMessage::programChange (ch, prog), 0);
        }
    };
    for (int which = 0; which < 2; ++which)
    {
        const int part = which == 0 ? Right : Lower;
        const int v = iv (which == 0 ? raw.rightVoice : raw.lowerVoice);
        int& last = which == 0 ? lastRightVoice : lastLowerVoice;
        if (v == last) continue;
        last = v;
        sendProgram (part, 0, v);
    }
    for (int part = 0; part < NumParts; ++part)
    {
        const int v = iv (raw.voice[(size_t) part]);
        if (v == lastVoice[(size_t) part]) continue;
        const bool wasOverride = lastVoice[(size_t) part] > 0;
        lastVoice[(size_t) part] = v;
        const int prog = voiceProgram (part, v);
        const bool drums = part == Drum || part == Perc;
        if (prog >= 0) sendProgram (part, drums ? 127 : 0, prog);
        else if (wasOverride && curStyle != nullptr)
            for (auto& c : curStyle->setup[(size_t) part])      // torna ai suoni dello stile
            {
                const uint8_t b[3] = { c.status, c.d1, c.d2 };
                if (gm != nullptr) gm->handle (part, b, c.status == 0xc0 ? 2 : 3);
                if (toMidi[part])
                {
                    const uint8_t b0 = (uint8_t) (c.status | (lastChannel[(size_t) part] - 1));
                    if (c.status == 0xc0) out.addEvent (juce::MidiMessage (b0, c.d1), 0);
                    else out.addEvent (juce::MidiMessage (b0, c.d1, c.d2), 0);
                }
            }
    }

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : L;
    int rendered = 0, activity = 0;
    for (int i = 0; i < sink.n; ++i)
    {
        auto e = sink.ev[(size_t) i];
        const int s = juce::jlimit (0, n - 1, e.sample);
        if (internalOn && s > rendered)
        {
            if (gm != nullptr) gm->render (L + rendered, R + rendered, s - rendered);
            else sounds.render (L + rendered, R + rendered, s - rendered);
            rendered = s;
        }
        if (e.part >= SongBase && e.part < SongBase + 16)
        {
            // base MIDI: canali 17-32 di FluidSynth, in uscita sul suo canale (1-16)
            const int sc = e.part - SongBase, shi = e.bytes[0] & 0xf0;
            const int sd = iv (raw.songDest);
            const bool sInt = internalOn && sd != DestMidi, sMidi = midiOn && sd != DestInternal;
            if (shi == 0xb0 && e.bytes[1] == 7)
            {
                songVol[(size_t) sc] = e.bytes[2];
                e.bytes[2] = (uint8_t) juce::jlimit (0, 127, juce::roundToInt (e.bytes[2] * raw.songLevel->load() / 0.8f));
                songSent[(size_t) sc] = e.bytes[2];
            }
            if (sInt && gm != nullptr) gm->handle (e.part, e.bytes, e.size);
            if (sMidi)
            {
                const uint8_t b0 = (uint8_t) (shi | sc);
                if (e.size >= 3) out.addEvent (juce::MidiMessage (b0, e.bytes[1], e.bytes[2]), s);
                else out.addEvent (juce::MidiMessage (b0, e.bytes[1]), s);
            }
            continue;
        }
        if (e.part < 0 || e.part >= NumOutParts) continue;
        const int hi = e.bytes[0] & 0xf0;
        if (hi == 0x90) activity |= 1 << e.part;
        // il suono lo decide il pannello quando è cambiato (destra, sinistra, parti con un suono scelto)
        const bool panelVoice = e.part >= NumParts || lastVoice[(size_t) e.part] > 0;
        if (panelVoice && (hi == 0xc0 || (hi == 0xb0 && (e.bytes[1] == 0 || e.bytes[1] == 32)))) continue;
        if (hi == 0xb0 && e.bytes[1] == 7)
        {
            styleVol[(size_t) e.part] = e.bytes[2];
            const int cc = juce::jlimit (0, 127, juce::roundToInt (e.bytes[2] * raw.vol[(size_t) e.part]->load() / 0.8f));
            sentVol[(size_t) e.part] = cc;
            e.bytes[2] = (uint8_t) cc;
            if (toInt[e.part])
            {
                if (gm != nullptr) gm->handle (e.part, e.bytes, 3);
                else { const uint8_t full[3] = { 0xb0, 7, 100 }; sounds.handle (e.part, full, 3); }   // il volume dei suoni di prova lo dà il mixer
            }
        }
        else if (toInt[e.part])
        {
            if (gm != nullptr) gm->handle (e.part, e.bytes, e.size);
            else sounds.handle (e.part, e.bytes, e.size);
        }
        else if (gm != nullptr && (hi == 0xc0 || hi == 0xb0))
            gm->handle (e.part, e.bytes, e.size);        // suoni e controlli restano aggiornati anche se la parte esce solo in MIDI
        if (toMidi[e.part])
        {
            const int ch = lastChannel[(size_t) e.part] - 1;
            const uint8_t b0 = (uint8_t) (hi | ch);
            if (e.size >= 3) out.addEvent (juce::MidiMessage (b0, e.bytes[1], e.bytes[2]), s);
            else if (e.size == 2) out.addEvent (juce::MidiMessage (b0, e.bytes[1]), s);
        }
    }
    if (internalOn && rendered < n)
    {
        if (gm != nullptr) gm->render (L + rendered, R + rendered, n - rendered);
        else sounds.render (L + rendered, R + rendered, n - rendered);
    }
    if (audioPlayer.playing())
    {
        // la base audio va sempre all'uscita audio; VOLUME BASE e VOLUME generale come per i suoni interni
        const float g = raw.songLevel->load() / 0.8f * raw.master->load() / 0.8f;
        audioPlayer.run (L, R, n, (double) raw.songSpeed->load(), iv (raw.transpose), g);
    }
    midi.swapWith (out);
    lastMidiOn = midiOn;

    const auto st = engine.status();
    shown.playing = st.playing; shown.syncArmed = st.syncArmed;
    shown.section = st.section; shown.pending = st.pending; shown.mainVar = st.mainVar; shown.introArmed = st.introArmed;
    shown.bar = st.bar; shown.beat = st.beat;
    shown.chordRoot = st.chord.root; shown.chordType = st.chord.type; shown.chordBass = st.chord.bass; shown.chordValid = st.chord.valid;
    shown.activity = shown.activity.load() | activity;
    const bool audioMode = audioPlayer.clip() != nullptr;
    shown.songIsAudio = audioMode;
    shown.clipInUse = audioPlayer.clip();
    shown.audioPos = audioPlayer.position(); shown.audioLen = audioPlayer.length();
    shown.songPlaying = player.playing() || audioPlayer.playing(); shown.songPaused = audioMode ? audioPlayer.paused() : player.paused();
    shown.songEnds = player.endings() + audioPlayer.endings();
    shown.songSyllable = player.syllable(); shown.songPos = player.position(); shown.songBpm = player.bpm() * raw.songSpeed->load();
}

void BellafrateProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("BELLAFRATE");
    auto state = params.copyState();
    state.removeChild (state.getChildWithName ("MIDIMAP"), nullptr);
    state.appendChild (midiMap.toValueTree(), nullptr);
    xml.addChildElement (state.createXml().release());
    if (current >= 0 && current < (int) library.size())
    {
        xml.setAttribute ("style", library[(size_t) current].name);
        xml.setAttribute ("source", library[(size_t) current].source);
    }
    if (gmActive.load() != nullptr)
        for (int i = 0; i < GmSynth::maxBanks; ++i)
            if (soundFontFiles[(size_t) i].existsAsFile())
                xml.setAttribute (i == 0 ? juce::String ("soundfont") : "soundfont" + juce::String (i + 1), soundFontFiles[(size_t) i].getFullPathName());
    if (curSong >= 0 && curSong < (int) songs.size()) xml.setAttribute ("song", songs[(size_t) curSong].path);
    {
        xml.setAttribute ("surface", (int) pad->kind());
        auto* rb = xml.createNewChildElement ("REGBANK");
        rb->setAttribute ("file", regBank.getFullPathName());
        rb->setAttribute ("last", lastReg);
        rb->setAttribute ("dirty", regDirty);
        rb->addChildElement (new juce::XmlElement (regBankToXml()));
    }
    {
        auto* cv = xml.createNewChildElement ("CUSTOMSF");
        for (auto& c : custom)
        {
            auto* e = cv->createNewChildElement ("VOICE");
            e->setAttribute ("file", c.file); e->setAttribute ("bank", c.bank); e->setAttribute ("prog", c.prog);
            e->setAttribute ("name", c.name); e->setAttribute ("newBank", c.newBank); e->setAttribute ("newProg", c.newProg); e->setAttribute ("slot", c.slot);
        }
    }
    auto* pl = xml.createNewChildElement ("PLAYLIST");
    pl->setAttribute ("pos", playPos);
    for (auto& p : playlistPaths) pl->createNewChildElement ("ITEM")->setAttribute ("path", p);
    auto* files = xml.createNewChildElement ("FILES");
    for (auto& e : library)
        if (e.source != "MBSTUDIO91") files->createNewChildElement ("FILE")->setAttribute ("path", e.source);
    copyXmlToBinary (xml, dest);
}

void BellafrateProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("BELLAFRATE")) return;
    if (auto* files = xml->getChildByName ("FILES"))
        for (auto* f : files->getChildIterator())
        {
            const juce::File file (f->getStringAttribute ("path"));
            bool known = false;
            for (auto& e : library) known = known || e.source == file.getFullPathName();
            if (! known && file.existsAsFile()) { const int keep = current; addStyleFile (file); current = keep; }
        }
    {
        auto files = soundFontFiles;
        bool changed = false;
        for (int i = 0; i < GmSynth::maxBanks; ++i)
        {
            const juce::File f (xml->getStringAttribute (i == 0 ? juce::String ("soundfont") : "soundfont" + juce::String (i + 1)));
            if (i == 0 && ! f.existsAsFile()) continue;          // banco 1 mancante: resta quello di ora
            if (f != files[(size_t) i]) { files[(size_t) i] = f.existsAsFile() ? f : juce::File(); changed = true; }
        }
        if (changed) rebuildSynth (files);
    }
    if (auto* c = xml->getChildByName (params.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml (*c);
        midiMap.fromValueTree (tree.getChildWithName ("MIDIMAP"));
        tree.removeChild (tree.getChildWithName ("MIDIMAP"), nullptr);
        params.replaceState (tree);
    }
    if (const juce::File sf (xml->getStringAttribute ("song")); sf.existsAsFile()) addSongFile (sf);
    pad->setKind ((ControlSurface::Kind) xml->getIntAttribute ("surface", (int) ControlSurface::Auto));
    if (auto* rb = xml->getChildByName ("REGBANK"))
    {
        if (auto* x = rb->getChildByName ("BFAREG")) regBankFromXml (*x);
        regBank = juce::File (rb->getStringAttribute ("file"));
        lastReg = rb->getIntAttribute ("last", -1);
        regDirty = rb->getBoolAttribute ("dirty");
        regsChanged();
    }
    if (auto* cv = xml->getChildByName ("CUSTOMSF"))
    {
        custom.clear();
        for (auto* e : cv->getChildWithTagNameIterator ("VOICE"))
            custom.push_back ({ e->getStringAttribute ("file"), e->getIntAttribute ("bank"), e->getIntAttribute ("prog"), e->getStringAttribute ("name"),
                                e->getIntAttribute ("newBank", -1), e->getIntAttribute ("newProg", -1), e->getIntAttribute ("slot") });
        customChanged();
    }
    if (auto* pl = xml->getChildByName ("PLAYLIST"))
    {
        playlistPaths.clear();
        for (auto* it : pl->getChildWithTagNameIterator ("ITEM")) playlistPaths.add (it->getStringAttribute ("path"));
        playPos = juce::jlimit (-1, playlistPaths.size() - 1, pl->getIntAttribute ("pos", -1));
        playlistChanged();
    }
    const auto source = xml->getStringAttribute ("source"), name = xml->getStringAttribute ("style");
    for (int i = 0; i < (int) library.size(); ++i)
        if (library[(size_t) i].source == source && library[(size_t) i].name == name)
        {
            // il tempo salvato vale più di quello dello stile
            const float t = params.getRawParameterValue ("tempo")->load();
            selectStyle (i);
            if (auto* tp = params.getParameter ("tempo")) tp->setValueNotifyingHost (tp->convertTo0to1 (t));
            break;
        }
}

juce::AudioProcessorEditor* BellafrateProcessor::createEditor() { return new BellafrateEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BellafrateProcessor(); }
