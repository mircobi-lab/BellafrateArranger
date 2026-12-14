// MBStudio91 Bellafrate Arranger - processore del plugin.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Arranger.h"
#include "TestSounds.h"
#include "GmSynth.h"
#include "Song.h"
#include "AudioPlayer.h"
#include "ControlSurface.h"
#include "StyleWriter.h"
#include "Sf2Subset.h"
#include "StyleBuilder.h"
#include "MBStudioMidi.h"

namespace bfa
{
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
juce::File userStyleFolder();
extern const char* const triggerIds[];      // parametri dei comandi (per MIDI Learn e automazione)
extern const Cmd triggerCmds[];
extern const int numTriggers;
juce::String partParam (const char* prefix, int part);   // "vol_2", "mute_5", "ch_8"
juce::StringArray voiceChoices (int part);               // "DALLO STILE" + suoni GM (o kit di batteria)
int voiceProgram (int part, int choice);                 // scelta -> numero di programma (-1 = dallo stile)
enum Dest { DestInternal = 0, DestMidi = 1, DestBoth = 2 };

struct SongEntry
{
    juce::String name, path;
    bool audio = false;                    // WAV, MP3, AIFF, FLAC, OGG
    std::unique_ptr<Song> song;            // base MIDI, letta quando serve
    std::shared_ptr<AudioClip> clip;       // base audio decodificata (si libera quando non serve più)
};

// Registrazione: fotografia di stile, variante, tempo, suoni, volumi e impostazioni degli accordi
struct Registration
{
    bool used = false;
    juce::String name;
    juce::String styleSource, styleName;
    int mainVar = -1;                       // 0-3 = A-D
    juce::NamedValueSet values;             // id del parametro -> valore reale
};
juce::File userRegFolder();

// estensioni delle basi
juce::String songWildcard();
bool isAudioSong (const juce::File&);

juce::File userSongFolder();

struct StyleEntry
{
    juce::String name;
    juce::String source;          // "MBSTUDIO91" per quelli di fabbrica, altrimenti il percorso del file
    std::unique_ptr<Style> style;
};
}

class BellafrateProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    BellafrateProcessor();
    ~BellafrateProcessor() override { stopTimer(); pad.reset(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "BellafrateArranger"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "BELLAFRATE"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // stili (thread dei messaggi)
    int numStyles() const { return (int) library.size(); }
    const bfa::StyleEntry& styleEntry (int i) const { return library[(size_t) i]; }
    int currentStyle() const { return current; }
    juce::String styleEntryName (int i) const { return i >= 0 && i < (int) library.size() ? library[(size_t) i].name : juce::String(); }
    juce::String exportStyle (const juce::File&, bfa::StyleFormat);   // vuota se riuscita
    // stile nuovo da clip MIDI: salvato come .sty (SFF1) nella cartella Stili e scelto; restituisce il resoconto
    juce::String buildStyleFromClips (const juce::Array<juce::File>& clips, const juce::String& name, bool& ok);
    void selectStyle (int index);
    juce::String addStyleFile (const juce::File&);          // vuoto se è andata bene, altrimenti il motivo
    void rescanUserFolder();

    // SoundFont (thread dei messaggi)
    static constexpr int numBanks = bfa::GmSynth::maxBanks;
    juce::String loadSoundFont (const juce::File&, int bank = 0);   // vuoto se è andata bene
    juce::String removeSoundFont (int bank);                         // banchi 2-4
    juce::String soundFontName (int bank = 0) const;                 // vuoto: banco libero (banco 1 vuoto = suoni di prova)
    static juce::File bundledSoundFont();

    // basi MIDI e karaoke (thread dei messaggi)
    int numSongs() const { return (int) songs.size(); }
    const bfa::SongEntry& songEntry (int i) const { return songs[(size_t) i]; }
    int currentSong() const { return curSong; }
    void selectSong (int index);
    juce::String addSongFile (const juce::File&);
    bool songLoading() const noexcept { return loadingIndex >= 0; }
    void rescanSongs();
    void sendSongCommand (bfa::SongCmd c) { sendCommand ((bfa::Cmd) (int) c); }

    // registrazioni (thread dei messaggi): 8 per banco, i banchi sono file .bfareg
    static constexpr int numRegs = 8;
    const bfa::Registration& registration (int i) const { return regs[(size_t) i]; }
    void storeRegistration (int i);
    void recallRegistration (int i);
    void clearRegistration (int i);
    int lastRegistration() const noexcept { return lastReg; }
    juce::String regBankName() const { return regBank.existsAsFile() ? regBank.getFileNameWithoutExtension() : juce::String ("NUOVO BANCO"); }
    juce::File regBankFile() const { return regBank; }
    juce::Array<juce::File> regBankFiles() const;
    bool saveRegBank (const juce::File&);
    bool loadRegBank (const juce::File&);
    void newRegBank();
    void stepRegBank (int delta);
    bool regBankModified() const noexcept { return regDirty; }
    std::function<void()> onRegistrationsChanged;
    ControlSurface& surface() { return *pad; }

    // corrispondenza tra la voce chiesta dallo stile e il preset che suona (thread dei messaggi)
    struct VoiceInfo
    {
        bool fromStyle = false;           // false: suono scelto nel pannello
        int msb = 0, lsb = 0, prog = -1;  // voce chiesta
        int quality = -1;                 // GmSynth::Quality
        juce::String preset, rule;
        int slot = 0, sfBank = 0, sfProg = 0;
    };
    VoiceInfo voiceInfo (int part) const;
    juce::File writeSoundReport() const;
    // nuovo .sf2 con le sole voci in uso: stile, registrazioni del banco, suoni scelti, destra e sinistra.
    // Lavora in un thread a parte; done arriva nel thread dei messaggi con il testo da mostrare.
    int soundFontPicks (std::vector<bfa::Sf2Pick>&) const;
    juce::File soundFontFile (int bank) const { return bank >= 0 && bank < bfa::GmSynth::maxBanks ? soundFontFiles[(size_t) bank] : juce::File(); }
    // voci scelte una per una per il SoundFont personale (thread dei messaggi); vuoto = voci in uso
    struct CustomVoice { juce::String file; int bank = 0, prog = 0; juce::String name; int newBank = -1, newProg = -1; int slot = 0; };
    const std::vector<CustomVoice>& customVoices() const noexcept { return custom; }
    void addCustomVoice (const CustomVoice&);
    void removeCustomVoice (int index);
    void clearCustomVoices();
    void setCustomNumber (int index, int bank, int prog);
    int addVoicesInUse();                                   // voci aggiunte
    std::vector<bfa::GmSynth::Preset> presetsOfBank (int slot) const;
    std::function<void()> onCustomVoicesChanged;
    void createSoundFont (const juce::File&, bool sfz, std::function<void (juce::String)> done);  // testo con voci dello stile e preset dei SoundFont

    // playlist (thread dei messaggi): percorsi dei file, posizione del brano in corso
    const juce::StringArray& playlist() const noexcept { return playlistPaths; }
    int playlistPos() const noexcept { return playPos; }
    void playlistAdd (const juce::File&);
    void playlistRemove (int index);
    void playlistMove (int index, int delta);
    void playlistClear();
    void playlistSelect (int index, bool play);   // carica il brano; se play, parte
    void playlistStep (int delta);                // PREC / SUCC: se la base suonava, la successiva parte subito
    bool savePlaylist (const juce::File&) const;
    int loadPlaylist (const juce::File&);         // brani trovati
    std::function<void()> onPlaylistChanged;      // per il pannello

    // comandi dal pannello (qualsiasi thread)
    void sendCommand (bfa::Cmd);
    void requestPanic() { panicRequested = true; }

    struct Shown
    {
        std::atomic<bool> playing { false }, syncArmed { false };
        std::atomic<int> section { -1 }, pending { -1 }, mainVar { bfa::MainA }, introArmed { -1 };
        std::atomic<int> bar { 0 }, beat { 0 };
        std::atomic<int> chordRoot { 0 }, chordType { 0 }, chordBass { -1 };
        std::atomic<bool> chordValid { false };
        std::atomic<double> bpm { 120 }, tapBpm { 0 };
        std::atomic<int> activity { 0 };    // bit per parte: suonata nell'ultimo blocco
        std::atomic<bool> songPlaying { false }, songPaused { false };
        std::atomic<int> songSyllable { -1 };
        std::atomic<double> songPos { 0 }, songBpm { 0 };
        std::atomic<int> songEnds { 0 };
        std::atomic<bool> songIsAudio { false };
        std::atomic<double> audioPos { 0 }, audioLen { 0 };
        std::atomic<const bfa::AudioClip*> clipInUse { nullptr };
    } shown;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboardState;
    mbstudio::midi::MidiMapper midiMap { *this, "BellafrateArranger" };

private:
    struct Sink : bfa::EventSink
    {
        std::array<bfa::OutEvent, 8192> ev;
        int n = 0;
        void add (const bfa::OutEvent& e) noexcept override { if (n < (int) ev.size()) ev[(size_t) n++] = e; }
    } sink;

    void loadFactoryStyles();
    void pollTriggers (int sample) noexcept;
    bfa::Settings readSettings() const noexcept;

    std::vector<bfa::StyleEntry> library;
    int current = 0;
    std::atomic<const bfa::Style*> wanted { nullptr };

    bfa::Arranger engine;
    bfa::SongPlayer player;
    bfa::AudioPlayer audioPlayer;
    std::atomic<const bfa::AudioClip*> wantedClip { nullptr };
    // decodifica delle basi audio in un thread a parte; il risultato lo raccoglie timerCallback
    juce::AudioFormatManager formats;
    juce::CriticalSection readyLock;
    std::vector<std::pair<juce::String, std::shared_ptr<bfa::AudioClip>>> ready;
    juce::StringArray loadingPaths;
    int loadingIndex = -1;          // base scelta che sta ancora caricando
    bool playWhenLoaded = false;
    // dichiarato dopo ciò che i lavori usano: viene distrutto (e aspetta i lavori) per primo
    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName ("BFA basi audio").withNumberOfThreads (1) };
    void loadAudioAsync (const juce::String& path);
    void collectLoaded();
    void releaseUnusedClips();
    std::vector<bfa::SongEntry> songs;
    int curSong = -1;
    std::atomic<const bfa::Song*> wantedSong { nullptr };
    std::array<int, 16> songVol {}, songSent {};
    int lastSongBank = -1;
    std::vector<CustomVoice> custom;
    void customChanged() { if (onCustomVoicesChanged) onCustomVoicesChanged(); }
    std::array<bfa::Registration, numRegs> regs;
    std::unique_ptr<ControlSurface> pad;
    juce::File regBank;
    int lastReg = -1;
    bool regDirty = false;
    juce::StringArray regParamIds;
    std::atomic<int> regRequest { -1 }, regBankRequest { 0 };
    std::array<bool, numRegs + 2> lastRegTrig {};
    juce::XmlElement regBankToXml() const;
    void regBankFromXml (const juce::XmlElement&);
    void regsChanged() { if (onRegistrationsChanged) onRegistrationsChanged(); }
    juce::StringArray playlistPaths;
    int playPos = -1, seenEnds = 0;
    std::atomic<int> stepRequest { 0 };           // dai comandi MIDI SUCC / PREC (thread audio)
    void timerCallback() override;
    void playlistChanged() { if (onPlaylistChanged) onPlaylistChanged(); }
    bfa::TestSounds sounds;
    std::vector<std::unique_ptr<bfa::GmSynth>> gmPool;      // proprietà del thread dei messaggi
    std::atomic<bfa::GmSynth*> gmActive { nullptr }, gmInUse { nullptr };
    std::array<juce::File, bfa::GmSynth::maxBanks> soundFontFiles;
    juce::String rebuildSynth (std::array<juce::File, bfa::GmSynth::maxBanks> files);
    std::array<int, bfa::NumOutParts> lastBank {};
    bfa::GmSynth* lastGm = nullptr;
    int lastRightVoice = -1, lastLowerVoice = -1;
    std::array<int, bfa::NumParts> lastVoice {};
    std::array<int, bfa::NumOutParts> lastDest {};
    const bfa::Style* lastStyle = nullptr;
    double sr = 44100;

    juce::AbstractFifo cmdFifo { 64 };
    std::array<int, 64> cmdBuf {};
    std::atomic<bool> panicRequested { false };
    juce::MidiBuffer outBuf;
    bool lastInternal = true, lastMidiOn = true;
    std::array<bool, 32> lastTrigger {};
    std::array<bool, 3> lastSongTrig {};
    std::array<int, bfa::NumOutParts> styleVol {}, sentVol {};
    std::array<int, bfa::NumOutParts> lastChannel {};

    // valori dei parametri letti nel thread audio (puntatori presi una volta sola: nessuna stringa nel processBlock)
    struct Raw
    {
        std::atomic<float>* tempo = nullptr, *syncHost = nullptr, *transpose = nullptr, *split = nullptr, *chordCh = nullptr,
                          *chordMode = nullptr, *memory = nullptr, *bassInv = nullptr, *lower = nullptr, *autoFill = nullptr,
                          *internal = nullptr, *midiOut = nullptr, *master = nullptr, *rightVoice = nullptr, *lowerVoice = nullptr,
                          *songSpeed = nullptr, *songBank = nullptr, *songDest = nullptr, *songLevel = nullptr,
                          *autoNext = nullptr, *songTrig[3] {}, *regTrig[numRegs + 2] {};
        std::array<std::atomic<float>*, bfa::NumOutParts> vol {}, ch {}, dest {}, bank {};
        std::array<std::atomic<float>*, bfa::NumParts> voice {};
        std::array<std::atomic<float>*, bfa::NumParts> mute {};
        std::array<std::atomic<float>*, 32> trig {};
    } raw;
    static bool on (const std::atomic<float>* v) noexcept { return v != nullptr && v->load() > 0.5f; }
    static int iv (const std::atomic<float>* v) noexcept { return v != nullptr ? juce::roundToInt (v->load()) : 0; }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BellafrateProcessor)
};
