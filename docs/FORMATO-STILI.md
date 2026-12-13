# Formato degli stili di Bellafrate Arranger

Bellafrate Arranger legge due tipi di file:

1. **Stili MBStudio91**: file MIDI normali (.mid), scritti con qualsiasi programma che salva MIDI a più tracce.
2. **Stili Yamaha**: .sty, .prs, .sst, .bcs in formato SFF1 (Tyros 1-3, PSR) e SFF2 (Tyros 4-5, Genos, PSR-SX).

Gli stili Ketron (.kst e simili) hanno un formato chiuso e non documentato: non si leggono.

## Stile MBStudio91 in MIDI

### Sezioni

Ogni sezione comincia con un marcatore MIDI (meta evento Marker) e finisce dove comincia il marcatore successivo.
Valgono sia i nomi Yamaha sia quelli italiani:

| Sezione | Nomi accettati |
|---|---|
| Intro 1, 2, 3 | `Intro A`, `Intro B`, `Intro C` oppure `INTRO 1`, `INTRO 2`, `INTRO 3` |
| Arranger A-D | `Main A` ... `Main D` oppure `ARRANGER A` ... `ARRANGER D` |
| Fill A-D | `Fill In AA`, `Fill In BB`, `Fill In CC`, `Fill In DD` oppure `FILL A` ... `FILL D` |
| Break | `Fill In BA` oppure `BREAK` |
| Ending 1, 2, 3 | `Ending A`, `Ending B`, `Ending C` oppure `ENDING 1`, `ENDING 2`, `ENDING 3` |

Basta un Arranger. Se un file MIDI non ha marcatori, tutto il file diventa l'Arranger A.
Quello che sta prima del primo marcatore è l'impostazione: cambi di suono (program change), volumi, panorama, riverbero.
Gli stili di fabbrica mettono l'impostazione nella prima battuta e le sezioni dalla seconda, come fa Yamaha.

### Parti

Otto parti, riconosciute dal nome della traccia oppure, se il nome non dice niente, dal canale MIDI:

| Parte | Nome della traccia | Canale |
|---|---|---|
| Percussioni | `PERC`, `PERCUSSIONI` | 9 |
| Batteria | `DRUM`, `BATTERIA` | 10 |
| Basso | `BASS`, `BASSO` | 11 oppure 2 |
| Accordi 1 | `ACC1`, `ACCORDI 1`, `CHORD1` | 12 oppure 3 |
| Accordi 2 | `ACC2`, `ACCORDI 2`, `CHORD2` | 13 oppure 4 |
| Pad | `PAD` | 14 oppure 5 |
| Frase 1 | `PHRASE1`, `FRASE 1` | 15 oppure 6 |
| Frase 2 | `PHRASE2`, `FRASE 2` | 16 oppure 7 |

I canali 9-16 sono quelli degli stili Yamaha, così uno stile MBStudio91 si può esportare in .sty senza spostare nulla.

### Accordo sorgente

Tutte le parti si scrivono su **DO 7+** (DO MI SOL SI), la stessa convenzione di Yamaha.
L'arranger sposta ogni nota sull'accordo che suoni con la sinistra:

- batteria e percussioni non si spostano;
- basso: regola "basso", che con BASSO RIVOLTATO acceso segue la nota più bassa dell'accordo (DO/MI);
- accordi e pad: regola "accordo" negli Arranger e nei Fill, regola "melodia" in Intro ed Ending, così i giri scritti in DO (DO LA- FA SOL) funzionano;
- frasi: regola "melodia", le note fuori accordo diventano note della scala dell'accordo suonato.

Limiti delle note predefiniti: basso 24-67, accordi 48-88, pad 40-96, frasi 48-100.
Fondamentali oltre il FA scendono di un'ottava (high key FA).
Quando cambi accordo, le note lunghe di accordi e pad si spostano sul nuovo accordo, quelle del basso e delle frasi ripartono sul nuovo accordo.

### Lunghezze

Ogni sezione dura dal suo marcatore al successivo, arrotondato alla battuta.
Arranger di qualsiasi lunghezza, Fill e Break di solito di una battuta.
Il Fill finisce sempre con la battuta in cui lo premi: se manca meno di un quarto alla fine, parte alla battuta dopo.

## Stili Yamaha

Il file .sty contiene un MIDI standard seguito da blocchi Yamaha. Bellafrate Arranger usa:

- il MIDI (marcatori `SFF1`/`SFF2`, `SInt` e sezioni);
- il blocco **CASM**, con le regole di ogni parte per gruppo di sezioni (`CSEG`): elenco delle sezioni (`Sdec`) e tabelle dei canali.

Campi letti dalla tabella `Ctab` (SFF1, 27 byte):

| Byte | Campo |
|---|---|
| 0 | canale sorgente |
| 1-8 | nome |
| 9 | canale di destinazione: decide la parte (9 percussioni, 10 batteria, 11 basso, 12-13 accordi, 14 pad, 15-16 frasi) |
| 18-19 | accordo sorgente: fondamentale e tipo |
| 20 | NTR (Root Trans, Root Fixed, Guitar) |
| 21 | NTT (Bypass, Melody, Chord, Bass, Melodic Minor, Harmonic Minor) |
| 22 | high key |
| 23-24 | limite basso e alto delle note |
| 25 | RTR (comportamento al cambio di accordo) |

Byte 11-12 e 13-17, comuni alle due tabelle: note mute (12 bit, uno per fondamentale) e chord mute (35 bit, uno per tipo di accordo Yamaha, il 34 è "nessun accordo").
Un bit acceso vuol dire che il canale suona. Così uno stile può avere un disegno per gli accordi maggiori e uno per i minori:
nello stile DetroitPop2 l'Intro B ha i canali 3-8 scritti in DO minore e accesi solo sugli accordi minori, e i canali 11-16 per gli altri.

Tabella `Ctb2` (SFF2, 47 byte): stessi primi 20 byte, poi due soglie (byte 20-21) che dividono le note del canale in tre fasce,
basse, medie e alte, ognuna con NTR, NTT, high key, limiti e RTR (byte 22-27, 28-33, 34-39).
Esempio: una traccia di voce ha le note fino al MI3 con una regola e quelle sopra con un'altra; una chitarra non traspone le note oltre il SI6 (rumori).
Nel SFF2 l'NTT ha il bit 7 per il basso; i valori 3-4 sono melodic minor, 5-6 harmonic minor, 7-8 natural minor, con NTR Guitar indica il modo chitarra.
Lette e provate su due stili SFF2 veri; l'ordine dei bit del note mute è **da verificare** (negli stili provati sono tutti accesi).

Più canali sorgente possono suonare la stessa parte (per esempio "Organ rt" sul canale 6 e "Organ" sul 14, tutti e due sul pad), ognuno con le sue regole.

La parte di ogni canale viene dal canale di destinazione, sezione per sezione, non dal canale sorgente.
Gli stili fatti con One Man Band, per esempio, scrivono il basso sul canale 5 e le chitarre sui canali 3 e 4, e lo dichiarano nella tabella.
Il canale 9 può essere anche melodico (un "Ensemble" con regola accordo): in quel caso si traspone e suona con un suono normale.

Fill, Break ed Ending finiscono con l'ultima battuta che contiene note: le battute mute in coda vengono tolte.

Nota sui file Yamaha: la lunghezza dichiarata della traccia MIDI a volte supera l'inizio del CASM. Non è un file rovinato: il lettore si ferma al CASM.

Non ancora gestito: la regola Guitar (trattata come Root Fixed), OTS e i suoni MegaVoice.
I suoni Yamaha arrivano come cambi di programma GM/XG: con un SoundFont GM suonano con il timbro GM più vicino, non uguali alla tastiera.

## Fonti

- Struttura del CASM e della tabella Ctab: README e commenti di Yamaha Style Studio, github.com/jozphe/Yamaha-Style-Studio (letto il 12 dicembre 2026). Il progetto è GPL 3: qui è usato solo come documentazione, il codice di Bellafrate Arranger è scritto da zero.
- Controllo su due stili veri (uno SFF1 e uno SFF2) presenti in quel repository: lette tutte le 15 sezioni e le tabelle dei canali.
