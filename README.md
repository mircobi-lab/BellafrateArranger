# MBStudio91 Bellafrate Arranger

Arranger in stile Ketron per suonare con le basi: suoni gli accordi con la sinistra e l'accompagnamento li segue, con Intro, Arranger A-D, Fill, Break ed Ending.
VST3, AU e app autonoma per Mac (Intel e Apple Silicon), Windows e Linux.

## Scaricare

Ogni aggiornamento viene compilato da GitHub: i file pronti sono nella pagina **Releases** del repository, con le istruzioni di installazione.

## Cosa fa adesso (fase 1)

- Accompagnamento automatico su otto parti: batteria, percussioni, basso, accordi 1 e 2, pad, frase 1 e 2.
- Riconoscimento degli accordi FINGERED (21 tipi, rivolti compresi: DO/MI) e SINGLE FINGER.
- Accordi dalla sinistra del punto di split oppure da un canale MIDI (le zone di una tastiera come la Yamaha CK).
- Intro 1-3, Arranger A-D, Fill con AUTO FILL, Break, Ending 1-3, SYNC START, TAP TEMPO, TEMPO LOCK, tempo dalla DAW.
- MEMORIA dell'accordo, BASSO RIVOLTATO, SINISTRA SUONA, TRANSPOSE.
- Stili di fabbrica originali: POP 8, VALZER LISCIO, POLKA, SLOW ROCK.
- Legge gli stili Yamaha .sty (SFF1 e SFF2) con le loro regole di trasposizione.
- Suoni GM/GS/XG con FluidSynth: dentro il pacchetto c'è il SoundFont GeneralUser GS (261 strumenti, 13 kit di batteria), con riverbero e chorus comandati dallo stile. Con SOUNDFONT si carica qualsiasi altro .sf2.
- Suono della mano destra e della sinistra scelto tra i 128 General MIDI.
- Fino a quattro SoundFont caricati insieme (tasto SOUNDFONT, BANCO 1-4). In PARTI ogni parte sceglie il suo banco: per esempio chitarre da un banco, batteria e archi da un altro. I SoundFont restano sul tuo computer, nei pacchetti c'è solo GeneralUser GS.
- Tasto PARTI: per ogni parte suono interno, uscita MIDI o tutte e due, il canale MIDI, e il suono (quello dello stile oppure uno dei 128 GM, per batteria e percussioni uno dei 13 kit). Nel mixer, sotto ogni fader, si legge INT, MIDI o INT + MIDI; l'asterisco indica un suono cambiato.
- Mixer con volume e mute per parte, MIDI Learn su tutti i comandi (clic destro), PANIC.
- Voci dello stile cercate nel SoundFont in tutti i modi in cui i banchi vengono numerati: LSB (XG), MSB (GS), MSB*128+LSB (banchi a 14 bit, tipici delle conversioni Tyros), 128 per le batterie. In PARTI ogni parte mostra la voce chiesta (MSB/LSB/PC), il preset che suona e un LED: verde ESATTO, ambra PROBABILE, rosso SOSTITUITO. REPORT SUONI scrive tutto, con l'elenco dei preset di ogni banco, in `Documenti/MBStudio91/BellafrateArranger/Report-suoni.txt`.
- Playlist: PREC, SUCC, PLAYLIST (aggiungi, togli, sposta, apri e salva in .m3u). Con AUTO alla fine di una base parte la successiva, senza AUTO resta pronta. Play/stop, successiva e precedente si assegnano a pulsanti o pedali con il MIDI Learn.
- Stile da clip MIDI: ESPORTA > NUOVO STILE DA CLIP MIDI, poi scegli tutte le clip insieme. Il nome del file dice la sezione: `Intro 1` (o `Intro A`), `Main A`-`Main D` (anche `Variante A`), `Fill A` (o `Fill In AA`), `Break`, `Ending 1` (o `Finale 1`, `Ending A`). Un file può avere tutte le parti, sui canali Yamaha 9-16 (9 percussioni, 10 batteria, 11 basso, 12-13 accordi, 14 pad, 15-16 frasi), oppure una sola, scritta nel nome: `Main A - Basso.mid`, `Fill B - Batteria.mid`, `Acc 1`, `Acc 2`, `Pad`, `Perc`, `Frase 1`, `Frase 2`. Le clip vanno scritte su DO 7+ (DO maggiore settima). Main A è obbligatoria e dà tempo e tempo in chiave; i suoni a inizio clip diventano quelli dello stile. Lo stile si salva come .sty nella cartella Stili, con un .txt che dice cosa è stato letto e cosa saltato. Prova: i quattro stili di fabbrica, Beatles e Detroit smontati in clip e rimontati danno le stesse note.
- CREA SOUNDFONT (in PARTI) apre il pannello del SoundFont personale: a sinistra i preset dei SoundFont caricati, con ricerca per nome o numero; a destra le voci scelte, ognuna con il suo numero nuovo (banco/programma, si cambia con un doppio clic). + VOCI IN USO aggiunge in un colpo le voci in uso; senza voci scelte si usano quelle. Il formato è SF2 (un file da ricaricare nell'arranger) oppure SFZ (una cartella con un .sfz per voce e i campioni in WAV, per altri campionatori). Nell'SFZ passano zone, intonazione, loop, volume, pan, inviluppo del volume, filtro e gruppi di esclusione; restano fuori LFO, inviluppo di modulazione e modulatori, quindi il suono è vicino ma non identico. Verifica fatta: ogni regione punta a un WAV con gli stessi campioni del SoundFont e i loop stanno dentro il campione; l'ascolto con un lettore SFZ va fatto a mano. Le voci in uso sono: quelle dello stile scelto (anche i cambi di suono dentro le sezioni), delle 8 registrazioni del banco, dei suoni scelti a mano, di destra e sinistra, più un pianoforte e un kit standard di riserva. Copia preset, strumenti e campioni con gli stessi numeri di banco e programma, anche da SoundFont diversi, e legge i campioni dal disco uno alla volta, quindi va bene anche con un SoundFont da 500 MB. Provato su POP 8, Polka, Beatles e Detroit con GeneralUser GS e XG Sound Set: suonato con il file ridotto, lo stile dà lo stesso audio, campione per campione. Per ora solo SF2 non compressi; un SoundFont ricavato da campioni commerciali resta per uso personale.
- Registrazioni: 8 per banco, ognuna con stile, variante, tempo, trasposizione, split, impostazioni degli accordi, suoni, volumi, canali e uscite delle parti. MEMORIZZA e poi un numero salva; il numero da solo richiama. I banchi sono file `.bfareg` in `Documenti/MBStudio91/BellafrateArranger/Registrazioni`, sfogliabili con `<` e `>`. Numeri e banchi si assegnano a pedali o pulsanti con il MIDI Learn.
- PAD: Launchpad Mini (prima serie) o Push 2 come pannello. Di partenza è AUTOMATICO: l'arranger cerca il Push 2 e, se non c'è, la Launchpad Mini, come gli altri programmi MBStudio91, e si accorge se il controller viene scollegato. Il menu PAD mostra anche le porte Push e Launchpad che il sistema vede. Riga in alto della griglia: registrazioni 1-8; seconda riga: A, B, C, D, FILL, BREAK, TAP, SYNC START; terza: INTRO 1-3 e FINALI 1-3; riga in basso: base PREC, PLAY, PAUSA, SUCC e STOP. Colonna a destra: MEMORIZZA, START/STOP, PANIC (in basso). Tasti sopra: banco registrazioni giù/su, trasposizione giù/su, tempo giù/su. La Launchpad usa il protocollo della Launchpad S, il Push 2 la modalità User. La porta User del Push si riconosce dal nome "User Port", "Port 2" (Mac) o MIDIIN2/MIDIOUT2 (Windows); il comando che la attiva parte sia dalla porta User sia dalla porta Live. All'avvio, come negli altri programmi MBStudio91, parte un'animazione: sul display del Push triangoli blu e verdi, il logo e "PREMI UN PAD PER CONTINUARE", sui pad un'onda blu e verde (sulla Launchpad un'onda verde). Il pad che chiude l'animazione non fa altro. Poi il display del Push mostra le funzioni dei tasti sopra il display, stile, sezione, banco, tono, tempo e le 8 registrazioni. All'uscita tornano la tavolozza di fabbrica e la modalità Live, e la connessione USB del display si azzera così il Push riparte da solo. Il display usa libusb (LGPL 2.1), compilata dentro il plugin; driver e animazione vengono da Sample Forge. Porte viste e comandi mandati finiscono in `~/Library/Logs/MBStudio91/BellafrateArranger-Pad.log` (PAD > MOSTRA IL REGISTRO DELLE PORTE).
- ESPORTA salva lo stile scelto come .sty Yamaha: SFF1 (tabella Ctab, una fascia di regole per canale, il formato che le tastiere caricano) oppure SFF2 (tabella Ctb2 con le tre fasce). Il file si rilegge subito per controllarlo. Confrontato con lo stile Yamaha originale, le tabelle esportate coincidono byte per byte salvo il flag "modificabile". Uno stile SFF2 a tre fasce esportato in SFF1 tiene solo la fascia di mezzo. Il layout del Ctb2 per le parti melodiche è dedotto e non confermato su un file Yamaha. Le tastiere della serie CK non caricano stili.
- Basi audio WAV, MP3, AIFF, FLAC e OGG (anche M4A sul Mac) nella stessa playlist dei MIDI: VELOCITÀ e TRANSPOSE cambiano tempo e tonalità separatamente, con [Rubber Band](https://github.com/breakfastquay/rubberband) 4.0.0 (GPL 2 o successive). Senza cambi la base esce com'è. Il file si decodifica in un thread a parte, portato alla frequenza della scheda audio; in memoria restano solo la base scelta, quella che suona e la prossima della playlist. Il display mostra tempo trascorso e totale, velocità e tonalità.
- Basi MIDI (.mid) e karaoke (.kar): PLAY / STOP, PAUSA, VELOCITÀ dal 50 al 150%, VOLUME BASE, TRANSPOSE comune con l'arranger, banco SoundFont e uscita (interno, MIDI o tutte e due) scelti a parte. Durante la base il display mostra titolo, battuta, tempo e testo: la parte già cantata si accende in ambra, sotto c'è la riga che segue.


### Push 2: tutti i controlli

Sul modello di MBStudio91 Consolle. Sempre uguali, in ogni pagina:

| Controllo | Lavoro |
|---|---|
| Tasti sotto il display | A, B, C, D, FILL, BREAK, SYNC START, START/STOP |
| Colonna a destra dei pad | registrazioni 1-8 (blu usata, verde l'ultima) |
| Duplicate, poi una registrazione | la memorizza; Delete tenuto + registrazione: la cancella |
| Page < / > | banco di registrazioni precedente / successivo |
| Play, Record | start/stop, sync start |
| Stop Clip | ferma arranger e base (Shift: PANIC) |
| Tap Tempo, Metronome | tap, auto fill |
| New, Undo | intro 1, intro 2 |
| Double Loop, Quantize | finale 1, finale 2 |
| Octave su / giù | tono +1 / -1 (Shift: un'ottava) |
| Su / Giù | stile precedente / successivo (Shift: scorre le liste) |
| Left / Right | base precedente / successiva; Add Device / Add Track: play e pausa della base |
| Accent, Scale, Repeat, Layout | basso rivoltato, riconoscimento, memoria, sinistra suona |
| Setup, Fixed Length, Automate, Convert | suoni interni, uscita MIDI, tempo lock, tempo DAW |
| Mute, Solo | mute della batteria, mute del basso |
| Rotativi Tempo, Swing, Master | tempo, tono, volume (Shift + Master: volume della base) |
| Select o Shift + rotativo | va piano |
| User | ridà il Push ad Ableton Live; premuto di nuovo lo riprende |

Tasti sopra il display: le pagine (anche Note, Mix, Device, Clip, Session, Browse, Master). In ogni pagina il display scrive sotto ogni rotativo cosa fa e il valore; la riga in basso dei pad comanda la base (PREC, PLAY, PAUSA, SUCC, STOP).

| Pagina | Pad | Rotativi (Shift) |
|---|---|---|
| ARRANGER | intro e finali, A-D fill break tap sync, otto interruttori, tono e tempo +/-, mute delle parti | tempo, tono, split, volume, volume e velocità della base, suoni destra e sinistra |
| MIXER | mute, uscita (interno/MIDI/tutte e due), banco SoundFont 1-4 di ogni parte | volumi delle 8 parti (canale MIDI) |
| SUONI | suono dello stile, famiglie General MIDI | suono di ogni parte (banco SoundFont) |
| BASI | la playlist, 8 per riga; AUTO | velocità, volume, tono, banco, uscita |
| REGISTRAZ. | le 8 registrazioni, poi i banchi salvati | tempo, tono, volume, split, destra, sinistra |
| STILI | gli stili, 8 per riga | tempo, tono, volume, split |
| ACCORDI | interruttori, riconoscimento, accordi da split o da un canale | split, accordi da, riconoscimento, memoria, basso rivoltato, sinistra suona, auto fill, tono |
| AIUTO | | i comandi principali scritti sul display |

Nello standalone le porte del Push e della Launchpad vengono tolte da sole da ingressi e uscita MIDI delle impostazioni audio/MIDI: altrimenti i pad suonerebbero come tastiera e le note dello stile accenderebbero i pad.

## Usarlo

**Suoni.** I SoundFont grandi (anche 500 MB) vanno bene: FluidSynth li tiene in memoria, e ogni istanza del plugin li carica di nuovo. Non caricarli su GitHub: oltre al limite di 100 MB per file, i campioni dei banchi commerciali non si possono distribuire.
Parte da solo il primo .sf2 che trova in `Documenti/MBStudio91/BellafrateArranger/Suoni`, altrimenti GeneralUser GS. I file .sf3 compressi per ora non si leggono.

**Stili.** Quelli che metti in `Documenti/MBStudio91/BellafrateArranger/Stili` compaiono nell'elenco. CARICA apre un file qualsiasi.
Come scrivere uno stile: [docs/FORMATO-STILI.md](docs/FORMATO-STILI.md).

**Basi.** Quelle che metti in `Documenti/MBStudio91/BellafrateArranger/Basi` compaiono nell'elenco BASE MIDI / KAR; CARICA apre un file qualsiasi. Se fa partire la base l'arranger si ferma, e viceversa.
Il testo si legge dai file .kar (eventi di testo con `/` e `\` per andare a capo) e dai .mid con gli eventi lyric. Le lettere accentate dei vecchi .kar (Latin-1) escono giuste.
Con USCITA MIDI le sedici tracce della base escono sui loro canali, separate dalle parti dell'arranger solo se le metti su canali diversi in PARTI.

**Comandi.** Premi START / STOP, oppure SYNC START e poi un accordo. Le lettere A-D cambiano variazione: con AUTO FILL acceso passano dal fill.
Ogni comando si può assegnare a un pulsante o a un pedale del controller: clic destro sul tasto, MIDI LEARN, poi premi il pulsante.
Per i pulsanti conviene il modo "momentaneo".

**Ableton Live.** Il plugin suona con i suoni interni sulla sua traccia. Ableton però unisce sul canale 1 tutto il MIDI che esce da un plugin, quindi non si possono mandare le otto parti a otto tracce attraverso il plugin.
Per suonare le parti con altri strumenti usa l'app autonoma: nelle impostazioni audio scegli come uscita MIDI una porta IAC del Mac, poi in Ableton crea una traccia per ogni parte, con ingresso dalla porta IAC sul canale di quella parte.
In PARTI metti su MIDI solo le parti che vuoi suonare con i tuoi strumenti: le altre restano sui suoni interni.

**Yamaha CK61/CK88.** La CK non carica stili, ma va bene come tastiera di comando. Imposta sulla CK due zone su canali diversi, la sinistra sul canale degli accordi, e in ACCORDI DA scegli quel canale.

## Fasi

1. Motore arranger, stili di fabbrica, lettura degli stili Yamaha, uscita MIDI. **Fatta.**
2. Suoni interni veri: FluidSynth con GeneralUser GS, suoni di destra e sinistra, uscita e suono parte per parte. **Fatta.**
3. Pannello completo: registrazioni, Launchpad Mini e Push 2. **Fatto** (controller da provare sull'hardware; il display del Push 2 per ora resta spento).
4. Player di basi: MIDI, karaoke (.kar) con testi, audio con tempo e tonalità, playlist **fatto**.
5. Esportazione degli stili in .sty (SFF1 e SFF2) e costruzione di uno stile da clip separate **fatte**.
6. Integrazione con MBStudio91 Stage.
7. SoundFont personalizzato: SF2 e SFZ, con le voci in uso o scelte una per una **fatto**.

## Compilare da sé (non serve)

```
cmake -S . -B build
cmake --build build --config Release
```

Il motore e i test non hanno bisogno di JUCE: `cmake -S . -B build -DBFA_ENGINE_ONLY=ON`, poi `build/arranger_test check`.

## Licenza

GPL v3. Font del kit MBStudioUI (Bebas Neue, Antonio) con licenza SIL OFL nella cartella `MBStudioUI/fonts`.
FluidSynth (LGPL 2.1) è scaricato e compilato da CMake, versione 2.6.3, solo il sintetizzatore.
Rubber Band (GPL 2 o successive) è scaricato da CMake, versione 4.0.0, nella forma a file unico `single/RubberBandSingle.cpp`, con FFT e ricampionatore interni.
GeneralUser GS di S. Christian Collins (GeneralUser GS License v2.0, che ne permette l'uso nei programmi) viene aggiunto ai pacchetti da GitHub; la licenza è accanto al file.
Gli stili di fabbrica sono originali MBStudio91.
