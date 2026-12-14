#include "PluginEditor.h"
#include "MBStudioAccess.h"

namespace ui = mbstudio::ui;
namespace C = mbstudio::ui::colours;
using namespace bfa;

namespace
{
constexpr int W = 1280, H = 870;
const char* ledGreen = "ff3ee05c";
const char* ledAmber = "ffffb020";
const char* stripNames[NumOutParts] = { "BATTERIA", "PERC", "BASSO", "ACC 1", "ACC 2", "PAD", "FRASE 1", "FRASE 2", "DESTRA", "SINISTRA" };
// ordine nel mixer: batteria prima delle percussioni, come sugli arranger
const int stripOrder[NumOutParts] = { Drum, Perc, Bass, Acc1, Acc2, Pad, Phr1, Phr2, Right, Lower };


// SoundFont personale: a sinistra i preset dei SoundFont caricati, a destra le voci del nuovo file
class SoundFontPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit SoundFontPanel (BellafrateProcessor& p) : proc (p)
    {
        for (int b = 0; b < GmSynth::maxBanks; ++b)
            if (proc.soundFontFile (b) != juce::File())
                bankBox.addItem ("BANCO " + juce::String (b + 1) + ": " + ui::upper (proc.soundFontFile (b).getFileNameWithoutExtension()), b + 1);
        if (bankBox.getNumItems() == 0) bankBox.addItem ("BANCO 1: GENERALUSER GS", 1);
        bankBox.setSelectedItemIndex (0, juce::dontSendNotification);
        bankBox.onChange = [this] { refilter(); };
        search.setFont (ui::Fonts::label (16.f));
        search.setIndents (8, 6);
        search.setTextToShowWhenEmpty ("CERCA PER NOME O NUMERO", C::printDim);
        search.onTextChange = [this] { refilter(); };
        presets.setModel (this);
        presets.setRowHeight (24);
        presets.setMultipleSelectionEnabled (true);
        presets.setColour (juce::ListBox::backgroundColourId, C::recess);
        presets.setTitle ("Preset del SoundFont");
        auto& h = chosen.getHeader();
        h.addColumn ("DA", 1, 44);
        h.addColumn ("ORIGINE", 2, 78);
        h.addColumn ("NOME", 3, 196);
        h.addColumn ("NUOVO NUMERO", 4, 116);
        h.setColour (juce::TableHeaderComponent::backgroundColourId, C::key);
        h.setColour (juce::TableHeaderComponent::textColourId, C::print);
        h.setColour (juce::TableHeaderComponent::outlineColourId, C::recessEdge);
        h.setColour (juce::TableHeaderComponent::highlightColourId, C::keyTop);
        chosen.setModel (&table);
        chosen.setRowHeight (24);
        chosen.setMultipleSelectionEnabled (true);
        chosen.setColour (juce::ListBox::backgroundColourId, C::recess);
        chosen.setTitle ("Voci del nuovo SoundFont");
        format.addItem ("SF2: UN FILE, PER L'ARRANGER", 1);
        format.addItem ("SFZ: CARTELLA DI WAV, PER ALTRI CAMPIONATORI", 2);
        format.setSelectedId (1, juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &bankBox, &search, &presets, &chosen, &format, &add, &inUse, &remove, &clear, &create })
            addAndMakeVisible (c);
        add.onClick = [this] { addSelected(); };
        inUse.onClick = [this] { note = "AGGIUNTE " + juce::String (proc.addVoicesInUse()) + " VOCI IN USO"; repaint(); };
        remove.onClick = [this]
        {
            auto rows = chosen.getSelectedRows();
            for (int k = rows.size() - 1; k >= 0; --k) proc.removeCustomVoice (rows[k]);
        };
        clear.onClick = [this] { proc.clearCustomVoices(); };
        create.onClick = [this] { save(); };
        add.setTooltip ("Aggiunge i preset selezionati (anche più di uno), oppure doppio clic su un preset");
        inUse.setTooltip ("Aggiunge le voci dello stile, delle registrazioni del banco, dei suoni scelti, di destra e sinistra");
        proc.onCustomVoicesChanged = [this] { chosen.updateContent(); chosen.repaint(); repaint(); };
        refilter();
        setSize (1000, 580);
    }
    ~SoundFontPanel() override { proc.onCustomVoicesChanged = nullptr; setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        ui::paintChassis (g, getLocalBounds());
        ui::paintChip (g, { 12.f, 8.f, 172.f, 18.f }, "SOUNDFONT CARICATI");
        ui::paintChip (g, { 452.f, 8.f, 220.f, 18.f }, "VOCI DEL NUOVO SOUNDFONT");
        const auto& cv = proc.customVoices();
        juce::String line = note;
        if (line.isEmpty())
        {
            const int dups = duplicates();
            line = cv.empty() ? juce::String ("NESSUNA VOCE SCELTA: SI USANO LE VOCI IN USO")
                              : juce::String ((int) cv.size()) + " VOCI" + (dups > 0 ? "   " + juce::String (dups) + " CON UN NUMERO GIÀ USATO: VALE LA PRIMA" : juce::String());
        }
        ui::paintPrinted (g, { 452.f, (float) getHeight() - 34.f, 536.f, 24.f }, juce::String::fromUTF8 (line.toRawUTF8()), 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, { 12.f, (float) getHeight() - 34.f, 430.f, 24.f }, juce::String::fromUTF8 ("NUMERO NUOVO: BANCO/PROGRAMMA, PER ESEMPIO 0/25. SOLO USO PERSONALE."),
                          13.f, juce::Justification::centredLeft, C::printDim);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12).withTrimmedTop (22).withTrimmedBottom (30);
        auto left = r.removeFromLeft (428);
        r.removeFromLeft (12);
        bankBox.setBounds (left.removeFromTop (28)); left.removeFromTop (6);
        search.setBounds (left.removeFromTop (28)); left.removeFromTop (6);
        add.setBounds (left.removeFromBottom (30)); left.removeFromBottom (6);
        presets.setBounds (left);
        auto bottom = r.removeFromBottom (30);
        create.setBounds (bottom.removeFromRight (120)); bottom.removeFromRight (6);
        format.setBounds (bottom);
        r.removeFromBottom (6);
        auto buttons = r.removeFromBottom (30);
        inUse.setBounds (buttons.removeFromLeft (150)); buttons.removeFromLeft (6);
        remove.setBounds (buttons.removeFromLeft (90)); buttons.removeFromLeft (6);
        clear.setBounds (buttons.removeFromLeft (90));
        r.removeFromBottom (6);
        chosen.setBounds (r);
    }

private:
    BellafrateProcessor& proc;
    juce::ComboBox bankBox, format;
    juce::TextEditor search;
    juce::ListBox presets;
    juce::TableListBox chosen;
    juce::TextButton add { "AGGIUNGI >" }, inUse { "+ VOCI IN USO" }, remove { "TOGLI" }, clear { "SVUOTA" }, create { "CREA" };
    std::vector<GmSynth::Preset> all;
    std::vector<int> shown;
    juce::String note;
    std::unique_ptr<juce::FileChooser> chooser;

    int slot() const { return juce::jmax (0, bankBox.getSelectedId() - 1); }
    void refilter()
    {
        all = proc.presetsOfBank (slot());
        shown.clear();
        const auto q = search.getText().trim().toLowerCase();
        for (int i = 0; i < (int) all.size(); ++i)
        {
            const auto name = juce::String::fromUTF8 (all[(size_t) i].name.c_str()).toLowerCase();
            const auto num = juce::String (all[(size_t) i].bank) + "/" + juce::String (all[(size_t) i].prog);
            if (q.isEmpty() || name.contains (q) || num.startsWith (q)) shown.push_back (i);
        }
        presets.updateContent();
        presets.repaint();
    }
    void addSelected()
    {
        const auto rows = presets.getSelectedRows();
        for (int k = 0; k < rows.size(); ++k) addRow (rows[k]);
    }
    void addRow (int row)
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto& pr = all[(size_t) shown[(size_t) row]];
        BellafrateProcessor::CustomVoice v;
        v.file = proc.soundFontFile (slot()).getFullPathName();
        if (v.file.isEmpty()) return;
        v.bank = pr.bank; v.prog = pr.prog; v.slot = slot();
        v.name = juce::String::fromUTF8 (pr.name.c_str());
        proc.addCustomVoice (v);
        note.clear();
    }
    static int number (const BellafrateProcessor::CustomVoice& c, bool bankPart)
    {
        return bankPart ? (c.newBank >= 0 ? c.newBank : c.bank) : (c.newProg >= 0 ? c.newProg : c.prog);
    }
    bool isDuplicate (int row) const
    {
        const auto& cv = proc.customVoices();
        for (int k = 0; k < row; ++k)
            if (number (cv[(size_t) k], true) == number (cv[(size_t) row], true) && number (cv[(size_t) k], false) == number (cv[(size_t) row], false)) return true;
        return false;
    }
    int duplicates() const { int n = 0; for (int i = 0; i < (int) proc.customVoices().size(); ++i) n += isDuplicate (i); return n; }

    void save()
    {
        const bool sfz = format.getSelectedId() == 2;
        auto dir = bfa::userStyleFolder().getParentDirectory().getChildFile ("Suoni");
        dir.createDirectory();
        chooser = std::make_unique<juce::FileChooser> (sfz ? "Nome della cartella SFZ" : "Salva il SoundFont personale",
                                                       dir.getChildFile (sfz ? "Personale" : "Personale.sf2"), sfz ? "*" : "*.sf2");
        SoundFontPanel* self = this;          // MSVC: niente this dentro lambda annidate
        juce::Component::SafePointer<SoundFontPanel> safe (self);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe, sfz] (const juce::FileChooser& fc)
                              {
                                  auto* me = safe.getComponent();
                                  auto f = fc.getResult();
                                  if (me == nullptr || f == juce::File()) return;
                                  if (! sfz) f = f.withFileExtension ("sf2");
                                  for (int b = 0; b < GmSynth::maxBanks; ++b)
                                      if (! sfz && me->proc.soundFontFile (b) == f) { me->note = juce::String::fromUTF8 ("SCEGLI UN ALTRO NOME: QUEL FILE È CARICATO IN UN BANCO"); me->repaint(); return; }
                                  me->note = sfz ? "SCRIVO LA CARTELLA SFZ..." : "CREO IL SOUNDFONT...";
                                  me->repaint();
                                  me->proc.createSoundFont (f, sfz, [safe] (juce::String m)
                                  {
                                      if (auto* p2 = safe.getComponent()) { p2->note = ui::upper (m); p2->repaint(); }
                                  });
                              });
    }

    // elenco dei preset
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto& pr = all[(size_t) shown[(size_t) row]];
        if (selected) { g.setColour (C::keyEdge.withAlpha (0.6f)); g.fillRect (0, 0, w, h); }
        g.setColour (C::printDim);
        g.setFont (ui::Fonts::label (14.f));
        g.drawText (juce::String (pr.bank) + "/" + juce::String (pr.prog), juce::Rectangle<int> (8, 0, 66, h), juce::Justification::centredLeft);
        g.setColour (C::print);
        g.setFont (ui::Fonts::label (15.f));
        g.drawText (ui::upper (juce::String::fromUTF8 (pr.name.c_str())), juce::Rectangle<int> (78, 0, w - 84, h), juce::Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { addRow (row); }

    struct NumberCell : juce::Label
    {
        explicit NumberCell (SoundFontPanel& o) : owner (o)
        {
            setEditable (false, true, false);
            setColour (juce::Label::textColourId, C::print);
            setFont (ui::Fonts::label (15.f));
            setTitle ("Numero nuovo, banco barra programma");
        }
        void textWasEdited() override
        {
            // "0/25", "0 25" o "25" (stesso banco)
            const auto t = getText().replaceCharacters (" -.,", "////");
            const auto& cv = owner.proc.customVoices();
            if (row < 0 || row >= (int) cv.size()) return;
            int b = number (cv[(size_t) row], true), p = t.getIntValue();
            if (t.containsChar ('/')) { b = t.upToFirstOccurrenceOf ("/", false, false).getIntValue(); p = t.fromFirstOccurrenceOf ("/", false, false).getIntValue(); }
            owner.proc.setCustomNumber (row, b, p);
        }
        SoundFontPanel& owner;
        int row = -1;
    };

    // tabella delle voci scelte: modello a parte, perché ListBoxModel e TableListBoxModel hanno lo stesso getNumRows
    struct Table : juce::TableListBoxModel
    {
        explicit Table (SoundFontPanel& o) : owner (o) {}
        SoundFontPanel& owner;
        int getNumRows() override { return (int) owner.proc.customVoices().size(); }
        void paintRowBackground (juce::Graphics& g, int, int w, int h, bool selected) override
        {
            if (selected) { g.setColour (C::keyEdge.withAlpha (0.6f)); g.fillRect (0, 0, w, h); }
        }
        void paintCell (juce::Graphics& g, int row, int col, int w, int h, bool) override
        {
            const auto& cv = owner.proc.customVoices();
            if (row < 0 || row >= (int) cv.size()) return;
            const auto& c = cv[(size_t) row];
            juce::String t;
            if (col == 1) t = "B" + juce::String (c.slot + 1);
            if (col == 2) t = juce::String (c.bank) + "/" + juce::String (c.prog);
            if (col == 3) t = ui::upper (c.name);
            g.setColour (col == 3 ? (owner.isDuplicate (row) ? C::ledRed : C::print) : C::printDim);
            g.setFont (col == 3 ? ui::Fonts::label (15.f) : ui::Fonts::label (14.f));
            g.drawText (t, juce::Rectangle<int> (6, 0, w - 8, h), juce::Justification::centredLeft, true);
        }
        juce::Component* refreshComponentForCell (int row, int col, bool, juce::Component* existing) override
        {
            if (col != 4) { delete existing; return nullptr; }
            auto* l = dynamic_cast<NumberCell*> (existing);
            if (l == nullptr) { delete existing; l = new NumberCell (owner); }
            l->row = row;
            const auto& cv = owner.proc.customVoices();
            if (row >= 0 && row < (int) cv.size())
                l->setText (juce::String (number (cv[(size_t) row], true)) + "/" + juce::String (number (cv[(size_t) row], false)), juce::dontSendNotification);
            return l;
        }
    };
    Table table { *this };
};

class PartsPanel : public juce::Component, private juce::Timer
{
public:
    PartsPanel (juce::AudioProcessorValueTreeState& s, const juce::StringArray& bankNames, BellafrateProcessor& pr) : proc (pr)
    {
        for (int i = 0; i < NumOutParts; ++i)
        {
            const int p = stripOrder[i];
            auto add = [&] (const juce::StringArray& items, const juce::String& id, int firstId)
            {
                auto* c = boxes.add (new juce::ComboBox());
                for (int k = 0; k < items.size(); ++k) c->addItem (items[k], k + firstId);
                addAndMakeVisible (c);
                att.add (new juce::AudioProcessorValueTreeState::ComboBoxAttachment (s, id, *c));
                mbstudio::midi::tag (*c, id);
                return c;
            };
            Row r;
            r.bank = add (bankNames, partParam ("bank", p), 1);
            r.dest = add ({ "INTERNO", "MIDI", "INTERNO + MIDI" }, partParam ("dest", p), 1);
            if (p < NumParts) r.voice = add (voiceChoices (p), partParam ("voice", p), 1);
            juce::StringArray chans;
            for (int c = 1; c <= 16; ++c) chans.add (juce::String (c));
            r.channel = add (chans, partParam ("ch", p), 1);
            r.name = stripNames[i];
            rows.push_back (r);
        }
        addAndMakeVisible (report);
        addAndMakeVisible (makeSf);
        makeSf.setTooltip ("Sceglie le voci del SoundFont personale e lo salva in SF2 o SFZ. Solo per uso personale");
        makeSf.onClick = [this]
        {
            auto panel = std::make_unique<SoundFontPanel> (proc);
            panel->setLookAndFeel (&getLookAndFeel());     // lo stesso aspetto hardware del pannello PARTI
            juce::CallOutBox::launchAsynchronously (std::move (panel), makeSf.getScreenBounds(), nullptr);
        };
        report.setTooltip ("Scrive in Documenti/MBStudio91/BellafrateArranger/Report-suoni.txt le voci dello stile e l'elenco dei preset dei SoundFont");
        report.onClick = [this]
        {
            const auto f = proc.writeSoundReport();
            f.revealToUser();
            reportNote = "SCRITTO " + ui::upper (f.getFileName());
            repaint();
        };
        setSize (1196, 58 + NumOutParts * 32 + 44);
        startTimerHz (4);
    }
    void timerCallback() override { repaint (806, 50, 390, NumOutParts * 32 + 10); }
    void paint (juce::Graphics& g) override
    {
        ui::paintChassis (g, getLocalBounds());
        ui::paintChip (g, { 12.f, 8.f, 120.f, 18.f }, "PARTI");
        ui::paintPrinted (g, { 120.f, 32.f, 160.f, 18.f }, "BANCO", 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, { 288.f, 32.f, 150.f, 18.f }, "USCITA", 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, { 448.f, 32.f, 260.f, 18.f }, "SUONO", 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, { 716.f, 32.f, 90.f, 18.f }, "CANALE MIDI", 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, { 812.f, 32.f, 380.f, 18.f }, "VOCE CHIESTA (MSB/LSB/PC) E PRESET CHE SUONA", 14.f, juce::Justification::centredLeft, C::printDim);
        const juce::Colour led[] = { C::ledRed, C::ledAmber, C::ledGreen };
        const char* tag[] = { "SOSTITUITO", "PROBABILE", "ESATTO" };
        int counts[3] = {};
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto v = proc.voiceInfo (stripOrder[i]);
            const float y = 54.f + (float) i * 32.f;
            if (v.prog < 0) continue;
            if (v.quality >= 0) ++counts[v.quality];
            ui::paintLed (g, { 818.f, y + 13.f }, 4.f, v.quality >= 0 ? led[v.quality] : C::ledRed, 1.f);
            const juce::String asked = v.fromStyle ? juce::String (v.msb) + "/" + juce::String (v.lsb) + "/" + juce::String (v.prog) : juce::String ("PANNELLO");
            ui::paintPrinted (g, { 828.f, y, 86.f, 26.f }, asked, 14.f, juce::Justification::centredLeft, C::printDim);
            g.setColour (C::print);
            g.setFont (ui::Fonts::bold (15.f));
            g.drawText (ui::upper (v.preset), juce::Rectangle<float> (916.f, y, 172.f, 26.f), juce::Justification::centredLeft, true);
            ui::paintPrinted (g, { 1090.f, y, 104.f, 26.f }, v.quality >= 0 ? tag[v.quality] : "NESSUNO", 13.f, juce::Justification::centredLeft,
                              v.quality == 2 ? C::print : C::printDim);
        }
        const float by = 58.f + NumOutParts * 32.f + 8.f;
        ui::paintPrinted (g, { 180.f, by, (float) getWidth() - 380.f, 26.f },
                          reportNote.isNotEmpty() ? reportNote
                                                  : "VOCI ESATTE " + juce::String (counts[2]) + "   PROBABILI " + juce::String (counts[1]) + "   SOSTITUITE " + juce::String (counts[0])
                                                        + "   (ESATTO: IL SOUNDFONT HA QUELLA VOCE CON QUEL NUMERO)",
                          14.f, juce::Justification::centredLeft, C::printDim);
        for (size_t i = 0; i < rows.size(); ++i)
        {
            ui::paintPrinted (g, { 12.f, 54.f + (float) i * 32.f, 104.f, 26.f }, rows[i].name, 15.f);
            if (rows[i].voice == nullptr)
                ui::paintPrinted (g, { 448.f, 54.f + (float) i * 32.f, 260.f, 26.f }, "SCELTO IN SUONO DESTRA / SINISTRA", 13.f, juce::Justification::centredLeft, C::printDim);
        }
    }
    void resized() override
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const int y = 54 + (int) i * 32;
            rows[i].bank->setBounds (120, y, 160, 26);
            rows[i].dest->setBounds (288, y, 150, 26);
            if (rows[i].voice != nullptr) rows[i].voice->setBounds (448, y, 258, 26);
            rows[i].channel->setBounds (716, y, 80, 26);
        }
        report.setBounds (12, 58 + NumOutParts * 32 + 8, 156, 26);
        makeSf.setBounds (getWidth() - 12 - 176, 58 + NumOutParts * 32 + 8, 176, 26);
    }
private:
    struct Row { juce::ComboBox* bank = nullptr; juce::ComboBox* dest = nullptr; juce::ComboBox* voice = nullptr; juce::ComboBox* channel = nullptr; const char* name = ""; };
    juce::OwnedArray<juce::ComboBox> boxes;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
    std::vector<Row> rows;
    BellafrateProcessor& proc;
    juce::TextButton report { "REPORT SUONI" }, makeSf { "CREA SOUNDFONT" };
    juce::String reportNote;
    std::unique_ptr<juce::FileChooser> chooser;
};
}


// Playlist: elenco delle basi in ordine di esecuzione, doppio clic per suonarne una
class PlaylistPanel : public juce::Component, private juce::ListBoxModel
{
public:
    PlaylistPanel (BellafrateProcessor& p, juce::LookAndFeel& lf) : proc (p)
    {
        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, C::recess);
        list.setColour (juce::ListBox::outlineColourId, C::recessEdge);
        list.setOutlineThickness (1);
        list.setTitle ("Playlist");
        addAndMakeVisible (list);
        for (auto* b : { &addCur, &addFile, &remove, &up, &down, &clear, &open, &save, &autoNext }) { addAndMakeVisible (*b); b->setLookAndFeel (&lf); }
        autoNext.setClickingTogglesState (true);
        autoAtt = ui::attach<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, "autonext", autoNext);
        autoNext.setTooltip ("Acceso: alla fine di una base parte la successiva. Spento: la successiva resta pronta, parte con PLAY");
        addCur.onClick = [this]
        {
            if (proc.currentSong() >= 0) proc.playlistAdd (juce::File (proc.songEntry (proc.currentSong()).path));
        };
        addFile.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Aggiungi basi alla playlist", userSongFolder(), songWildcard());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                                  [this] (const juce::FileChooser& fc) { for (auto& f : fc.getResults()) proc.playlistAdd (f); });
        };
        remove.onClick = [this] { proc.playlistRemove (list.getSelectedRow()); };
        up.onClick = [this] { const int r = list.getSelectedRow(); proc.playlistMove (r, -1); list.selectRow (r - 1); };
        down.onClick = [this] { const int r = list.getSelectedRow(); proc.playlistMove (r, 1); list.selectRow (r + 1); };
        clear.onClick = [this] { proc.playlistClear(); };
        open.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Apri una playlist", userSongFolder(), "*.m3u;*.m3u8");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.loadPlaylist (fc.getResult()); });
        };
        save.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Salva la playlist", userSongFolder().getChildFile ("Playlist.m3u"), "*.m3u");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      if (! f.hasFileExtension ("m3u;m3u8")) f = f.withFileExtension ("m3u");
                                      proc.savePlaylist (f);
                                  });
        };
        proc.onPlaylistChanged = [this] { list.updateContent(); list.repaint(); };
        setSize (560, 470);
    }
    ~PlaylistPanel() override
    {
        proc.onPlaylistChanged = nullptr;
        for (auto* b : { &addCur, &addFile, &remove, &up, &down, &clear, &open, &save, &autoNext }) b->setLookAndFeel (nullptr);
    }
    void paint (juce::Graphics& g) override
    {
        ui::paintChassis (g, getLocalBounds());
        ui::paintChip (g, { 12.f, 8.f, 96.f, 18.f }, "PLAYLIST");
        ui::paintPrinted (g, { 120.f, 8.f, 420.f, 18.f }, juce::String (proc.playlist().size()) + " BASI   DOPPIO CLIC PER SUONARE", 13.f,
                          juce::Justification::centredLeft, C::printDim);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12).withTrimmedTop (24);
        auto side = r.removeFromRight (150);
        r.removeFromRight (10);
        list.setBounds (r);
        for (auto* b : { &addCur, &addFile, &remove, &up, &down, &clear, &open, &save })
        {
            b->setBounds (side.removeFromTop (30));
            side.removeFromTop (6);
        }
        autoNext.setBounds (side.removeFromBottom (30));
    }
private:
    BellafrateProcessor& proc;
    juce::ListBox list;
    juce::TextButton addCur { "+ BASE SCELTA" }, addFile { "+ FILE" }, remove { "TOGLI" }, up { "SU" }, down { juce::String::fromUTF8 ("GIÙ") },
                     clear { "SVUOTA" }, open { "APRI .M3U" }, save { "SALVA .M3U" }, autoNext { "AUTO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAtt;
    std::unique_ptr<juce::FileChooser> chooser;

    int getNumRows() override { return proc.playlist().size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= proc.playlist().size()) return;
        if (selected) { g.setColour (C::keyEdge.withAlpha (0.6f)); g.fillRect (0, 0, w, h); }
        const bool cur = row == proc.playlistPos();
        if (cur) ui::paintLed (g, { 12.f, h * 0.5f }, 4.f, proc.shown.songPlaying.load() ? C::ledGreen : C::ledAmber, 1.f);
        g.setColour (C::printDim);
        g.setFont (ui::Fonts::label (15.f));
        g.drawText (juce::String (row + 1), juce::Rectangle<int> (22, 0, 28, h), juce::Justification::centredRight);
        g.setColour (cur ? C::print : C::print.withAlpha (0.85f));
        g.setFont (cur ? ui::Fonts::bold (16.f) : ui::Fonts::label (16.f));
        g.drawText (ui::upper (juce::File (proc.playlist()[row]).getFileNameWithoutExtension()), juce::Rectangle<int> (58, 0, w - 64, h),
                    juce::Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { proc.playlistSelect (row, true); }
};

BellafrateEditor::ArrButton& BellafrateEditor::arr (const char* text, Cmd cmd, int sec, const char* paramId)
{
    auto* a = arrButtons.add (new ArrButton());
    a->b.setButtonText (text);
    a->cmd = cmd;
    a->sec = sec;
    a->b.getProperties().set ("led", true);
    a->b.getProperties().set ("ledColour", ledGreen);
    a->b.setTitle (text);
    a->b.onClick = [this, cmd] { proc.sendCommand (cmd); };
    mbstudio::midi::tag (a->b, paramId);          // clic destro: MIDI Learn sul comando
    addAndMakeVisible (a->b);
    return *a;
}

BellafrateEditor::Knob& BellafrateEditor::knob (const char* id, const char* label)
{
    auto* k = knobs.add (new Knob());
    k->label = label;
    k->s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
    k->a = ui::attach<APVTS::SliderAttachment> (proc.params, id, k->s);
    mbstudio::midi::tag (k->s, id);
    addAndMakeVisible (k->s);
    return *k;
}

BellafrateEditor::Toggle& BellafrateEditor::toggle (const char* id, const char* text, const char* led)
{
    auto* t = toggles.add (new Toggle());
    t->b.setButtonText (text);
    t->b.setClickingTogglesState (true);
    t->b.getProperties().set ("ledColour", led);
    t->a = ui::attach<APVTS::ButtonAttachment> (proc.params, id, t->b);
    mbstudio::midi::tag (t->b, id);
    addAndMakeVisible (t->b);
    return *t;
}

BellafrateEditor::BellafrateEditor (BellafrateProcessor& p)
    : AudioProcessorEditor (p), proc (p), keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (styleBox);
    styleBox.setTitle ("Stile");
    styleBox.onChange = [this] { const int id = styleBox.getSelectedId(); if (id > 0 && id - 1 != proc.currentStyle()) { proc.selectStyle (id - 1); repaint(); } };
    for (auto* b : { &loadButton, &folderButton, &channelsButton, &panicButton, &tapButton }) addAndMakeVisible (*b);
    loadButton.setTooltip ("Carica uno stile: file MIDI MBStudio91 o stile Yamaha (.sty .prs .sst .bcs)");
    folderButton.setTooltip ("Apre la cartella degli stili: quelli che metti qui compaiono nell'elenco");
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Carica uno stile", userStyleFolder(), "*.mid;*.midi;*.sty;*.prs;*.sst;*.bcs");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            const auto err = proc.addStyleFile (f);
            message = err.isEmpty() ? juce::String ("STILE CARICATO: ") + ui::upper (f.getFileNameWithoutExtension())
                                    : juce::String ("NON CARICATO: ") + ui::upper (err);
            messageTicks = 120;
            refreshStyles();
            repaint();
        });
    };
    folderButton.onClick = [this] { proc.rescanUserFolder(); refreshStyles(); userStyleFolder().revealToUser(); };
    addAndMakeVisible (exportButton);
    exportButton.setTooltip ("Salva lo stile scelto come .sty Yamaha");
    exportButton.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "SFF1, UNA FASCIA (CONSIGLIATO)");
        m.addItem (2, "SFF2, TRE FASCE");
        m.addSeparator();
        m.addItem (3, "NUOVO STILE DA CLIP MIDI...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&exportButton), [this] (int r)
        {
            if (r < 1) return;
            if (r == 3)
            {
                // un file per sezione ("Main A.mid", "Fill B.mid", "Intro 1.mid"...) o per sezione e parte ("Main A - Basso.mid")
                chooser = std::make_unique<juce::FileChooser> ("Scegli le clip MIDI dello stile (tutte insieme)", userStyleFolder(), "*.mid;*.midi");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                                      [this] (const juce::FileChooser& fc)
                                      {
                                          const auto files = fc.getResults();
                                          if (files.isEmpty()) return;
                                          bool ok = false;
                                          const auto rep = proc.buildStyleFromClips (files, files[0].getParentDirectory().getFileName(), ok);
                                          message = (ok ? juce::String ("STILE CREATO: ") : juce::String ("STILE NON CREATO: ")) + ui::upper (rep);
                                          messageTicks = 200;
                                          refreshStyles();
                                          repaint();
                                      });
                return;
            }
            const auto fmt = r == 2 ? StyleFormat::Sff2 : StyleFormat::Sff1;
            const auto name = proc.currentStyle() >= 0 ? proc.styleEntryName (proc.currentStyle()) : juce::String ("Stile");
            chooser = std::make_unique<juce::FileChooser> ("Esporta lo stile in .sty", userStyleFolder().getChildFile (juce::File::createLegalFileName (name) + ".sty"), "*.sty");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this, fmt] (const juce::FileChooser& fc)
                                  {
                                      auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      f = f.withFileExtension ("sty");
                                      const auto err = proc.exportStyle (f, fmt);
                                      message = err.isEmpty() ? juce::String ("STILE ESPORTATO: ") + ui::upper (f.getFileName()) : juce::String ("ESPORTAZIONE NON RIUSCITA: ") + ui::upper (err);
                                      messageTicks = 150;
                                      proc.rescanUserFolder();
                                      refreshStyles();
                                      repaint();
                                  });
        });
    };
    channelsButton.onClick = [this] { showChannels(); };
    channelsButton.setTooltip ("Per ogni parte: suono interno, uscita MIDI o tutte e due, il suono (dallo stile o scelto) e il canale MIDI");
    panicButton.getProperties().set ("led", true);
    panicButton.getProperties().set ("ledColour", "ffff3b30");
    panicButton.onClick = [this] { proc.requestPanic(); proc.keyboardState.allNotesOff (0); panicFlash = 15; };
    tapButton.onClick = [this] { proc.sendCommand (Cmd::TempoTap); };
    mbstudio::midi::tag (tapButton, "tap");
    addAndMakeVisible (midiButtons);

    knob ("tempo", "TEMPO");
    knob ("transpose", "TRANSPOSE");
    knob ("split", "SPLIT");
    knob ("master", "VOLUME");
    toggle ("tempolock", "TEMPO LOCK", ledAmber);
    toggle ("synchost", "TEMPO DAW", ledAmber);

    arr ("INTRO 1", Cmd::Intro1, Intro1, "intro1"); arr ("INTRO 2", Cmd::Intro2, Intro2, "intro2"); arr ("INTRO 3", Cmd::Intro3, Intro3, "intro3");
    arr ("A", Cmd::VarA, MainA, "vara"); arr ("B", Cmd::VarB, MainB, "varb"); arr ("C", Cmd::VarC, MainC, "varc"); arr ("D", Cmd::VarD, MainD, "vard");
    arr ("FILL", Cmd::Fill, -2, "fill"); arr ("BREAK", Cmd::Break, Break, "break");
    arr ("ENDING 1", Cmd::Ending1, Ending1, "ending1"); arr ("ENDING 2", Cmd::Ending2, Ending2, "ending2"); arr ("ENDING 3", Cmd::Ending3, Ending3, "ending3");
    arr ("SYNC START", Cmd::SyncStart, -3, "syncstart");
    arr ("START / STOP", Cmd::StartStop, -4, "startstop");

    for (auto* item : { "FINGERED", "SINGLE FINGER" }) modeBox.addItem (item, modeBox.getNumItems() + 1);
    chordChBox.addItem ("SPLIT", 1);
    for (int c = 1; c <= 16; ++c) chordChBox.addItem ("CANALE " + juce::String (c), c + 1);
    modeA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "chordmode", modeBox);
    chordChA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "chordch", chordChBox);
    chordChBox.setTooltip ("SPLIT: accordi dalla sinistra del punto di split. CANALE: accordi da una zona MIDI della tastiera (per esempio una Yamaha CK)");
    addAndMakeVisible (modeBox);
    addAndMakeVisible (chordChBox);
    toggle ("memory", "MEMORIA");
    toggle ("bassinv", "BASSO RIVOLTATO");
    toggle ("lower", "SINISTRA SUONA");
    toggle ("autofill", "AUTO FILL");
    toggle ("internal", "SUONI INTERNI");
    toggle ("midiout", "USCITA MIDI");

    for (auto* box : { &rightBox, &lowerBox })
    {
        for (int i = 0; i < 128; ++i)
            box->addItem (juce::String (i + 1).paddedLeft ('0', 3) + " " + ui::upper (juce::String::fromUTF8 (GmSynth::gmName (i))), i + 1);
        addAndMakeVisible (*box);
    }
    rightA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "rightvoice", rightBox);
    lowerA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "lowervoice", lowerBox);
    mbstudio::midi::tag (rightBox, "rightvoice");
    mbstudio::midi::tag (lowerBox, "lowervoice");
    addAndMakeVisible (soundFontButton);
    soundFontButton.setTooltip ("Fino a quattro SoundFont (.sf2) caricati insieme. Il primo della cartella Documenti/MBStudio91/BellafrateArranger/Suoni parte da solo nel banco 1. In PARTI scegli il banco di ogni parte");
    soundFontButton.onClick = [this]
    {
        juce::PopupMenu m;
        for (int b = 0; b < BellafrateProcessor::numBanks; ++b)
        {
            const auto name = proc.soundFontName (b);
            const juce::String label = "BANCO " + juce::String (b + 1) + ": " + (name.isEmpty() ? juce::String ("VUOTO") : ui::upper (name));
            m.addItem (b + 1, label + (name.isEmpty() ? "  (CARICA)" : "  (CAMBIA)"), b == 0 || proc.soundFontName (0).isNotEmpty());
            if (b > 0 && name.isNotEmpty()) m.addItem (100 + b, juce::String ("    TOGLI IL BANCO ") + juce::String (b + 1));
        }
        m.addSeparator();
        m.addItem (99, "IN PARTI SCEGLI DA QUALE BANCO SUONA OGNI PARTE", false);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundFontButton), [this] (int r)
        {
            if (r >= 101 && r < 100 + BellafrateProcessor::numBanks)
            {
                const auto err = proc.removeSoundFont (r - 100);
                message = err.isEmpty() ? juce::String ("BANCO ") + juce::String (r - 99) + " TOLTO" : ui::upper (err);
                messageTicks = 150;
                repaint();
                return;
            }
            if (r < 1 || r > BellafrateProcessor::numBanks) return;
            const int bank = r - 1;
            chooser = std::make_unique<juce::FileChooser> ("Carica un SoundFont nel banco " + juce::String (bank + 1),
                                                           userStyleFolder().getParentDirectory().getChildFile ("Suoni"), "*.sf2");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, bank] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                message = juce::String ("CARICO ") + ui::upper (f.getFileName()) + "...";
                messageTicks = 150;
                repaint();
                const auto err = proc.loadSoundFont (f, bank);
                message = err.isEmpty() ? juce::String ("BANCO ") + juce::String (bank + 1) + ": " + ui::upper (f.getFileNameWithoutExtension())
                                        : juce::String ("SOUNDFONT NON CARICATO: ") + ui::upper (err);
                messageTicks = 150;
                repaint();
            });
        });
    };

    for (int i = 0; i < NumOutParts; ++i)
    {
        const int part = stripOrder[i];
        auto* s = strips.add (new Strip());
        s->fa = ui::attach<APVTS::SliderAttachment> (proc.params, partParam ("vol", part), s->fader);
        mbstudio::midi::tag (s->fader, partParam ("vol", part));
        addAndMakeVisible (s->fader);
        if (part < NumParts)
        {
            s->mute.setClickingTogglesState (true);
            s->mute.getProperties().set ("ledColour", "ffff3b30");
            s->ma = ui::attach<APVTS::ButtonAttachment> (proc.params, partParam ("mute", part), s->mute);
            mbstudio::midi::tag (s->mute, partParam ("mute", part));
            addAndMakeVisible (s->mute);
        }
    }

    addAndMakeVisible (songBox);
    songBox.setTitle ("Base");
    songBox.setTextWhenNothingSelected ("NESSUNA BASE: CARICA UN .MID O .KAR");
    songBox.onChange = [this] { const int id = songBox.getSelectedId(); if (id > 0 && id - 1 != proc.currentSong()) proc.selectSong (id - 1); };
    for (auto* b : { &songLoad, &songFolder, &songPlay, &songPause }) addAndMakeVisible (*b);
    songLoad.setTooltip ("Carica una base: file MIDI (.mid) o karaoke (.kar)");
    songFolder.setTooltip ("Apre la cartella delle basi: quelle che metti qui compaiono nell'elenco");
    songLoad.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Carica una base: MIDI, karaoke o audio", userSongFolder(), songWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            const auto err = proc.addSongFile (f);
            message = err.isEmpty() ? juce::String ("BASE: ") + ui::upper (f.getFileNameWithoutExtension()) : juce::String ("BASE NON CARICATA: ") + ui::upper (err);
            messageTicks = 150;
            refreshSongs();
            repaint();
        });
    };
    songFolder.onClick = [this] { proc.rescanSongs(); refreshSongs(); userSongFolder().revealToUser(); };
    for (auto* b : { &songPlay, &songPause }) b->getProperties().set ("led", true);
    songPlay.getProperties().set ("ledColour", ledGreen);
    songPause.getProperties().set ("ledColour", ledAmber);
    songPlay.onClick = [this] { proc.sendSongCommand (SongCmd::PlayStop); };
    for (auto* b : { &songPrev, &songNext, &songList }) addAndMakeVisible (*b);
    songPrev.onClick = [this] { proc.playlistStep (-1); };
    songNext.onClick = [this] { proc.playlistStep (1); };
    mbstudio::midi::tag (songPrev, "songprev");
    mbstudio::midi::tag (songNext, "songnext");
    mbstudio::midi::tag (songPlay, "songplay");
    songList.setTooltip ("Apre la playlist: ordine delle basi, AUTO per passare da sola alla successiva");
    songList.onClick = [this]
    {
        auto panel = std::make_unique<PlaylistPanel> (proc, lnf);
        panel->setLookAndFeel (&lnf);
        juce::CallOutBox::launchAsynchronously (std::move (panel), songList.getScreenBounds(), nullptr);
    };
    songPause.onClick = [this] { proc.sendSongCommand (SongCmd::Pause); };
    for (int b = 0; b < BellafrateProcessor::numBanks; ++b) songBankBox.addItem ("BANCO " + juce::String (b + 1), b + 1);
    for (auto* item : { "INTERNO", "MIDI", "INTERNO + MIDI" }) songDestBox.addItem (item, songDestBox.getNumItems() + 1);
    songBankA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "songbank", songBankBox);
    songDestA = ui::attach<APVTS::ComboBoxAttachment> (proc.params, "songdest", songDestBox);
    songSpeedA = ui::attach<APVTS::SliderAttachment> (proc.params, "songspeed", songSpeed);
    songLevelA = ui::attach<APVTS::SliderAttachment> (proc.params, "songvol", songLevel);
    for (auto* sl : { &songSpeed, &songLevel }) { sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22); addAndMakeVisible (*sl); }
    for (auto* c : { &songBankBox, &songDestBox }) addAndMakeVisible (*c);
    mbstudio::midi::tag (songSpeed, "songspeed");
    mbstudio::midi::tag (songLevel, "songvol");
    refreshSongs();

    // registrazioni: MEMORIZZA e poi un numero salva, il numero da solo richiama
    addAndMakeVisible (regStore);
    regStore.setClickingTogglesState (true);
    regStore.getProperties().set ("led", true);
    regStore.getProperties().set ("ledColour", "ffff3b30");
    regStore.setTooltip ("Acceso: il prossimo numero premuto memorizza lo stato attuale");
    for (int i = 0; i < BellafrateProcessor::numRegs; ++i)
    {
        auto* b = regButtons.add (new juce::TextButton (juce::String (i + 1)));
        b->getProperties().set ("led", true);
        b->getProperties().set ("ledColour", ledGreen);
        b->onClick = [this, i]
        {
            if (regStore.getToggleState())
            {
                proc.storeRegistration (i);
                regStore.setToggleState (false, juce::dontSendNotification);
                message = "MEMORIZZATA LA REGISTRAZIONE " + juce::String (i + 1);
            }
            else if (proc.registration (i).used)
            {
                proc.recallRegistration (i);
                message = "REGISTRAZIONE " + juce::String (i + 1) + ": " + ui::upper (proc.registration (i).name);
            }
            else message = "REGISTRAZIONE " + juce::String (i + 1) + " VUOTA: PREMI MEMORIZZA E POI IL NUMERO";
            messageTicks = 120;
            refreshRegs();
            repaint();
        };
        mbstudio::midi::tag (*b, "reg" + juce::String (i + 1));
        addAndMakeVisible (b);
    }
    for (auto* b : { &regBankButton, &regPrev, &regNext, &padButton }) addAndMakeVisible (*b);
    regPrev.onClick = [this] { proc.stepRegBank (-1); refreshRegs(); };
    regNext.onClick = [this] { proc.stepRegBank (1); refreshRegs(); };
    mbstudio::midi::tag (regPrev, "regbankdown");
    mbstudio::midi::tag (regNext, "regbankup");
    regPrev.setTooltip ("Banco di registrazioni precedente (file nella cartella Registrazioni)");
    regNext.setTooltip ("Banco di registrazioni successivo");
    regBankButton.onClick = [this] { showRegBankMenu(); };
    padButton.getProperties().set ("led", true);
    padButton.setTooltip ("Launchpad Mini o Push 2 come pannello: registrazioni, varianti, intro, finali e basi");
    padButton.onClick = [this] { showPadMenu(); };
    proc.onRegistrationsChanged = [this] { refreshRegs(); };
    refreshRegs();

    keyboard.setAvailableRange (24, 96);
    keyboard.setOctaveForMiddleC (4);
    keyboard.setScrollButtonWidth (22);
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, C::ledGreen.withAlpha (0.6f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, C::ledBlue.withAlpha (0.25f));
    addAndMakeVisible (keyboard);

    addAndMakeVisible (midiOverlay);
    refreshStyles();
    setSize (W, H);
    ui::makeAccessible (*this);
    ui::installStandaloneMenu ("https://github.com/mircobi-lab/BellafrateArranger#readme");
    startTimerHz (30);
}

BellafrateEditor::~BellafrateEditor() { proc.onRegistrationsChanged = nullptr; setLookAndFeel (nullptr); }

void BellafrateEditor::refreshStyles()
{
    styleBox.clear (juce::dontSendNotification);
    bool user = false;
    styleBox.addSectionHeading ("MBSTUDIO91");
    for (int i = 0; i < proc.numStyles(); ++i)
    {
        const auto& e = proc.styleEntry (i);
        if (e.source != "MBSTUDIO91" && ! user) { styleBox.addSectionHeading ("STILI CARICATI"); user = true; }
        const juce::String fmt = e.style->format == "MBSTUDIO91" ? juce::String() : juce::String ("  (") + e.style->format.c_str() + ")";
        styleBox.addItem (ui::upper (e.name) + fmt, i + 1);
    }
    styleBox.setSelectedId (proc.currentStyle() + 1, juce::dontSendNotification);
    lastStyleCount = proc.numStyles();
}

void BellafrateEditor::refreshRegs()
{
    for (int i = 0; i < regButtons.size(); ++i)
    {
        auto* b = regButtons[i];
        const auto& r = proc.registration (i);
        b->setToggleState (i == proc.lastRegistration(), juce::dontSendNotification);
        b->setColour (juce::TextButton::textColourOffId, r.used ? C::print : C::printDim.withAlpha (0.55f));
        b->setTooltip (r.used ? ui::upper (r.name) + (r.mainVar >= 0 ? juce::String (" ") + juce::String::charToString ((juce::juce_wchar) ('A' + r.mainVar)) : juce::String())
                              : juce::String ("Vuota"));
    }
    regBankButton.setButtonText (ui::upper (proc.regBankName()) + (proc.regBankModified() ? " *" : ""));
}

void BellafrateEditor::showRegBankMenu()
{
    juce::PopupMenu m;
    const auto files = proc.regBankFiles();
    for (int i = 0; i < files.size(); ++i)
        m.addItem (1 + i, ui::upper (files[i].getFileNameWithoutExtension()), true, files[i] == proc.regBankFile());
    if (files.isEmpty()) m.addItem (-1, "NESSUN BANCO SALVATO", false);
    m.addSeparator();
    m.addItem (900, "NUOVO BANCO");
    m.addItem (901, "SALVA BANCO", proc.regBankFile().existsAsFile());
    m.addItem (902, "SALVA CON NOME...");
    if (proc.lastRegistration() >= 0)
        m.addItem (903, "CANCELLA LA REGISTRAZIONE " + juce::String (proc.lastRegistration() + 1));
    m.addItem (904, "APRI LA CARTELLA");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&regBankButton), [this, files] (int r)
    {
        if (r >= 1 && r <= files.size()) proc.loadRegBank (files[r - 1]);
        else if (r == 900) proc.newRegBank();
        else if (r == 901) proc.saveRegBank (proc.regBankFile());
        else if (r == 902)
        {
            chooser = std::make_unique<juce::FileChooser> ("Salva il banco di registrazioni", userRegFolder().getChildFile ("Banco.bfareg"), "*.bfareg");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      auto f = fc.getResult();
                                      if (f == juce::File()) return;
                                      proc.saveRegBank (f.withFileExtension ("bfareg"));
                                      refreshRegs();
                                  });
        }
        else if (r == 903) proc.clearRegistration (proc.lastRegistration());
        else if (r == 904) userRegFolder().revealToUser();
        refreshRegs();
    });
}

void BellafrateEditor::showPadMenu()
{
    juce::PopupMenu m;
    auto& pd = proc.surface();
    const auto k = pd.kind();
    m.addItem (4, "AUTOMATICO: PUSH 2, POI LAUNCHPAD MINI", true, k == ControlSurface::Auto);
    m.addItem (2, "LAUNCHPAD MINI (PRIMA SERIE)", true, k == ControlSurface::LaunchpadMini);
    m.addItem (3, juce::String::fromUTF8 ("PUSH 2 (MODALITÀ USER)"), true, k == ControlSurface::Push2);
    m.addItem (1, "NESSUNA", true, k == ControlSurface::None);
    m.addSeparator();
    if (k != ControlSurface::None)
    {
        m.addItem (-1, pd.connected() ? "COLLEGATA: " + ui::upper (pd.portName()) : juce::String ("NESSUN CONTROLLER: CERCO OGNI 2 SECONDI"), false);
        if (pd.connected() && ! pd.inputOpen()) m.addItem (-1, "TASTI NON ANCORA LETTI: CERCO LA PORTA DI INGRESSO", false);
    }
    const auto ports = pd.controllerPorts();
    if (ports.isEmpty()) m.addItem (-1, "IL SISTEMA NON VEDE PORTE PUSH O LAUNCHPAD", false);
    for (auto& p : ports) m.addItem (-1, ui::upper (p), false);
    m.addSeparator();
    m.addItem (5, "MOSTRA IL REGISTRO DELLE PORTE");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&padButton), [this] (int r)
    {
        if (r == 1) proc.surface().setKind (ControlSurface::None);
        if (r == 2) proc.surface().setKind (ControlSurface::LaunchpadMini);
        if (r == 3) proc.surface().setKind (ControlSurface::Push2);
        if (r == 4) proc.surface().setKind (ControlSurface::Auto);
        if (r == 5) juce::FileLogger::getSystemLogFileFolder().getChildFile ("MBStudio91").getChildFile ("BellafrateArranger-Pad.log").revealToUser();
    });
}

void BellafrateEditor::refreshSongs()
{
    songBox.clear (juce::dontSendNotification);
    for (int i = 0; i < proc.numSongs(); ++i) songBox.addItem (ui::upper (proc.songEntry (i).name), i + 1);
    if (proc.currentSong() >= 0) songBox.setSelectedId (proc.currentSong() + 1, juce::dontSendNotification);
    lastSongCount = proc.numSongs();
}

void BellafrateEditor::paintLyrics (juce::Graphics& g, juce::Rectangle<float> r)
{
    // titolo, riga cantata (la parte già cantata accesa in ambra) e riga seguente
    const int idx = proc.currentSong();
    if (idx < 0) return;
    const auto* sg = proc.songEntry (idx).song.get();
    if (sg == nullptr) return;
    juce::String head ("BASE");
    if (proc.playlistPos() >= 0) head << "   PLAYLIST " << (proc.playlistPos() + 1) << " DI " << proc.playlist().size();
    ui::paintPrinted (g, r.removeFromTop (18), head, 14.f, juce::Justification::centredLeft, C::printDim);
    g.setColour (C::print);
    g.setFont (ui::Fonts::display (30.f));
    g.drawFittedText (ui::upper (juce::String::fromUTF8 (sg->title.c_str())), r.removeFromTop (36).toNearestInt(), juce::Justification::centredLeft, 1);
    if (sg->lyrics.empty())
    {
        ui::paintPrinted (g, r.removeFromTop (24), proc.shown.songPaused.load() ? "IN PAUSA" : "BASE SENZA TESTO", 15.f, juce::Justification::centredLeft, C::printDim);
        return;
    }
    const int syl = proc.shown.songSyllable.load();
    std::vector<int> starts;
    for (int i = 0; i < (int) sg->lyrics.size(); ++i) if (sg->lyrics[(size_t) i].newLine || i == 0) starts.push_back (i);
    int line = 0;
    for (int k = 0; k < (int) starts.size(); ++k) if (starts[(size_t) k] <= std::max (0, syl)) line = k;
    auto lineText = [&] (int k, int upTo, juce::String& sung, juce::String& rest)
    {
        const int a = starts[(size_t) k], b = k + 1 < (int) starts.size() ? starts[(size_t) (k + 1)] : (int) sg->lyrics.size();
        for (int i = a; i < b; ++i) (i <= upTo ? sung : rest) += juce::String::fromUTF8 (sg->lyrics[(size_t) i].text.c_str());
    };
    juce::String sung, rest, s2, n2;
    lineText (line, syl, sung, rest);
    if (line + 1 < (int) starts.size()) lineText (line + 1, -1, s2, n2);
    r.removeFromTop (6);
    auto big = r.removeFromTop (44);
    float size = 36.f;
    auto font = ui::Fonts::bold (size);
    while (size > 18.f && juce::GlyphArrangement::getStringWidth (font, sung + rest) > big.getWidth()) { size -= 2.f; font = ui::Fonts::bold (size); }
    const float wSung = juce::GlyphArrangement::getStringWidth (font, sung);
    g.setFont (font);
    g.setColour (C::ledAmber);
    g.drawText (sung, big.withWidth (wSung + 2), juce::Justification::centredLeft, false);
    g.setColour (C::print);
    g.drawText (rest, big.withTrimmedLeft (wSung), juce::Justification::centredLeft, false);
    g.setColour (C::printDim);
    g.setFont (ui::Fonts::label (22.f));
    g.drawFittedText (n2, r.removeFromTop (30).toNearestInt(), juce::Justification::centredLeft, 1);
}

void BellafrateEditor::showChannels()
{
    juce::StringArray banks;
    for (int b = 0; b < BellafrateProcessor::numBanks; ++b)
    {
        const auto n = proc.soundFontName (b);
        banks.add (juce::String (b + 1) + " " + (n.isEmpty() ? juce::String ("(VUOTO)") : ui::upper (n)));
    }
    auto panel = std::make_unique<PartsPanel> (proc.params, banks, proc);
    panel->setLookAndFeel (&lnf);
    juce::CallOutBox::launchAsynchronously (std::move (panel), channelsButton.getScreenBounds(), nullptr);
}

void BellafrateEditor::timerCallback()
{
    ++blink;
    const bool flash = (blink / 8) % 2 == 0;
    auto& s = proc.shown;
    const bool playing = s.playing.load();
    const int sec = s.section.load(), pend = s.pending.load(), var = s.mainVar.load(), intro = s.introArmed.load();
    for (auto* a : arrButtons)
    {
        bool lit = false;
        const char* col = ledGreen;
        if (isIntro (a->sec)) { lit = (playing && sec == a->sec) || (intro == a->sec && flash) || (pend == a->sec && flash); col = playing && sec == a->sec ? ledGreen : ledAmber; }
        else if (isMain (a->sec))
        {
            if (pend == a->sec) { lit = flash; col = ledAmber; }
            else { lit = var == a->sec; col = playing && sec == a->sec ? ledGreen : ledAmber; }
            if (playing && isFill (sec) && var == a->sec) { lit = flash; col = ledGreen; }
        }
        else if (a->sec == -2) lit = playing && isFill (sec);
        else if (a->sec == Break) lit = playing && sec == Break;
        else if (isEnding (a->sec)) { lit = (playing && sec == a->sec) || (pend == a->sec && flash); col = sec == a->sec ? ledGreen : ledAmber; }
        else if (a->sec == -3) { lit = s.syncArmed.load() && flash; col = ledAmber; }
        else if (a->sec == -4) lit = playing && (s.beat.load() <= 1 || ! flash);
        a->b.getProperties().set ("ledColour", col);
        a->b.setToggleState (lit, juce::dontSendNotification);
    }
    {
        const auto& pd = proc.surface();
        padButton.getProperties().set ("ledColour", pd.connected() ? ledGreen : ledAmber);
        padButton.setToggleState (pd.connected() || (pd.kind() != ControlSurface::None && pd.kind() != ControlSurface::Auto && flash), juce::dontSendNotification);
    }
    songPlay.setToggleState (s.songPlaying.load() && (! s.songPaused.load()), juce::dontSendNotification);
    songPause.setToggleState (s.songPaused.load() && flash, juce::dontSendNotification);
    if (proc.numSongs() != lastSongCount || (proc.currentSong() >= 0 && songBox.getSelectedId() != proc.currentSong() + 1)) refreshSongs();
    {
        if (proc.songLoading()) { message = "CARICO LA BASE AUDIO..."; messageTicks = 6; }
        const int st = ((int) (s.audioPos.load() * 4) << 8) ^ (s.songPlaying.load() ? 1 : 0) | (s.songPaused.load() ? 2 : 0) | (s.songSyllable.load() + 1) << 2 ^ ((int) s.songPos.load() << 20);
        if (st != lastSongState) { lastSongState = st; repaint (display); }
    }
    if (panicFlash > 0) { --panicFlash; panicButton.setToggleState (panicFlash > 0, juce::dontSendNotification); }
    if (messageTicks > 0 && --messageTicks == 0) repaint (display);

    const double tap = s.tapBpm.load();
    if (tap > 0 && std::abs (tap - lastTap) > 0.01)
    {
        lastTap = tap;
        if (auto* t = proc.params.getParameter ("tempo")) t->setValueNotifyingHost (t->convertTo0to1 ((float) tap));
    }

    const int act = s.activity.exchange (0);
    for (int i = 0; i < NumOutParts; ++i)
    {
        auto* st = strips[i];
        st->level = (act & (1 << stripOrder[i])) ? 1.f : st->level * 0.82f;
    }
    if (proc.numStyles() != lastStyleCount || styleBox.getSelectedId() != proc.currentStyle() + 1) refreshStyles();

    const int state = (playing ? 1 : 0) | (sec + 2) << 1 | (pend + 2) << 6 | (s.bar.load() & 255) << 11 | (s.beat.load() & 15) << 19
                      | (s.chordValid.load() ? 1 : 0) << 23 | s.chordRoot.load() << 24 | (s.chordType.load() & 31) << 28;
    if (state != lastState || s.chordBass.load() >= 0) { lastState = state; repaint (display); }
    repaint (mixArea.withHeight (40));
    repaint (tempoArea);
}

void BellafrateEditor::paintDisplay (juce::Graphics& g, juce::Rectangle<float> r)
{
    ui::paintRecess (g, r);
    auto& s = proc.shown;
    auto in = r.reduced (16, 10);
    const bool songMode = s.songPlaying.load();
    if (songMode && s.songIsAudio.load())
    {
        // base audio: titolo, tempo trascorso e totale, barra, velocità e tonalità
        auto right = in.removeFromRight (180);
        auto left = in.withTrimmedRight (16);
        juce::String head ("BASE AUDIO");
        if (proc.playlistPos() >= 0) head << "   PLAYLIST " << (proc.playlistPos() + 1) << " DI " << proc.playlist().size();
        ui::paintPrinted (g, left.removeFromTop (18), head, 14.f, juce::Justification::centredLeft, C::printDim);
        g.setColour (C::print);
        g.setFont (ui::Fonts::display (30.f));
        const juce::String title = proc.currentSong() >= 0 ? proc.songEntry (proc.currentSong()).name : juce::String();
        g.drawFittedText (ui::upper (title), left.removeFromTop (36).toNearestInt(), juce::Justification::centredLeft, 1);
        auto mmss = [] (double t) { const int x = (int) std::floor (juce::jmax (0.0, t)); return juce::String (x / 60) + ":" + juce::String (x % 60).paddedLeft ('0', 2); };
        const double pos = s.audioPos.load(), len = s.audioLen.load();
        left.removeFromTop (8);
        g.setFont (ui::Fonts::thin (44.f));
        g.drawText (mmss (pos) + " / " + mmss (len), left.removeFromTop (48), juce::Justification::centredLeft, false);
        auto bar = left.removeFromTop (10).withTrimmedTop (4).withWidth (juce::jmin (left.getWidth(), 520.f));
        g.setColour (C::recessEdge);
        g.fillRect (bar);
        g.setColour (s.songPaused.load() ? C::ledAmber : C::ledGreen);
        g.fillRect (bar.withWidth (len > 0 ? bar.getWidth() * (float) juce::jlimit (0.0, 1.0, pos / len) : 0.f));
        g.setColour (C::recessEdge);
        g.drawVerticalLine ((int) right.getX(), right.getY() + 4, right.getBottom() - 4);
        right.removeFromLeft (16);
        const int speed = juce::roundToInt (proc.params.getRawParameterValue ("songspeed")->load() * 100.f);
        const int tr = juce::roundToInt (proc.params.getRawParameterValue ("transpose")->load());
        ui::paintPrinted (g, right.removeFromTop (18), juce::String::fromUTF8 ("VELOCITÀ"), 14.f, juce::Justification::centredLeft, C::printDim);
        g.setColour (C::print);
        g.setFont (ui::Fonts::thin (44.f));
        g.drawText (juce::String (speed) + "%", right.removeFromTop (48), juce::Justification::centredLeft, false);
        ui::paintPrinted (g, right.removeFromTop (18), "TONO", 14.f, juce::Justification::centredLeft, C::printDim);
        g.setColour (C::print);
        g.setFont (ui::Fonts::bold (24.f));
        g.drawText ((tr > 0 ? "+" : "") + juce::String (tr) + (tr == 1 || tr == -1 ? " SEMITONO" : " SEMITONI"), right.removeFromTop (30), juce::Justification::centredLeft, false);
        if (s.songPaused.load()) ui::paintPrinted (g, right.removeFromTop (20), "PAUSA", 16.f, juce::Justification::centredLeft, C::ledAmber);
        return;
    }
    if (songMode)
    {
        // base in corso: testo al posto di accordo e stile, a destra tempo e battuta della base
        const auto* sg = proc.currentSong() >= 0 ? proc.songEntry (proc.currentSong()).song.get() : nullptr;
        auto right = in.removeFromRight (180);
        paintLyrics (g, in.withTrimmedRight (16));
        g.setColour (C::recessEdge);
        g.drawVerticalLine ((int) right.getX(), right.getY() + 4, right.getBottom() - 4);
        right.removeFromLeft (16);
        const double bpb = sg != nullptr ? sg->beatsPerBar() : 4.0;
        const double pos = s.songPos.load();
        ui::paintPrinted (g, right.removeFromTop (18), juce::String ("BATTUTA ") + juce::String ((int) std::floor (pos / bpb) + 1), 14.f,
                          juce::Justification::centredLeft, C::printDim);
        g.setColour (C::print);
        g.setFont (ui::Fonts::thin (60.f));
        auto bpmRow = right.removeFromTop (66);
        g.drawText (juce::String (juce::roundToInt (s.songBpm.load())), bpmRow.removeFromLeft (110), juce::Justification::centredLeft, false);
        ui::paintPrinted (g, bpmRow, "BPM", 16.f, juce::Justification::bottomLeft, C::printDim);
        const int beats = sg != nullptr ? juce::jlimit (1, 12, sg->sigNum) : 4;
        const int cur = (int) std::floor (std::fmod (pos, bpb) / (bpb / beats)) + 1;
        auto leds = right.removeFromTop (24);
        for (int b = 1; b <= beats; ++b)
            ui::paintLed (g, { leds.getX() + 10.f + (b - 1) * 14.f, leds.getCentreY() }, 5.f, b == 1 ? C::ledRed : C::ledGreen, cur == b && ! s.songPaused.load() ? 1.f : 0.f);
        if (s.songPaused.load()) ui::paintPrinted (g, right.removeFromTop (22), "PAUSA", 16.f, juce::Justification::centredLeft, C::ledAmber);
        return;
    }

    // accordo
    auto left = in.removeFromLeft (230);
    ui::paintPrinted (g, left.removeFromTop (18), "ACCORDO", 14.f, juce::Justification::centredLeft, C::printDim);
    Chord c;
    c.valid = s.chordValid.load(); c.root = s.chordRoot.load(); c.type = s.chordType.load(); c.bass = s.chordBass.load();
    g.setColour (c.valid ? C::print : C::printDim);
    g.setFont (ui::Fonts::thin (66.f));
    g.drawFittedText (juce::String::fromUTF8 (chordName (c).c_str()), left.removeFromTop (78).toNearestInt(), juce::Justification::centredLeft, 1);
    const int tr = juce::roundToInt (proc.params.getRawParameterValue ("transpose")->load());
    if (tr != 0) ui::paintPrinted (g, left.removeFromTop (20), juce::String ("TRANSPOSE ") + (tr > 0 ? "+" : "") + juce::String (tr), 14.f, juce::Justification::centredLeft, C::ledAmber);

    in.removeFromLeft (10);
    g.setColour (C::recessEdge);
    g.drawVerticalLine ((int) in.getX(), in.getY() + 4, in.getBottom() - 4);
    in.removeFromLeft (16);

    // stile e sezioni
    auto mid = in.removeFromLeft (370);
    ui::paintPrinted (g, mid.removeFromTop (18), "STILE", 14.f, juce::Justification::centredLeft, C::printDim);
    const auto& e = proc.styleEntry (juce::jlimit (0, proc.numStyles() - 1, proc.currentStyle()));
    g.setColour (C::print);
    g.setFont (ui::Fonts::display (34.f));
    g.drawFittedText (ui::upper (e.name), mid.removeFromTop (40).toNearestInt(), juce::Justification::centredLeft, 1);
    const auto* st = e.style.get();
    const juce::String info = juce::String (st->sigNum) + "/" + juce::String (st->sigDen) + "   " + juce::String (juce::roundToInt (st->tempo)) + " BPM ORIGINALI   "
                              + (st->format == "MBSTUDIO91" ? juce::String ("MBSTUDIO91") : juce::String ("YAMAHA ") + st->format.c_str());
    ui::paintPrinted (g, mid.removeFromTop (20), info, 14.f, juce::Justification::centredLeft, C::printDim);
    mid.removeFromTop (8);
    const int sec = s.section.load(), pend = s.pending.load();
    juce::String now = s.playing.load() ? juce::String (secName (sec)) : juce::String ("FERMO");
    if (! s.playing.load() && s.syncArmed.load()) now = "SYNC START: SUONA UN ACCORDO";
    else if (! s.playing.load() && s.introArmed.load() >= 0) now = juce::String ("PRONTA: ") + secName (s.introArmed.load());
    g.setFont (ui::Fonts::display (26.f));
    g.setColour (s.playing.load() ? C::ledGreen : C::print);
    g.drawText (now, mid.removeFromTop (30), juce::Justification::centredLeft, true);
    if (pend >= 0) ui::paintPrinted (g, mid.removeFromTop (20), juce::String ("PROSSIMA: ") + secName (pend), 15.f, juce::Justification::centredLeft, C::ledAmber);
    if (messageTicks > 0) ui::paintPrinted (g, mid.removeFromTop (20), message, 14.f, juce::Justification::centredLeft, C::ledAmber);

    // tempo e battuta
    in.removeFromLeft (10);
    g.setColour (C::recessEdge);
    g.drawVerticalLine ((int) in.getX(), in.getY() + 4, in.getBottom() - 4);
    in.removeFromLeft (16);
    ui::paintPrinted (g, in.removeFromTop (18), s.playing.load() ? juce::String ("BATTUTA ") + juce::String (s.bar.load()) : juce::String ("TEMPO"), 14.f,
                      juce::Justification::centredLeft, C::printDim);
    g.setColour (C::print);
    g.setFont (ui::Fonts::thin (60.f));
    auto bpmRow = in.removeFromTop (66);
    g.drawText (juce::String (juce::roundToInt (s.bpm.load())), bpmRow.removeFromLeft (110), juce::Justification::centredLeft, false);
    ui::paintPrinted (g, bpmRow, "BPM", 16.f, juce::Justification::bottomLeft, C::printDim);
    const int beats = juce::jlimit (1, 12, st->sigNum);
    auto leds = in.removeFromTop (24);
    for (int b = 1; b <= beats; ++b)
    {
        const bool lit = s.playing.load() && s.beat.load() == b;
        ui::paintLed (g, { leds.getX() + 10.f + (b - 1) * 24.f, leds.getCentreY() }, 6.f, b == 1 ? C::ledRed : C::ledGreen, lit ? 1.f : 0.f);
    }
}

void BellafrateEditor::paint (juce::Graphics& g)
{
    ui::paintChassis (g, getLocalBounds());
    ui::paintBrand (g, brandArea.toFloat().withSizeKeepingCentre ((float) brandArea.getWidth(), 24.f), "BELLAFRATE ARRANGER");
    ui::paintLogo (g, mixArea.toFloat().removeFromBottom (24).removeFromRight (150), false, ui::Imprint::debossed, juce::Justification::right);

    auto chip = [&] (juce::Rectangle<int> area, const char* title)
    {
        ui::paintEngravedLine (g, { (float) area.getX(), (float) area.getY() - 6.f }, { (float) area.getRight(), (float) area.getY() - 6.f });
        ui::paintChip (g, area.toFloat().withHeight (20).withWidth (juce::GlyphArrangement::getStringWidth (ui::Fonts::display (16.f), title) + 14.f), title);
    };

    paintDisplay (g, display.toFloat());

    // etichette delle manopole
    for (auto* k : knobs)
        ui::paintPrinted (g, k->s.getBounds().toFloat().withHeight (18).translated (0, -20), k->label, 15.f, juce::Justification::centred);

    chip (arrArea, "ARRANGER");
    chip (setArea, "ACCORDI");
    chip (regArea, "REGISTRAZIONI");
    ui::paintPrinted (g, modeBox.getBounds().toFloat().translated (0, -20).withHeight (18), "RICONOSCIMENTO", 14.f, juce::Justification::centredLeft, C::printDim);
    ui::paintPrinted (g, chordChBox.getBounds().toFloat().translated (0, -20).withHeight (18), "ACCORDI DA", 14.f, juce::Justification::centredLeft, C::printDim);
    chip (soundArea, "SUONI");
    ui::paintPrinted (g, rightBox.getBounds().toFloat().translated (0, -20).withHeight (18), "SUONO DESTRA", 14.f, juce::Justification::centredLeft, C::printDim);
    ui::paintPrinted (g, lowerBox.getBounds().toFloat().translated (0, -20).withHeight (18), "SUONO SINISTRA", 14.f, juce::Justification::centredLeft, C::printDim);
    {
        const auto sf = proc.soundFontName();
        juce::String line = "BANCHI:";
        for (int b = 0; b < BellafrateProcessor::numBanks; ++b)
            if (proc.soundFontName (b).isNotEmpty()) line << "  " << juce::String (b + 1) << " " << ui::upper (proc.soundFontName (b));
        ui::paintPrinted (g, soundArea.toFloat().withTrimmedTop (122).withHeight (18),
                          sf.isEmpty() ? juce::String ("NESSUN SOUNDFONT: SUONI DI PROVA. CARICA UN .SF2 CON SOUNDFONT") : line,
                          14.f, juce::Justification::centredLeft, sf.isEmpty() ? C::ledAmber : C::printDim);
    }
    chip (mixArea, "MIXER");
    if (! songArea.isEmpty())
    {
        ui::paintEngravedLine (g, { (float) songArea.getX() - 12.f, (float) songArea.getY() + 4 }, { (float) songArea.getX() - 12.f, (float) songArea.getBottom() - 30 });
        ui::paintChip (g, songArea.toFloat().withHeight (20).withWidth (128), "BASE MIDI / KAR");
        ui::paintPrinted (g, songSpeed.getBounds().toFloat().translated (0, -16).withHeight (15), juce::String::fromUTF8 ("VELOCITÀ"), 14.f, juce::Justification::centredLeft, C::printDim);
        ui::paintPrinted (g, songLevel.getBounds().toFloat().translated (0, -16).withHeight (15), "VOLUME BASE", 14.f, juce::Justification::centredLeft, C::printDim);
    }

    for (int i = 0; i < strips.size(); ++i)
    {
        auto* s = strips[i];
        const auto fb = s->fader.getBounds().toFloat();
        ui::paintPrinted (g, { fb.getX() - 10, (float) mixArea.getY() + 26, fb.getWidth() + 20, 18 }, stripNames[i], 15.f, juce::Justification::centred);
        ui::paintLed (g, { fb.getCentreX(), (float) mixArea.getY() + 52 }, 4.f, stripOrder[i] >= NumParts ? C::ledBlue : C::ledGreen, s->level);
        const int d = juce::roundToInt (proc.params.getRawParameterValue (partParam ("dest", stripOrder[i]))->load());
        const int vc = stripOrder[i] < NumParts ? juce::roundToInt (proc.params.getRawParameterValue (partParam ("voice", stripOrder[i]))->load()) : 0;
        juce::String tag = d == DestMidi ? "MIDI" : d == DestBoth ? "INT + MIDI" : "INT";
        if (vc > 0) tag += " *";
        const int bk = juce::roundToInt (proc.params.getRawParameterValue (partParam ("bank", stripOrder[i]))->load());
        if (bk > 0) tag += " B" + juce::String (bk + 1);
        ui::paintPrinted (g, { fb.getX() - 14, fb.getBottom() + 2.f, fb.getWidth() + 28, 16 }, tag, 13.f, juce::Justification::centred,
                          d == DestInternal ? C::printDim : C::ledAmber);
    }
    if (strips.size() > 8)
    {
        const float x = (strips[7]->fader.getBounds().getRight() + strips[8]->fader.getBounds().getX()) * 0.5f;
        ui::paintEngravedLine (g, { x, (float) mixArea.getY() + 30 }, { x, (float) mixArea.getBottom() - 4 });
    }

    // zone della tastiera
    const int split = juce::roundToInt (proc.params.getRawParameterValue ("split")->load());
    const bool byChannel = juce::roundToInt (proc.params.getRawParameterValue ("chordch")->load()) > 0;
    auto strip = keysArea.removeFromTop (22).toFloat();
    if (byChannel)
        ui::paintPrinted (g, strip, "ACCORDI DAL CANALE MIDI SCELTO: TUTTA LA TASTIERA SUONA LA DESTRA", 14.f, juce::Justification::centredLeft, C::printDim);
    else
    {
        const float sx = (float) keyboard.getX() + keyboard.getKeyStartPosition (juce::jlimit (24, 96, split));
        g.setColour (C::ledAmber);
        g.fillRect (sx - 1.f, strip.getY() + 2, 2.f, strip.getHeight() + 2);
        ui::paintPrinted (g, strip.withRight (sx - 8), "ACCORDI", 14.f, juce::Justification::centredRight, C::printDim);
        ui::paintPrinted (g, strip.withLeft (sx + 8), "MELODIA", 14.f, juce::Justification::centredLeft, C::printDim);
    }
}

void BellafrateEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    header = r.removeFromTop (52);
    {
        auto h = header;
        panicButton.setBounds (h.removeFromRight (88).withSizeKeepingCentre (88, 30)); h.removeFromRight (10);
        midiButtons.setBounds (h.removeFromRight (210).withSizeKeepingCentre (210, 30)); h.removeFromRight (16);
        exportButton.setBounds (h.removeFromRight (92).withSizeKeepingCentre (92, 30)); h.removeFromRight (6);
        folderButton.setBounds (h.removeFromRight (100).withSizeKeepingCentre (100, 30)); h.removeFromRight (6);
        loadButton.setBounds (h.removeFromRight (90).withSizeKeepingCentre (90, 30)); h.removeFromRight (8);
        styleBox.setBounds (h.removeFromRight (224).withSizeKeepingCentre (224, 30));
        brandArea = h.withTrimmedRight (12);
    }
    r.removeFromTop (10);

    auto top = r.removeFromTop (170);
    display = top.removeFromLeft (790);
    top.removeFromLeft (18);
    tempoArea = top;
    {
        auto k = top.withTrimmedTop (22);
        for (int i = 0; i < knobs.size(); ++i) knobs[i]->s.setBounds (k.removeFromLeft (96).removeFromTop (106).reduced (6, 0));
        auto row = top.withTrimmedTop (136).withHeight (30);
        tapButton.setBounds (row.removeFromLeft (80)); row.removeFromLeft (8);
        toggles[0]->b.setBounds (row.removeFromLeft (140)); row.removeFromLeft (8);
        toggles[1]->b.setBounds (row.removeFromLeft (130));
    }
    r.removeFromTop (22);

    arrArea = r.removeFromTop (100);
    {
        auto a = arrArea.withTrimmedTop (28);
        const int bh = 58;
        auto place = [&] (int idx, int w) { arrButtons[idx]->b.setBounds (a.removeFromLeft (w).withHeight (bh)); a.removeFromLeft (6); };
        for (int i = 0; i < 3; ++i) place (i, 80);
        a.removeFromLeft (14);
        for (int i = 3; i < 7; ++i) place (i, 60);
        a.removeFromLeft (14);
        place (7, 72); place (8, 78);
        a.removeFromLeft (14);
        for (int i = 9; i < 12; ++i) place (i, 88);
        a.removeFromLeft (14);
        place (12, 104);
        arrButtons[13]->b.setBounds (a.withHeight (bh));
    }
    r.removeFromTop (22);

    auto row = r.removeFromTop (140);
    setArea = row.removeFromLeft (820);
    {
        auto s = setArea.withTrimmedTop (48);
        s.setHeight (30);
        modeBox.setBounds (s.removeFromLeft (140).withHeight (30)); s.removeFromLeft (8);
        chordChBox.setBounds (s.removeFromLeft (128).withHeight (30)); s.removeFromLeft (14);
        const int w[] = { 0, 0, 100, 150, 140, 104 };
        for (int i = 2; i < 6; ++i) { toggles[i]->b.setBounds (s.removeFromLeft (w[i]).withHeight (30)); s.removeFromLeft (6); }
        regArea = setArea.withTrimmedTop (92);
        auto g = regArea.withTrimmedTop (24).withHeight (30);
        regStore.setBounds (g.removeFromLeft (110)); g.removeFromLeft (6);
        for (auto* b : regButtons) { b->setBounds (g.removeFromLeft (42)); g.removeFromLeft (4); }
        g.removeFromLeft (6);
        regPrev.setBounds (g.removeFromLeft (34)); g.removeFromLeft (4);
        regBankButton.setBounds (g.removeFromLeft (156)); g.removeFromLeft (4);
        regNext.setBounds (g.removeFromLeft (34)); g.removeFromLeft (8);
        padButton.setBounds (g);
    }
    row.removeFromLeft (18);
    soundArea = row;
    {
        auto s = soundArea.withTrimmedTop (28);
        toggles[6]->b.setBounds (s.removeFromLeft (140).withHeight (30)); s.removeFromLeft (6);
        toggles[7]->b.setBounds (s.removeFromLeft (124).withHeight (30)); s.removeFromLeft (6);
        channelsButton.setBounds (s.removeFromLeft (128).withHeight (30));
        auto s2 = soundArea.withTrimmedTop (86).withHeight (30);
        rightBox.setBounds (s2.removeFromLeft (150)); s2.removeFromLeft (8);
        lowerBox.setBounds (s2.removeFromLeft (150)); s2.removeFromLeft (8);
        soundFontButton.setBounds (s2);
    }
    r.removeFromTop (18);

    keysArea = r.removeFromBottom (96);
    keyboard.setBounds (keysArea.withTrimmedTop (22).withTrimmedBottom (4));
    keyboard.setKeyWidth ((float) (keyboard.getWidth() - 44) / 43.f);
    r.removeFromBottom (8);

    mixArea = r;
    {
        auto m = mixArea.withTrimmedTop (60);
        const int w = 76;
        for (int i = 0; i < strips.size(); ++i)
        {
            if (i == 8) m.removeFromLeft (30);
            auto col = m.removeFromLeft (w);
            m.removeFromLeft (14);
            auto* s = strips[i];
            if (stripOrder[i] < NumParts) s->mute.setBounds (col.removeFromBottom (28).reduced (2, 0));
            else col.removeFromBottom (28);
            col.removeFromBottom (22);
            s->fader.setBounds (col.withSizeKeepingCentre (40, col.getHeight()));
        }
        m.removeFromLeft (18);
        songArea = juce::Rectangle<int> (m.getX(), mixArea.getY(), mixArea.getRight() - m.getX(), mixArea.getHeight());
        auto a = songArea.withTrimmedTop (26);
        songBox.setBounds (a.removeFromTop (26)); a.removeFromTop (5);
        auto r2 = a.removeFromTop (26);
        songLoad.setBounds (r2.removeFromLeft (88)); r2.removeFromLeft (6);
        songFolder.setBounds (r2.removeFromLeft (98)); r2.removeFromLeft (6);
        songBankBox.setBounds (r2); a.removeFromTop (5);
        auto r3 = a.removeFromTop (28);
        songPlay.setBounds (r3.removeFromLeft (128)); r3.removeFromLeft (6);
        songPause.setBounds (r3.removeFromLeft (92)); r3.removeFromLeft (6);
        songDestBox.setBounds (r3); a.removeFromTop (5);
        auto r5 = a.removeFromTop (26);
        songPrev.setBounds (r5.removeFromLeft (80)); r5.removeFromLeft (6);
        songNext.setBounds (r5.removeFromLeft (80)); r5.removeFromLeft (6);
        songList.setBounds (r5); a.removeFromTop (4);
        a.removeFromTop (15);   // etichette VELOCITÀ e VOLUME
        auto r4 = a.removeFromTop (22);
        songSpeed.setBounds (r4.removeFromLeft (r4.getWidth() / 2 - 6)); r4.removeFromLeft (12);
        songLevel.setBounds (r4);
    }
    midiOverlay.setBounds (getLocalBounds());
}
