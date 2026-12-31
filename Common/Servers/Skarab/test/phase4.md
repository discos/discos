# SKARAB · Fase 4

## Esito della campagna fino alla 4F su discos-dev · 28–30 dicembre 2026

**Campagna su simulatore conclusa e ambienti ripristinati.** Gavino è tornato
su TotalPower e CalibrationTool. SKARAB ha ripreso a comunicare con il
simulatore originale 1.2. A Medicina l'istanza ACS 8 è stata chiusa dopo
aver ripristinato il blocco delle scritture DIMED. Il precedente container
SRT è uscito con codice 0 e le porte dei mock sono libere.

Il collaudo ha usato il componente compilato e installato su `discos-dev`
dal lavoro sul branch `skarab-phase4` (base DISCOS `7346dfb5`). Le prove
ACS con dati deterministici hanno usato `phase3-mock.py` con protocollo
1.6.3. Il riferimento iniziale di `discos_backend` era `6b105d5`.
Il 30 dicembre il confronto locale con `e4daa96` ha confermato IF e
frequenza di campionamento per tutte le 306 combinazioni ricevitore/profilo.

| Ambito | Risultato in simulazione |
|---|---|
| Compilazione e regressione | Libreria installata identica alla compilata. Superati i test C++, i cinque test Python e i controlli dei quattro cataloghi. |
| IF e calibrazione | Verificati cambio di ricevitore, LO, finestra manuale e invalidazione della Tsys. Il cambio di attenuazione invalida solo l'ingresso interessato. |
| CalibrationTool, gruppo 8 | Quattro cross scan, 2 354 campioni entro 0,00501 K. Errore massimo 0,004990013 K. Puntamento rifiutato sul feed senza calibrazione. |
| FitsZilla, gruppo 9 | Sette subscan, 1 737 righe per tabella temporale e nessun buco interno. Esposizione e origine della griglia richiedono le cautele indicate sotto. |
| Multifeed, gruppo 10 | Cinque file distinti, 1 242 righe. Dopo il riordino e la chiusura della sessione tutte le 14 Tsys coincidevano con il riferimento iniziale. |
| Medicina, gruppi 12–13 | Su 204 combinazioni, 196 inizializzazioni riuscite e 8 rifiuti previsti. Verificati mappa XXP e controllo delle scritture sulla scheda DIMED 8 simulata. |

### Questioni aperte e limiti

1. **Scheduler, 7G.4.** Un errore TPI in fase ON può lasciare la marca
   accesa. Lo script ha dovuto spegnerla. La correzione è rinviata.
2. **FitsZilla, 9I e 9J.** In `NO_DATA` la copertura è risultata inferiore
   di 280–367 ms ai 10 s richiesti. Nei casi di taglio al bordo inferiore,
   il Summary combina l'inizio RF utile con la larghezza digitale.
   Per KKG usare LO e SECTION TABLE per la griglia e RF INPUTS per la banda
   utile. Questi file non misurano la perdita di spettri reali.
3. **Integrazione con il frontend.** Il [collaudo ACS della fase 4G](#collaudo-acs-4g)
   ha verificato la compatibilità con il simulatore 1.2, la riconnessione
   e il puntamento con il mock 1.6.3. Restano da misurare le prestazioni
   del frontend su hardware.
4. **Verifiche in stazione.** Restano da confermare il cablaggio XXP,
   lo zero ADC, la validità della conversione su banda ristretta e la
   sincronizzazione tra spettri e metadati. Le prove Medicina hanno
   utilizzato un ricevitore simulato e attenuatori su loopback.

## Prove preliminari · Configurazione e calibrazione

Su SRT con KKG, `SKARAB_34` ha impostato il bordo IF a 742 MHz per una
banda di 16 MHz. Il backend ha respinto 0 e 84 MHz, ha accettato 92 MHz
con 8 MHz utili e 400,125 MHz con tutti i 16 MHz utili. Le RF iniziali
utili erano rispettivamente 22 706, 22 064 e 22 364,125 MHz per le tre
finestre valide. Per la potenza ADC è stato accettato solo
`setTsysRange=0,0` tra i valori provati.

Nei test 6A–6F una IF invariata o una richiesta rifiutata ha conservato
la calibrazione. Un cambio effettivo della IF, una coppia di vettori
non valida o `getZero()` ha azzerato le Tsys. Le letture TPI e RMS le
hanno conservate. Nei test 7C–7F le Tsys hanno seguito le coppie feed/IF,
con scarto nullo tra L/R e Stokes a parità di banda e selezione.
Con marca inefficace il test 7G.1 ha restituito la sentinella −1 K
su tutti e quattro gli ingressi.

## Test 7G.4 · Marca rimasta accesa dopo un errore TPI ON

**Anomalia aperta nello Scheduler.** Il 29 dicembre 2026 su `discos-dev`
il comando `tsys` di Gavino ha lasciato accesa la marca del ricevitore
simulato dopo un errore di lettura ON. Lo Scheduler resta invariato
nella fase 4. La correzione è rinviata a un intervento separato.

**Riproduzione.** SRT simulato, istanza ACS 0, KKG, mock SKARAB 1.6.3,
`SKARAB_2` Stokes, feed `[2,6]`, integrazione 40 ms. Dopo una misura
valida, il test ha inviato `?mock-tsys,on` e poi `tsys` tramite Gavino.
OFF e ZERO sono riuscite. Alla terza lettura il mock ha risposto
`!get-tpi,fail,injected on failure`. Gavino ha restituito `False`
con errore `2001,7` e causa `2005,8`.

- **Scheduler, test fallito.** In [CCore::_callTSys()](../../Scheduler/src/Core_Operations.i#L1097)
  l'eccezione di `backend->getTpi()` viene propagata prima di `calOff()`.
  Subito dopo l'errore, `getCalibrationMark()` indicava marca accesa.
  Lo script di collaudo ha chiamato `calOff()` e ha segnalato il
  fallimento con codice di uscita 1. Una lettura indipendente ha
  confermato che la marca era spenta dopo l'intervento dello script.
- **SKARAB, protezione verificata.** Le quattro Tsys sono tornate a zero.
  La sessione è rimasta attiva con `status=2`, `busy=MNG_TRUE`, quattro
  ingressi, due sezioni, feed e integrazione invariati.

Per una futura verifica dello Scheduler, ripetere la prova e controllare
che la marca sia già spenta al ritorno di `tsys`, prima di ogni intervento
dello script, e che il comando conservi la causa originale dell'errore.

## Test 7H · Recupero della misura Tsys dopo l'errore ON

**Superato su SRT simulato il 29 dicembre 2026.** Dopo lo spegnimento
della marca da parte dello script del test 7G.4, le quattro Tsys erano
a zero. Nella stessa sessione Stokes, `?mock-tsys,ok` seguito da `tsys`
ha completato OFF, ZERO e ON sulla connessione SKARAB già attiva
(porta client 56340), senza ripetere `initialize` o `enableChannels`.

| Feed | IF0 (K) | IF1 (K) |
|---|---:|---:|
| 2 | 1131,741588 | 1055,969836 |
| 6 | 570,269479 | 639,168451 |

Le quattro temperature coincidono con il riferimento del test 7F.3
(scarto misurato 0 K) e con il calcolo di `check-phase4.py tsys`.
Al termine la marca era spenta e la sessione era attiva a 40 ms.
Rimane aperta l'anomalia dello Scheduler descritta nel test 7G.4.

## Test 8C–8G · Conversione in kelvin su IF0 e IF1

Il 29 dicembre 2026 su `discos-dev` sono stati eseguiti quattro cross scan
simulati su 3c286 con KKG, 30 s per asse e 40 ms di
integrazione. Per ogni asse `check-phase4.py ct` ha confrontato in ordine
la potenza del mock moltiplicata per il fattore K/count con il file CT.

| Test | Profilo e selezione | Feed / IF | K/count | Campioni lat / lon | Errore massimo lat / lon (K) |
|---|---|---:|---:|---:|---:|
| 8C–8D | Stokes `SKARAB_2` [2,6] | 2 / 0 | 1,10955057684279 | 294 / 294 | 0,004971415 / 0,004990013 |
| 8E | L/R `SKARAB_1` [6,2] | 6 / 0 | 0,5379900747620648 | 294 / 295 | 0,000499140 / 0,000497892 |
| 8F | L/R `SKARAB_1` [6,2] | 6 / 1 | 0,6024207831981517 | 294 / 294 | 0,004978428 / 0,004966136 |
| 8G | L/R `SKARAB_1` [6,0] | 0 / 0 | 0,5866916144836065 | 295 / 294 | 0,000497340 / 0,000496737 |

Tutti i 2 354 campioni rientrano nella tolleranza di 0,00501 K.
Nel passaggio da `device=0` a `device=1` sul feed 6, il confronto
con il file CT conferma la selezione della seconda IF e del relativo
fattore K/count. Le quattro Tsys sono rimaste invariate.
In `Maintenance/20261229` i file di riferimento sono
`20261229-090424-Maintenance-3c286.dat`,
`20261229-090953-Maintenance-3c286.dat`,
`20261229-091444-Maintenance-3c286.dat` e
`20261229-092007-Maintenance-3c286.dat`.
Prima dell'8E il controllo di tracking ha fermato lo script prima
dell'armamento del mock. Il comando `track=3c286` ha ripristinato il
tracking e la prova è stata ripetuta mantenendo la selezione [6,2].

**Priorità del feed centrale in 8G.** Passando da [6,2] a [6,0], SKARAB
ha conservato le Tsys del feed 6 e ha mostrato zero per entrambe le IF
del feed 0 fino alla nuova misura. Con `device=0` il sender ha registrato
`SKARAB_POINTING_FEED feed=0 sections=2`. Tutte le 589 richieste TCP
hanno selezionato il feed 0. Il file CT corrisponde alla IF0 del feed 0,
ingresso 2 del backend e ingresso 0 del flusso ridotto. Le quattro Tsys
coincidono con il calcolo indipendente. Il primo confronto aveva usato
il file CT di 8F. La verifica sul file di 8G è riuscita usando lo stesso
log TCP, senza ripetere l'acquisizione.

## Test 8H · Blocco del puntamento senza calibrazione del feed selezionato

**Superato su SRT simulato il 29 dicembre 2026.** Dopo 8G la selezione
[2,6] in `SKARAB_1` ha lasciato entrambe le IF del feed 2 senza
calibrazione (0 K) e conservato le Tsys del feed 6 (570,269479 K e
639,168451 K). La prova ha collegato direttamente SKARAB a CalibrationTool
via BulkData per evitare la misura Tsys automatica di `crossScan`.

La connessione è riuscita. SKARAB ha rifiutato `sendHeader()` con
errore ACS `2005,2` e dettaglio `Measure Tsys before pointing: missing feed 2 IF0`.
CalibrationTool è rimasto fuori registrazione. Il mock non ha ricevuto
richieste `get-calibration-data` e il log del container non ha riportato
alcuna preparazione del trasferimento. Prima della disconnessione le Tsys,
la selezione, l'integrazione di 40 ms e lo stato della sessione
(`status=2`, `busy=MNG_TRUE`) erano invariati. Lo script ha disconnesso
BulkData e chiuso il ricevitore con esito positivo.

## Test 8I · Cadenza del puntamento

**Superato su SRT simulato il 29 dicembre 2026.** Il controllo ha usato
i timestamp del mock, in unità di 100 ns. Per ogni asse ha calcolato gli
intervalli tra risposte consecutive sulla stessa connessione TCP, escludendo
le pause tra gli assi. I valori nella tabella seguono l'ordine LAT / LON.

| Test | Campioni | Frequenza media (Hz) | Periodo medio (ms) | Deviazione standard (ms) | Intervallo massimo (ms) |
|---|---:|---:|---:|---:|---:|
| 8C | 294 / 294 | 9,7961 / 9,7989 | 102,0819 / 102,0526 | 0,2740 / 0,2746 | 103,0455 / 102,7970 |
| 8E | 294 / 295 | 9,8044 / 9,8044 | 101,9948 / 101,9953 | 0,2546 / 0,2776 | 102,6007 / 102,9121 |
| 8F | 294 / 294 | 9,7979 / 9,8009 | 102,0626 / 102,0312 | 0,7271 / 0,5511 | 113,4942 / 110,0301 |
| 8G | 295 / 294 | 9,8006 / 9,7974 | 102,0341 / 102,0674 | 0,2644 / 0,2675 | 102,7920 / 102,7450 |

Le otto frequenze medie rientrano nella fascia di prova 9,5–10,5 Hz.
Sui 2 354 campioni, tutti i 2 346 intervalli sono positivi e nessuno
supera 150 ms. Nei quattro log di puntamento non compaiono comandi
spettrali `?start` o `?stop`. La misura descrive la cadenza al frontend
simulato. La latenza di consegna a CalibrationTool resta da misurare.

## Test 9A–9B · Prima acquisizione FitsZilla a banda piena

Il 29 dicembre 2026 su SRT simulato, dopo l'avvio di FitsZillaContainer,
Gavino ha selezionato FitsZilla con KKG e `SKARAB_1` in L/R su tutti i
14 ingressi. Il log riporta IF digitale 0–1400 MHz, intervallo utile
100–1400 MHz e integrazione effettiva 39,998902857 ms (40 ms in ACS).
Su 3c286 le 14 Tsys misurate tramite Gavino coincidono con il calcolo
indipendente. Il ricevitore riporta RF iniziale 22064 MHz e banda utile
1300 MHz. La marca era spenta prima della registrazione.

Il subscan di 10 s nominali ha prodotto
`20261229-093130-Maintenance-3c286_001_001.fits` di 144 000 byte.
I 14,263 s misurati comprendono le chiamate da `initRecording` a
`terminateScan`. FitsZilla è tornato inattivo in `MNG_OK`, con scan e
subscan azzerati in Gavino e Tsys invariate in SKARAB.

**9B.6 e 9B.7 superati.** Le 14 sezioni L/R hanno inizio IF 0 MHz,
banda digitale 1400 MHz, sample rate 2800 MHz e 2048 bin. I 14 ingressi
RF seguono i feed 0–6 in coppie IF0/LCP e IF1/RCP, con 7 dB per ingresso.
Con LO 21964 MHz, la IF utile 100–1400 MHz corrisponde alla banda RF
22064–23364 MHz. Tutte le marche di calibrazione sono positive.

Le tabelle DATA, ANTENNA TEMP e SERVO hanno 242 righe ciascuna.
Fra il primo e l'ultimo timestamp intercorrono 9,640020 s (241 intervalli).
Il periodo medio è 40,000084 ms, con estremi 39,991736 e 40,031970 ms
e deviazione standard 0,016314 ms. Nessun intervallo supera 42 ms.
Le 242 integrazioni nominali coprono 9,68 s. La differenza di 0,32 s
rispetto ai 10 s richiesti va confrontata con gli altri profili in 9I.

Nel percorso `NO_DATA`, [getFakeDump](../../FitsWriter/src/DataCollection.cpp#L264)
azzera il buffer delle temperature. Tutte le 14 colonne di ANTENNA TEMP
mostrano minimo e massimo pari a zero. La colonna `calibrationMark` di
`RF INPUTS` proviene invece da [getCalibrationMark](../../FitsWriter/src/EngineThread.cpp#L1472).
Confrontare la marca con Tcal e verificare le Tsys sul componente ACS.

## Test 9C · Confronto Stokes e L/R a banda piena

**9C.1 e 9C.3–9C.6 superati su SRT simulato il 29 dicembre 2026.**
Il passaggio a `SKARAB_2` ha azzerato le 14 Tsys. Dopo la nuova misura
su 3c286 tutte coincidono con quelle di 9B e con il calcolo indipendente.
Il file `20261229-093601-Maintenance-3c286_001_001.fits` di 138 240 byte
ha superato il controllo automatico Stokes. FitsZilla è tornato inattivo
in `MNG_OK`, con scan e subscan azzerati in Gavino.

| Proprietà | 9B · L/R | 9C · Stokes |
|---|---:|---:|
| Ingressi RF | 14 | 14 |
| Sezioni | 14 | 7 |
| Colonne ANTENNA TEMP | 14 × `D` | 7 × `2D` |
| Righe DATA | 242 | 243 |
| Periodo medio (ms) | 40,000084 | 40,000049 |
| Copertura nominale (s) | 9,68 | 9,72 |

Il confronto diretto dei file ha confermato l'uguaglianza esatta di
`feed`, `ifChain`, `polarization`, `frequency`, `bandWidth`, `localOscillator`,
`attenuation` e `calibrationMark` nei 14 ingressi RF. In L/R ogni ingresso
ha la propria sezione. In Stokes le due IF dello stesso feed condividono
una sezione. La differenza di una riga fra acquisizioni distinte sarà
considerata nel confronto delle durate in 9I.

## Test 9D · Centraggio automatico in banda decimata

**9D.1–9D.8 superati su SRT simulato il 29 dicembre 2026.** Con KKG e
`SKARAB_34` il backend ha selezionato la finestra IF 742–758 MHz, centrata
a 750 MHz e interamente coperta. ACS ha restituito 14 sezioni L/R da
65 536 bin, con sample rate 16 MHz, e 14 ingressi a 7 dB. Alla richiesta
di 40 ms il mock ha risposto con 9 accumuli (36,864 ms), esposti da ACS
come 37 ms.

Il passaggio di profilo ha azzerato le Tsys. TPI e RMS sono rimasti
invariati rispetto a 9B. Con RF iniziale 22706 MHz e banda utile 16 MHz
le 14 nuove Tsys coincidono con il calcolo di riferimento e si sono
conservate al termine della registrazione su 3c286. FitsZilla è tornato
inattivo in `MNG_OK`, con scan e subscan azzerati in Gavino.

Il controllo automatico sul file
`20261229-093932-Maintenance-3c286_001_001.fits` di 149 760 byte ha
verificato la disposizione delle 14 sezioni e dei 14 ingressi RF e la
cadenza delle 261 righe a 37 ms. La copertura nominale è 9,657 s.
Tra il primo e l'ultimo timestamp intercorrono 9,619984 s. Il periodo
medio è 36,999939 ms, con estremi 36,974251 e 37,014484 ms e deviazione
standard 0,019330 ms.

Il confronto dei FITS 9B e 9D conferma feed, IF, polarizzazione, sezione,
LO e attenuazione invariati. La frequenza RF iniziale passa da 22064 a
22706 MHz e la banda utile da 1300 a 16 MHz. Le 14 Tcal aumentano di
0,16641–0,38723 K. Con scala unitaria e zero convenzionale, le Tsys
ricostruite dalle marche del FITS e dalle potenze OFF e ON del mock
coincidono con ACS entro 2,274 × 10⁻¹³ K.

**Da approfondire in 9I.** La cadenza dei metadati segue i 37 ms interi
di ACS. Rispetto ai 36,864 ms del mock la differenza nominale è 0,136 ms
per intervallo, pari a 35,36 ms su 260 intervalli a parità di indice.
Il mock non produce spettri esterni. La prova non misura un disallineamento
tra timestamp FITS e spettri reali.

## Test 9E · Stokes in banda decimata sui feed 6 e 2

**Superato su SRT simulato il 29 dicembre 2026.** Il profilo `SKARAB_33`
ha mantenuto la finestra IF 742–758 MHz del test 9D. Con i feed [6,2]
le due sezioni Stokes da 32 768 bin corrispondono ai quattro ingressi
RF nell'ordine [12,13,4,5] del file L/R di 9D. Il confronto esatto ha
confermato feed, IF, polarizzazioni, banda RF 22706–22722 MHz, LO,
attenuazioni e marche di calibrazione. Le due colonne ANTENNA TEMP hanno
formato `2D`.

| Feed | IF | Sezione Stokes | Ingresso in 9D | Tcal (K) | Tsys ACS (K) |
|---:|---:|---:|---:|---:|---:|
| 6 | 0 | 0 | 12 | 33,546509 | 573,537097 |
| 6 | 1 | 0 | 13 | 38,243210 | 644,064216 |
| 2 | 0 | 1 | 4 | 60,225282 | 1137,588655 |
| 2 | 1 | 1 | 5 | 57,153110 | 1060,969542 |

Le quattro Tsys coincidono con il calcolo indipendente e con gli ingressi
corrispondenti di 9D. Il file `20261229-094345-Maintenance-3c286_001_001.fits`
di 120 960 byte contiene 248 righe a 39 ms, con copertura nominale di
9,672 s. Periodo medio 38,999916 ms, massimo 39,026141 ms e deviazione
standard 0,019167 ms. Al termine FitsZilla era inattivo in `MNG_OK`,
Gavino aveva azzerato scan e subscan e SKARAB conservava le quattro Tsys.

## Test 9F · Finestra IF manuale interamente coperta

**9F.2–9F.6 superati su SRT simulato il 29 dicembre 2026.** Con KKG e
`SKARAB_33`, `endSchedule()`
ha conservato le quattro Tsys di 9E nelle posizioni fisiche 12, 13, 4 e 5.
Senza ripetere `initialize`, la chiamata a `setSection` sulla sezione 0
ha portato il bordo inferiore IF a 400,125 MHz su tutte le sette sezioni
Stokes e ha azzerato le 14 Tsys. Riattivando i feed [6,2] le quattro
Tsys erano ancora nulle, con attenuazioni a 7 dB e integrazione ACS
di 39 ms. Le potenze TPI e RMS coincidevano con 9E. Con marca spenta
il ricevitore ha restituito RF iniziale 22364,125 MHz e banda utile
16 MHz per tutti e quattro gli ingressi.

Dopo il cambio di sorgente da 3c286 a 3c48, le nuove Tsys coincidono
con il riferimento calcolato dalle potenze del mock e dalle Tcal di KKG.
Le Tsys sono rimaste invariate durante la registrazione. FitsZilla è
tornato inattivo in `MNG_OK` e Gavino ha azzerato scan e subscan.

| Feed | IF | Tcal nel FITS (K) | Tsys ACS (K) |
|---:|---:|---:|---:|
| 6 | 0 | 35,215917 | 602,078587 |
| 6 | 1 | 40,170756 | 676,526543 |
| 2 | 0 | 66,065201 | 1247,898243 |
| 2 | 1 | 62,824732 | 1166,255481 |

Il file `20261229-133933-Maintenance-3c48_001_001.fits` di 120 960 byte
riporta inizio IF 400,125 MHz per entrambe le sezioni e inizio RF
22364,125 MHz per i quattro ingressi. Rispetto a 9E sono rimasti invariati
feed, IF, polarizzazioni, sezioni, LO, attenuazioni e banda di 16 MHz.
Le quattro marche del FITS coincidono con quelle del ricevitore entro
10⁻⁶ K. Le 249 righe a 39 ms coprono nominalmente 9,711 s, con periodo
medio 39,000022 ms e massimo 39,026141 ms.

## Test 9G · Copertura parziale della finestra IF

**9G.2 e 9G.4–9G.6 superati su SRT simulato il 29 dicembre 2026.**
Con KKG, `SKARAB_33` e feed [6,2], il cambio di IF ha invalidato le
Tsys precedenti. Il log `SKARAB_PARTIAL_IF` indica 100–108 MHz. Dopo
`setSection` il mock ha riportato 24 accumuli (49,152 ms). Ripetendo
`integration=40` si sono ottenuti 19 accumuli (38,912 ms, 39 ms in ACS).

Il file `20261229-134222-Maintenance-3c48_001_001.fits` di 120 960 byte
conserva nelle due sezioni Stokes la finestra digitale 92–108 MHz
(16 MHz, 32 768 bin). Con LO 21964 MHz i quattro ingressi RF riportano
22064–22072 MHz, pari agli 8 MHz coperti dal ricevitore. La copertura
è del 50%. Ordine dei feed, IF, sezioni e attenuazioni a 7 dB sono
rimasti invariati rispetto a 9F.

| Feed | IF | Tcal nel FITS (K) | Tsys ACS prima e dopo la registrazione (K) |
|---:|---:|---:|---:|
| 6 | 0 | 36,381468 | 622,005751 |
| 6 | 1 | 41,440897 | 697,917333 |
| 2 | 0 | 70,654487 | 1334,584756 |
| 2 | 1 | 67,328007 | 1249,852643 |

Le Tsys osservate coincidono con le previsioni del mock. Le 247 righe
a 39 ms coprono nominalmente 9,633 s, con periodo medio 38,999973 ms
e massimo 39,026141 ms. FitsZilla è tornato inattivo in `MNG_OK`.
Resta da verificare in stazione la validità fisica del rapporto fra
Tcal riferita agli 8 MHz utili e potenza ADC a banda piena.

## Test 9H · Attenuazioni differenziate su TotalPower e nel FITS

**9H.1, 9H.2, 9H.4 e 9H.5 superati su SRT simulato il 29 dicembre 2026.**
Con la stessa finestra parziale di 9G, la mappatura letta dai due backend
ha associato gli ingressi SKARAB ai canali TotalPower indicati in tabella.
Partendo da 7 dB su tutti i canali, ogni scrittura ha azzerato la sola
Tsys interessata e conservato le altre. Dopo ogni modifica sono stati
confrontati tutti i 14 livelli TotalPower con il vettore atteso.

| Ingresso SKARAB | Feed | IF | Canale TotalPower | Sezione Stokes | Livello nel FITS (dB) |
|---:|---:|---:|---:|---:|---:|
| 0 | 6 | 0 | 12 | 0 | 2 |
| 1 | 6 | 1 | 13 | 0 | 4 |
| 2 | 2 | 0 | 4 | 1 | 6 |
| 3 | 2 | 1 | 5 | 1 | 8 |

Il file `20261229-134620-Maintenance-3c48_001_001.fits` di 120 960 byte
contiene due sezioni, quattro ingressi RF e 247 righe a 39 ms. Il periodo
medio è 38,999973 ms e il massimo 39,026141 ms. Rispetto a 9G varia
solo la colonna `attenuation` tra i nove campi di RF INPUTS confrontati.
Le Tsys prima e dopo la registrazione coincidono con quelle di 9G.
Il mock genera potenze indipendenti dai livelli del simulatore TotalPower.
La prova verifica l'invalidazione e i metadati, senza misurare la risposta
fisica della catena RF.

**9H.6 superato.** Il ripristino in ordine inverso degli ingressi 3, 2,
1 e 0 ha riportato a 7 dB i canali TotalPower 5, 4, 13 e 12. Ogni
scrittura ha azzerato la sola Tsys corrispondente. Alla fine tutti i 14
canali TotalPower e i quattro ingressi SKARAB erano a 7 dB, con quattro
Tsys nulle. Sono rimasti invariati i feed [6,2], la finestra IF 92–108 MHz,
l'integrazione di 39 ms, lo stato 2 e `busy=MNG_TRUE`.

## Test 9I · Durata dei metadati FITS in modalità NO_DATA

**Analisi dei risultati 9B–9H.** Per N righe consecutive
di periodo P, i timestamp centrali estremi distano (N−1) × P. La copertura
nominale delle integrazioni è N × P. Lo scarto in tabella misura quanto
manca a 10 s usando il periodo intero dichiarato nel FITS.

| Test | Righe | P FITS (ms) | Periodo mock (ms) | Copertura (ms) | Scarto (ms) |
|---|---:|---:|---:|---:|---:|
| 9B | 242 | 40 | 39,998903 | 9680 | 320 |
| 9C | 243 | 40 | 39,998903 | 9720 | 280 |
| 9D | 261 | 37 | 36,864 | 9657 | 343 |
| 9E | 248 | 39 | 38,912 | 9672 | 328 |
| 9F | 249 | 39 | 38,912 | 9711 | 289 |
| 9G | 247 | 39 | 38,912 | 9633 | 367 |
| 9H | 247 | 39 | 38,912 | 9633 | 367 |

**9I.2 superato su SRT simulato.** Nei sette file le tabelle DATA,
ANTENNA TEMP e SERVO hanno lo stesso numero di righe per acquisizione,
per un totale di 1 737 righe per tabella. Tutti i 1 730 intervalli interni
sono finiti e positivi. Lo scarto assoluto massimo dal periodo FITS è
0,0320 ms in 9B e 9C, 0,0257 ms in 9D e 0,0261 ms in 9E–9H, entro la
tolleranza di 0,1 ms. Nessun intervallo supera 1,5 volte il periodo.

**9I.3 · Estremi temporali estratti dai sette FITS.** Sottraendo mezzo
periodo al primo timestamp e aggiungendolo all'ultimo, le durate ricavate
concordano con N × P entro 0,021 ms.

**9I.4 · Confronto con i log completato.** Il DAL di SRT su discos-dev
riporta `FakeDataTimeDelay=400000`, `WorkingThreadTime=80000` e
`WorkingThreadTimeSlice=150000` in µs. Nei log del 29 dicembre 2026,
T₀ è l'ora richiesta in `REQUESTED_START_TIME WAS`, la durata SKARAB
va da `TRANSFER_JOB_RESUMED` a `TRANSFER_JOB_SUSPENDED` e la chiusura
corrisponde a `FILE_FINALIZED`. Tutti gli intervalli sono in ms.

| Test | Inizio FITS − T₀ | Durata SKARAB | Sospensione − fine FITS | Chiusura − fine FITS | Righe stimate / lette |
|---|---:|---:|---:|---:|---:|
| 9B | 0 | 10 007 | 332 | 383 | 242 / 242 |
| 9C | 0 | 10 011 | 293 | 380 | 243 / 243 |
| 9D | +1 | 10 010 | 357 | 393 | 261 / 261 |
| 9E | 0 | 10 011 | 343 | 395 | 248 / 248 |
| 9F | +1 | 10 010 | 303 | 385 | 249 / 249 |
| 9G | −1 | 10 009 | 380 | 392 | 247 / 247 |
| 9H | 0 | 10 012 | 383 | 399 | 247 / 247 |

Lo scarto di copertura si concentra in coda. Tutti i subscan e i relativi
riepiloghi riportano l'evento di chiusura. I log di SKARAB indicano le
transizioni del componente, con precisione al millisecondo.

SKARAB arrotonda il periodo ai millisecondi in `integrationMs()` e lo
trasmette con `noData=true` in `fillMainHeader()`. In 9B e 9C lo scarto
cumulato per arrotondamento tra primo e ultimo indice è inferiore a
0,27 ms. Questo effetto da solo non spiega i 280–367 ms osservati.

Lo Scheduler richiede lo stop a `realStart + duration`. In FitsZilla,
[`getFakeDump()`](../../FitsWriter/src/DataCollection.cpp#L264) genera
righe solo fino all'ora corrente meno il ritardo. Allo stop
[`runLoop()`](../../FitsWriter/src/EngineThread.cpp#L988) chiude il file
appena `processData()` restituisce false, senza attendere che maturino
le ultime righe. Per questi subscan, contando da T₀ le righe con inizio
precedente alla soglia temporale, si ottiene la stima
`ceil((FILE_FINALIZED − T₀ − 400 ms) / P)`. Il risultato coincide con
le righe osservate in sette casi su sette. È una forte indicazione che il
ritardo di FitsZilla spieghi la copertura ridotta in modalità `NO_DATA`.
Il log di chiusura è successivo all'ultima chiamata a `getFakeDump()`,
quindi la stima non garantisce il conteggio esatto in altre acquisizioni.
Questa prova sui metadati non consente di stimare eventuali perdite di
spettri. Nessuna modifica a FitsZilla, Scheduler o CDB per il test 9I.

## Test 9J · Coerenza tra Summary e FITS di subscan

**9J.1 superato su SRT simulato.** Nei sette Summary 9B–9H, `EXPTIME`
corrisponde a N × P in secondi, entro 10⁻⁶ s. Le esposizioni sono
9,680, 9,720, 9,657, 9,672, 9,711, 9,633 e 9,633 s. `NUSEBAND`
coincide con il numero di sezioni del rispettivo subscan (14, 7, 14,
2, 2, 2 e 2). Il riepilogo riporta quindi la copertura nominale delle
righe scritte, inferiore ai 10 s richiesti.

**9J.2 · Ambiguità del Summary in copertura parziale.** Per entrambe
le sezioni Stokes di 9G, con LO 21 964 MHz e conversione RF = LO + IF,
si ottengono i seguenti intervalli in MHz.

| Origine | Inizio RF | Larghezza | Fine RF |
|---|---:|---:|---:|
| LO + finestra digitale della SECTION TABLE | 22 056 | 16 | 22 072 |
| Banda utile in RF INPUTS | 22 064 | 8 | 22 072 |
| Intervallo dedotto da FREQ e BWID nel Summary | 22 064 | 16 | 22 080 |

FitsZilla ottiene la frequenza utile da
[`getCalibrationMark()`](../../FitsWriter/src/EngineThread.cpp#L1472).
[`getSectionSkyFrequency()`](../../FitsWriter/src/DataCollection.cpp#L183)
seleziona il primo ingresso di ogni sezione per `FREQn`.
[`runLoop()`](../../FitsWriter/src/EngineThread.cpp#L426) usa invece
la banda digitale per `BWIDn` e `FREQRESOLn`. I 32 768 bin a
0,00048828125 MHz per bin descrivono correttamente i 16 MHz digitali.
Usando `FREQn` come origine della griglia digitale si introdurrebbe uno
spostamento di +8 MHz, pari a 16 384 bin. Il test riguarda i metadati
`NO_DATA`, senza misura dello spettro reale.

**9J.3 · Verifica estesa ai sette Summary.** Per tutte le 43 sezioni
`FREQn` coincide con la frequenza utile del primo ingresso RF. `BWIDn`
e `FREQBINSn` coincidono con la banda e il numero di bin della sezione
digitale e `FREQRESOLn` con il loro rapporto. Lo script ha stampato lo
scarto `FREQn − (LO + IF iniziale)` per la prima sezione di ogni file.

| Test | Sezioni verificate | Banda digitale / utile (MHz) | Scarto iniziale (MHz) | Scarto in bin |
|---|---:|---:|---:|---:|
| 9B, 9C | 14 + 7 | 1 400 / 1 300 | +100 | +146,285714 |
| 9D, 9E, 9F | 14 + 2 + 2 | 16 / 16 | 0 | 0 |
| 9G, 9H | 2 + 2 | 16 / 8 | +8 | +16 384 |

Nei casi provati lo scarto compare quando il ricevitore esclude la parte
inferiore della finestra digitale. In 9B e 9C lo scarto equivale a una
frazione non intera del numero di bin. Arrotondarlo a un indice intero
introduce un errore residuo. Un taglio al solo bordo superiore potrebbe
lasciare invariata l'origine pur riducendo la banda utile.

Per KKG ricostruire la griglia nominale da LO e SECTION TABLE e verificare
la banda utile in RF INPUTS. Prima di cambiare il formato del Summary
verificare la convenzione attesa dai lettori. L'ambiguità resta aperta
in FitsZilla. Nessuna modifica al codice per il test 9J.

## Test 10A–10B · Preparazione del nodding su SRT simulato

**10A, 10B.1 e 10B.2 superati.** Gavino non aveva scansioni attive,
FitsZilla era inattivo e KKG era in modalità SINGLEDISH. Dopo
`endSchedule()` e `initialize=SKARAB_33`, l'IF automatica è tornata
a 742–758 MHz. Con `integration=40`, `freezeCalibration` e
`enableChannels([7,7])` si sono ottenute sette sezioni Stokes da
32 768 bin, integrazione ACS di 39 ms, stato 2 e `busy=MNG_TRUE`.
I 14 ingressi erano a 7 dB e le Tsys tutte nulle.

Il controllo indipendente ha confermato i feed da 0 a 6, ciascuno con
IF0 e IF1 associate alla stessa sezione. Le potenze lette coincidono
con `TPI = 1000 + 10 × feed + IF` e `RMS = 100 + 10 × feed + IF`.

**10B.3 e 10B.4 superati.** Gavino ha completato la misura `tsys` con
il mock in modalità `ok`. La marca era spenta al termine. I 14 valori
ACS coincidono con il calcolo indipendente di `check-phase4.py tsys`
(tolleranza relativa 10⁻⁶) su RF 22 706–22 722 MHz. Il riferimento
`$MOCKDIR/test10-tsys.json` conserva i valori ACS a piena precisione per
chiave `feed:IF`. La tabella riporta i valori arrotondati a sei decimali.

| Feed | Tsys IF0 (K) | Tsys IF1 (K) |
|---:|---:|---:|
| 0 | 590,541554 | 508,892804 |
| 1 | 1000,927508 | 914,199822 |
| 2 | 1137,588655 | 1060,969542 |
| 3 | 905,365958 | 833,254930 |
| 4 | 1135,806447 | 1077,933374 |
| 5 | 645,055357 | 632,034802 |
| 6 | 573,537097 | 644,064216 |

Per le commutazioni successive confrontare ogni ingresso con la coppia
fisica del riferimento iniziale, senza ripetere la misura Tsys.

## Test 10C · Selezione dei feed 6 e 2

**Superato su SRT simulato.** Dalla configurazione a sette feed,
`enableChannels([6,2])` ha prodotto due sezioni Stokes e quattro ingressi
nell'ordine 6/0, 6/1, 2/0, 2/1. Le quattro Tsys hanno scarto nullo
rispetto al riferimento 10B.4 anche dopo le letture di TPI e RMS.
Sulla connessione TCP 56340, dopo `?set-enable,6,2` il mock ha restituito
TPI [1060, 1061, 1020, 1021] e RMS [160, 161, 120, 121]. Nel tratto
di log non compaiono riconfigurazioni, fine sessione o nuove misure Tsys.

## Test 10D · Inversione dei feed da [6,2] a [2,6]

**Superato su SRT simulato.** Le coppie di IF hanno seguito il rispettivo
feed nelle due sezioni Stokes. Per gli ingressi 2/0, 2/1, 6/0 e 6/1 lo
scarto delle Tsys rispetto al riferimento 10B.4 è risultato nullo. Sulla
stessa connessione TCP 56340 il mock ha accettato `?set-enable,2,6` e
restituito TPI [1020, 1021, 1060, 1061] e RMS [120, 121, 160, 161].
La commutazione è avvenuta senza reinizializzazione o nuova calibrazione.

## Test 10E · Feed centrale in seconda posizione [6,0]

**Superato su SRT simulato.** Nel passaggio da [2,6] a [6,0] il feed 6
è tornato nella prima sezione Stokes. Il feed 0, escluso in 10C e 10D,
ha recuperato nella seconda sezione 590,541554 K su IF0 e 508,892804 K
su IF1. Tutte le quattro Tsys coincidevano con il riferimento 10B.4
con scarto nullo. Dopo `?set-enable,6,0` sulla connessione TCP 56340
il mock ha restituito TPI [1060, 1061, 1000, 1001] e RMS [160, 161,
100, 101]. Nessuna nuova misura Tsys durante la commutazione.

## Test 10F · Selezione di un singolo feed

**10F.1 superato su SRT simulato.** Da [6,0] a [0,0] il numero di sezioni
Stokes è sceso da due a una. Entrambe le IF del feed 0 hanno conservato
le Tsys del riferimento 10B.4 con scarto nullo. Sulla connessione TCP
56340 il mock ha accettato `?set-enable,0,0` e restituito TPI [1000, 1001]
e RMS [100, 101]. Lo stato del frontend è rimasto `ready,1`.

**10F.2 superato su SRT simulato.** Dopo quattro selezioni che lo
escludevano, il feed 5 è stato riattivato con [5,5] al posto del feed 0.
L'unica sezione Stokes ha esposto IF0 e IF1 nell'ordine previsto, con
TPI [1050, 1051] e RMS [150, 151]. Entrambe le Tsys (645,055357 K e
632,034802 K) hanno mostrato scarto nullo rispetto al riferimento 10B.4.

## Test 10G · Ritorno a tutti i feed

**Superato su SRT simulato.** Dopo [5,5], la selezione [7,7] ha
ripristinato 14 ingressi e sette sezioni Stokes. Tutte le Tsys hanno
scarto nullo rispetto al riferimento di 10B.4. I controlli indipendenti
hanno confermato ordine delle IF, mappa delle sezioni, TPI, RMS e calcolo
Tsys per i 14 ingressi a 22 706 MHz con banda di 16 MHz.

Nel log del container compare un solo `SKARAB_TSYS_UPDATED inputs=14`
alle 13:59:15.269. Sono seguite le selezioni [6,2] → [2,6] → [6,0] →
[0,0] → [5,5] → [7,7] senza ulteriori aggiornamenti Tsys o fine sessione.
Alle 14:04:15.082 il container ha registrato il ritorno a 14 ingressi.
Il mock ha confermato `?set-enable,7,7` su TCP 56340. La prova verifica
le commutazioni a trasferimento inattivo. Il collaudo con registrazione
di più subscan è distinto.

## Test 10H · Acquisizioni FITS multiple

**10H.1 superato.** Nella verifica preliminare Gavino era in tracking
su 3c48, senza schedule o scansioni attive. FitsZilla era inattivo in
`MNG_OK`. SKARAB ha riportato i feed [6,2] a 742 MHz e 39 ms. Le quattro
Tsys corrispondevano ancora al riferimento 10B.4 nell'ordine 6/0, 6/1,
2/0, 2/1.

**10H.2 e 10H.2B superati.** La scansione 1 su 3c48 ha prodotto due
subscan consecutivi da 10 s richiesti ciascuno, con una pausa di 3 s
nel client. Sulla connessione TCP 56340 il mock ha confermato due
sequenze `start`, `stop`, `set-filename` con percorsi distinti. Il
container ha preparato il trasferimento una volta e ha registrato due
riprese e due sospensioni prima della chiusura finale.

| Subscan | File nella cartella tmp della scansione | Da ripresa a sospensione | Dimensione |
|---|---|---:|---:|
| 1 | `20261229-140758-Maintenance-3c48_001_001.fits` | 10,012 s | 120 960 byte |
| 2 | `20261229-140812-Maintenance-3c48_001_002.fits` | 10,009 s | 120 960 byte |

Alla fine di ciascun subscan FitsZilla era inattivo in `MNG_OK`,
SKARAB in stato 6 (sessione attiva e trasferimento sospeso). Dopo
`terminateScan()` SKARAB è tornato in stato 2 e Gavino ha azzerato gli
identificatori di scan e subscan. Le quattro Tsys sono rimaste identiche
al riferimento in ogni controllo. Il log di FitsZilla documenta una
sola apertura del Summary e la sua finalizzazione dopo il secondo file.

**10H.3A–10H.3C superati.** I sette campi di SECTION TABLE e i nove
campi di RF INPUTS sono risultati identici fra i due FITS. Gli header
riportano scan 1 e subscan 1 e 2. DATA, ANTENNA TEMP e SERVO hanno lo
stesso numero di righe in ciascun file.

| Subscan | Righe | Periodo medio (ms) | Periodo massimo (ms) | Copertura (s) |
|---|---:|---:|---:|---:|
| 1 | 248 | 39,000079 | 39,026141 | 9,672 |
| 2 | 249 | 39,000022 | 39,026141 | 9,711 |

Tra la fine dell'ultima integrazione del primo subscan e l'inizio della
prima del secondo intercorrono 3,559009 s. L'unico Summary
`Sum_20261229-140758-Maintenance-3c48.fits` dichiara `EXPTIME=19,383` s,
pari a 497 × 39 ms, escludendo l'intervallo tra i subscan. Le due sezioni
Stokes riportano frequenza iniziale 22 706 MHz, banda 16 MHz e 32 768 bin.
Il controllo automatico 10H.3A ha confermato per entrambi i file la
mappa dei quattro ingressi RF sui feed [6,2] e la cadenza a 39 ms.

**10H.4 superato.** Nella scansione 2 su 3c48 la selezione [2,6] ha
invertito l'ordine dei feed. Le Tsys ACS di 2/0, 2/1, 6/0 e 6/1 erano
identiche al riferimento 10B.4 prima della registrazione, alla sospensione
e dopo la chiusura. Alla sospensione SKARAB era in stato 6 e FitsZilla
in `MNG_OK`. Il controllo su
`20261229-141058-Maintenance-3c48_002_001.fits` ha confermato due sezioni
Stokes, quattro ingressi RF e 249 righe a 39 ms (9,711 s nominali).

**10H.5 superato per il file delle 14:12:55.** Con [6,0], il feed
centrale ha occupato la seconda sezione Stokes. Le Tsys ACS di 6/0,
6/1, 0/0 e 0/1 coincidevano con 10B.4 prima della registrazione, alla
sospensione e dopo la chiusura. Il file
`20261229-141255-Maintenance-3c48_003_001.fits` contiene quattro
ingressi e 247 righe a 39 ms (9,633 s nominali).

**10H.6 superato sui quattro file selezionati.** Le verifiche coprono
993 righe (38,727 s nominali), 16 righe RF INPUTS e sei coppie feed/IF
distinte. Il confronto ha confermato ordine, assegnazione alle sezioni,
RF 22 706 MHz, banda 16 MHz, attenuazione 7 dB e coerenza delle Tcal
per coppia fisica. Le Tsys ricostruite dalle Tcal dei FITS e dalle
potenze del mock con scala unitaria differiscono dal riferimento ACS
al massimo di 2,274 × 10⁻¹³ K.

## Test 10I · Ripetibilità e verifica dei cinque percorsi

**Superato.** Ai cinque cicli `start`, `stop`, `set-filename` accettati
su TCP 56340 corrispondono cinque percorsi distinti presenti in archivio.
Per [6,0] le due esecuzioni con identificatori 3/1 hanno prodotto file
separati. Il file `20261229-141130-Maintenance-3c48_003_001.fits`,
escluso dal conteggio iniziale di 10H.6, contiene 249 righe (9,711 s),
quello delle 14:12:55 ne contiene 247 (9,633 s). I due Summary
riportano esposizioni coerenti. I sette campi di SECTION TABLE e i nove
di RF INPUTS sono identici tra le due esecuzioni.

Il totale dei cinque subscan è 1 242 righe a 39 ms, pari a 48,438 s
nominali. Il log del container mostra quattro preparazioni e quattro
chiusure del trasferimento, con due subscan nella prima scansione.
Nell'intervallo osservato non compaiono aggiornamenti Tsys né fine
sessione. La causa della seconda esecuzione 3/1 non è determinabile
dai log disponibili.

## Test 10J · Chiusura della sessione multifeed

**Superato su SRT simulato.** Dalla selezione [6,0], dopo cinque
acquisizioni FITS, `endSchedule()` ha riportato SKARAB in stato 0 con
`busy=MNG_FALSE`. Sono tornati visibili tutti i 14 ingressi sui sette
feed in ordine IF0, IF1, con sette sezioni Stokes, IF 742–758 MHz,
integrazione 39 ms e attenuazioni a 7 dB. Lo scarto rispetto alle 14
Tsys salvate in 10B.4 è risultato nullo su ogni ingresso.

`check-state-acs.py` ha confermato la mappa, le TPI e gli RMS.
`check-phase4.py tsys` ha verificato la calibrazione su tutti i 14
ingressi a 22 706 MHz con banda utile di 16 MHz. Il gruppo 10 è
concluso. Le commutazioni sono state provate tra scansioni, mantenendo
la selezione [6,2] nei due subscan della scansione 1.

## Test 11A · Disponibilità dei ricevitori monofeed SRT

**Superato su discos-dev.** Il Manager ACS ha restituito una sola voce
per ciascun ricevitore e oscillatore locale. I container erano attivi e
le librerie dei due ricevitori presenti in `$INTROOT/lib`. Il DAL indica
`127.0.0.1` per tutti gli endpoint della tabella. Su ciascuna porta era
in ascolto il simulatore DISCOS.

| Codice | Ricevitore | Dewar | LNA | Oscillatore | Porta LO |
|---|---|---:|---:|---|---:|
| CCB | SRT7GHzReceiver | 12900 | 12901 | LO_CBAND | 12700 |
| CCG | SRT5GHzReceiver | 12912 | 12913 | LO_CLOW | 12701 |

Il mock SKARAB era in ascolto su `127.0.0.1:18003`. Il test 11A verifica
la disponibilità dei componenti. Restano da verificare l'attivazione
del ricevitore e le IF effettive.

## Test 11B.1A · Verifica dello stato prima del cambio di ricevitore

**Prerequisiti confermati su SRT, istanza 0.** Il primo tentativo di
11B.1 si è fermato durante l'acquisizione di `MANAGEMENT/FitsZilla`
prima della chiamata a `setup("CCB")`. Il Manager indicava il container
fermo e la porta 4008 era libera. Il log conferma la finalizzazione
dell'ultimo FITS e del Summary. La causa dell'arresto rimane ignota.

Gavino aveva ancora FitsZilla come recorder selezionato, con schedule
vuoto e identificativi di scan e subscan a zero. SKARAB risultava
inattivo e collegato al mock locale sulla porta 18003, protocollo 1.6.3.
Con KKG in SINGLEDISH e SKARAB_33 a 39 ms, le 14 Tsys coincidevano
con il riferimento del gruppo 10. Per la prova di invalidazione si può
procedere senza avviare il recorder.

## Test 11B.1–11B.3 · Cambio di ricevitore da KKG a CCB

**Superati su SRT simulato.** Le 14 Tsys iniziali coincidevano con il
riferimento 10B.4. Dopo `RECEIVERS/Boss.setup("CCB")` il Boss ha riportato
`MNG_OK`, modalità NORMAL, un feed e due IF. Entrambe partivano da
100 MHz con banda 2000 MHz, polarizzazioni [0,1] e LO 5600 MHz.

Subito prima di `freezeCalibration`, SKARAB esponeva ancora 14 ingressi.
Alla verifica del ricevitore ha registrato
`SKARAB_RECEIVER_CHANGED expected=KKG actual=CCB` e rifiutato il
comando con errore 2005/6. Il log TCP conferma che il mock non ha ricevuto
`?freeze-calibration`. Ingressi, sezioni e integrazione sono passati a
zero, `frequency` e `systemTemperature` a vettori vuoti, con
`busy=MNG_FALSE`. Il cambio è stato rilevato durante il comando,
prima di una nuova inizializzazione. La finestra IF nominale del
profilo SKARAB_33 è la stessa per i due ricevitori.

## Test 11C.1–11C.3 · Centraggio automatico e selezione monofeed CCB

**Superati su SRT simulato.** Il mock ha confermato in ordine
`set-receiver,CCB` e `set-configuration,SKARAB_33`. Dopo l'inizializzazione
ACS esponeva i 14 ingressi del catalogo SRT, sette sezioni Stokes e 14 Tsys
nulle. Il log riportava la finestra automatica 742–758 MHz, interamente
coperta. L'integrazione iniziale di 49,152 ms è passata a 38,912 ms
con la richiesta di 40 ms (19 accumuli, 39 ms in ACS).

Dopo `freezeCalibration` e `enableChannels([0,0])` erano attivi solo IF0 e
IF1 del feed centrale, associati alla sezione Stokes 0 da 32 768 bin.
Entrambi gli ingressi erano a 7 dB e avevano Tsys nulla. Con LO a 5600 MHz,
il Boss ha restituito RF 6342–6358 MHz, Tcal di 3,186 e 3,152 K, scala
unitaria e marca spenta. TPI [1000,1001] e RMS [100,101] corrispondevano
alle risposte del mock. Stato 2 e `busy=MNG_TRUE` dopo la selezione.

## Test 11C.4–11C.6 · Selezioni incompatibili e calibrazione CCB

**Superati su SRT simulato.** Le selezioni [1,1], [0,1], [1,0], [6,2],
[6,6] e [7,7] hanno restituito l'errore ACS 2001/12. Nel log del mock
non compare alcun `set-enable` durante i sei tentativi. La selezione
del feed 0 è rimasta attiva con due ingressi, una sezione Stokes,
integrazione di 39 ms, attenuazioni di 7 dB e Tsys ancora nulle.

Gavino ha completato la misura `tsys` con il mock in modalità `ok`.
Le prime due letture TPI hanno restituito [1000,1001], la terza
[1050,1052]. La marca era spenta al controllo finale.

| IF | Tcal (K) | Incremento (conteggi) | K/conteggio | Tsys ACS (K) |
|---|---:|---:|---:|---:|
| 0 | 3,186 | 50 | 0,063720 | 63,720000 |
| 1 | 3,152 | 51 | 0,061803922 | 61,865725 |

Lo scarto massimo rispetto ai riferimenti numerici del test era
7,11 × 10⁻¹⁵ K. Il controllo indipendente `check-phase4.py tsys`
ha confermato entrambe le temperature sulla banda RF 6342–6358 MHz.
Il container ha registrato `SKARAB_TSYS_UPDATED inputs=2`.

## Test 11D.3–11D.4 · Cambio del solo oscillatore locale su CCB

**Superato su SRT simulato.** Prima della variazione erano visibili
14 ingressi e le prime due Tsys erano positive. Variando il LO da 5600
a 5550 MHz su entrambe le IF, il Boss ha continuato a riportare inizio
IF a 100 MHz, banda di 2000 MHz e polarizzazioni [0,1].

`freezeCalibration` è stato rifiutato con errore ACS 2005/6. Ingressi,
sezioni e integrazione sono passati a zero, `frequency` e
`systemTemperature` a vettori vuoti, con `busy=MNG_FALSE`. Dopo il
ripristino del LO a 5600 MHz, `getIFOutput()` ha restituito i valori
iniziali su entrambe le IF. Gli ingressi sono rimasti a zero e le Tsys
assenti.

**11D.4 superato.** Il mock ha confermato `end-schedule` e il passaggio
da `ready,1` a `ready,0`. Alle 18:43:24.668 il container ha registrato
`SKARAB_IF_MISMATCH` su CCB, ingresso 0, con LO 5550 MHz e IF invariata.
Nel tratto di log TCP esaminato non compare `?freeze-calibration`.
Il componente ha quindi bloccato il comando prima dell'invio al frontend.

## Test 11E.1 · Endpoint per il ritorno a KKG

**Superato su SRT simulato.** Il DAL indica il dewar KKG su
`127.0.0.1:12902` e LO_KBAND su
`127.0.0.1:12702`. Le due porte erano in ascolto sul simulatore DISCOS.
Il controllo ripetuto con `ss` ha confermato la connessione attiva di
`maciContainer` (PID 1782) da `127.0.0.1:56340` al mock su
`127.0.0.1:18003`. Il Boss riportava ancora CCB in NORMAL, stato
`MNG_OK`, un feed e due IF. SKARAB era inattivo (stato 0,
`busy=MNG_FALSE`), con integrazione, ingressi e sezioni a zero e
`systemTemperature` vuoto.

## Test 11E.2–11E.3 · Ritorno a KKG e verifica multifeed

**Superati su SRT simulato.** Il Boss è tornato in KKG SINGLEDISH,
stato `MNG_OK`, con sette feed e due IF. Sul feed 0 entrambe le IF
partivano da 100 MHz con banda 1936 MHz e LO 21964 MHz.

Dopo la reinizializzazione di `SKARAB_33` e la richiesta di 40 ms,
ACS riportava 39 ms, sette sezioni Stokes a 742–758 MHz e 14 ingressi
a 7 dB. Tutte le Tsys erano nulle. Il controllo multifeed ha confermato
l'ordine dei feed da 0 a 6, IF0 e IF1 abbinate alla stessa sezione,
TPI e RMS coerenti con il mock. Stato finale 0 e `busy=MNG_FALSE`.
Il gruppo 11 è concluso. Il backend SRT resta collegato al mock.

## Test 12A · Recupero del laboratorio Medicina

**Inventario e prova del frontend simulato superati su discos-dev.**
Nella sessione SRT era presente solo il lock ACS 0. Le porte controllate
per l'istanza 8 e i simulatori Medicina erano libere. La directory
indicata da `~/.skarab-med-dir` conteneva il laboratorio della fase 3,
con CDB, sorgenti Python e log. Il CDB isolato mappa `RECEIVERS/Boss`
su `MedMock.Rx`, `MANAGEMENT/Palmiro` su `MedMock.Pal` e
`BACKENDS/Skarab` su `SkarabImpl`. Il file XML locale indica il frontend
su 127.0.0.1 porta 18004, DIMED simulato sulla porta 15003 e scritture
disabilitate. Il DAL andrà verificato dopo l'avvio dell'istanza 8.

`Phase4.test_receivers` ha confermato nel mock i bordi inferiori di
SKARAB_34 a 742 MHz per KKC, 492 MHz per CCC, CHC e XXP, 167 MHz per
CCCL e CHCL. Il mock ACS della fase 3 espone solo `actualSetup` fisso a
KKC. Per il collaudo ACS occorre aggiungere `mode` e `getIFOutput()` e
rendere selezionabili i ricevitori. Per CCC e CHC distinguere gli 800 MHz
di `setup()` dai 400 MHz di `setMode("NORMAL")` in `RecvBossCore_mc.i`.

## Test 12B · Preparazione del laboratorio Medicina

**Controlli preliminari superati su discos-dev.** Nella copia
`/tmp/skarab-med.BvwKr9/phase4.kho67l`, la funzione `med8` ha impostato
`STATION=Medicina`, `ACS_INSTANCE=8` e percorsi separati per CDB e
`ACS_TMP`. La shell principale è rimasta su SRT, istanza 0.
La compilazione Python di `MedMock/Rx.py` e `MedMock/Pal.py` è riuscita.
Il CDB del Boss contiene `actualSetup` e `mode`. MACI associa Boss e
Palmiro a MedMockContainer e SkarabImpl a SkarabContainer.

Il mock ora implementa `setup()`, `setMode()` e `getIFOutput()`. La lista
`AvailableReceiver` del Boss esaminato comprende CCC, KKC e XXP. CHC
è selezionabile nel codice del mock, che usa una tabella interna. Una
prova positiva di CHC in questo laboratorio non dimostra la sua
disponibilità nel Boss di stazione.

## Test 12C · Avvio dell'istanza ACS 8 e controllo del DAL

**Isolamento confermato in 12C.4.** Il log di avvio riporta il CDB
`/tmp/skarab-med.BvwKr9/phase4.kho67l`. Il DAL sulla porta 3812 ha
restituito `IPAddress="127.0.0.1"`, `Port="18004"`,
`DMedSimulatorPort="15003"` e `DMedWriteEnabled="0"`. Il processo
Python 2324 era in ascolto su entrambe le porte locali. Il Manager di
Medicina sulla porta 3800 non aveva ancora container registrati.

Erano presenti i lock delle istanze 0 e 8. Il Manager e il DAL di SRT
erano in ascolto sulle porte 3000 e 3012. I container Management,
Receivers e Skarab di SRT erano attivi. La connessione di SkarabContainer
al mock SRT sulla porta 18003 era invariata. Il controllo delle porte
conferma l'ascolto dei simulatori. Le risposte TCP del test 12C.2 su
discos-dev non sono incluse nel resoconto ricevuto.

## Test 12D · Attivazione del ricevitore simulato

**12D.1 superato.** MedMockContainer si è registrato sul Manager
Medicina (3800) ed è entrato in stato `Ready` sulla porta 3850.

**12D.2 interrotto all'attivazione.** Il client ha completato i controlli
su istanza 8, stazione Medicina, presenza di Palmiro e assenza di Gavino.
La chiamata `getComponent("RECEIVERS/Boss")` ha restituito
`CannotGetComponentEx` (25/1). La causa più interna riportata dal Manager
è l'errore di attivazione 25/9 in `Acspy/Container.py`, riga 185.

**12D.2A · Diagnosi.** Il processo ha caricato il modulo del laboratorio
corretto. Le letture dirette di entrambi i DevIO hanno seguito il cambio
di stato. Durante `initialize()`, `BaciHelper.addProperty` ha sollevato
`KeyError: '_d__get_mode'`. Nella versione ACS installata la ricerca
automatica del tipo consulta solo il dizionario di `ReceiversBoss`.
L'IDL dichiara `actualSetup` direttamente su questa interfaccia e
`mode` su `CommonReceiverInterface`, da cui il Boss eredita.

Nel solo mock Python la proprietà ereditata è stata registrata con
`addProperty(self, "mode", devio_ref=Field(self,1), prop_type="ROstring")`.
La prova locale con il codice di BaciHelper fornito e oggetti ACS simulati
ha riprodotto il problema e verificato la lettura dinamica dopo la modifica.

**12D.2B superato tramite ACS.** Il client ha acquisito `RECEIVERS/Boss`
e verificato `actualSetup`, `mode` e `getIFOutput()` sulle due IF del
feed 0. Tutte le IF partivano da 100 MHz.

| Ricevitore simulato | Banda dopo setup (MHz) | NARROWBANDWIDTH (MHz) | Ritorno a NORMAL (MHz) | LO (MHz) | IF0 / IF1 |
|---|---:|---:|---:|---:|---|
| KKC | 2000 | — | — | 21964 | L / R |
| CCC | 800 | 150 | 400 | 4600 | L / R |
| CHC | 800 | 150 | 400 | 6400 | L / R |
| XXP | 800 | — | — | 8080 | R / L |

Il controllo finale ha confermato il ripristino di KKC in NORMAL.
Le larghezze di 800 e 400 MHz per CCC e CHC riproducono due percorsi
distinti del Boss Medicina. Il test 12F usa il primo percorso per NORMAL.

**12E superato · KKC e SKARAB_34.** Il container Medicina sulla porta
3852 ha usato il Manager dell'istanza 8 sulla 3800. Le connessioni ai
mock Medicina e SRT sono rimaste distinte, rispettivamente su 18004 e
18003. Il frontend simulato 1.6.3 ha accettato `set-receiver,KKC` e
`set-configuration,SKARAB_34` in quest'ordine, senza `set-section`.

ACS ha esposto due sezioni L/R sul feed 0 con IF iniziale 742 MHz,
banda 16 MHz, 65536 bin e Tsys nulle. Per 40 ms richiesti il mock ha
restituito 9 accumuli (36,864 ms), pubblicati come 37 ms. La scheda
DIMED 8 simulata su `127.0.0.1:15003` era in sola lettura
(`writable=0`). Le attenuazioni di IF0 e IF1 erano 3 e 6,5 dB.
TPI [1000, 1001] e RMS [100, 101] hanno rispettato l'ordine delle IF.
Il backend era libero, con stato 0 e calibrazione ancora da effettuare.

**12F superato · Selezione automatica della IF a Medicina.** Con
`SKARAB_34` il mock ha accettato sette coppie di comandi sulla stessa
connessione TCP. Ogni `set-receiver` ha preceduto `set-configuration`.
Il log del container riporta `source=auto` e 16 MHz utili in tutti i casi.
Nel tratto di log verificato non compaiono `set-section` o scritture DIMED.

| Codice TCP | Modalità del Boss | Inizio IF ACS (MHz) | Centro IF (MHz) | Inizio RF calcolato (MHz) |
|---|---|---:|---:|---:|
| KKC | NORMAL | 742 | 750 | 22706 |
| CCC | NORMAL | 492 | 500 | 5092 |
| CCCL | NARROWBANDWIDTH | 167 | 175 | 4767 |
| CHC | NORMAL | 492 | 500 | 6892 |
| CHCL | NARROWBANDWIDTH | 167 | 175 | 6567 |
| XXP | NORMAL | 492 | 500 | 8572 |
| KKC | NORMAL | 742 | 750 | 22706 |

Il passaggio a XXP ha invertito le polarizzazioni in R/L mantenendo
l'ordine IF0/IF1, le attenuazioni [3, 6,5] dB, TPI [1000, 1001] e
RMS [100, 101]. Il ritorno a KKC ha ripristinato L/R. Tutti i casi
hanno esposto due sezioni da 65536 bin, integrazione 37 ms e stato 0.
La RF iniziale è la somma di LO e inizio IF. La prova verifica i
metadati ACS e i comandi al simulatore. La verifica indipendente della
frequenza programmata sull'hardware resta aperta.

**12G.2–12G.3 superati · Cambio di modalità e banda incoerente.** Per CCC e
CHC simulati, dopo il passaggio da NORMAL a NARROWBANDWIDTH,
`freezeCalibration` ha rifiutato la configurazione precedente con errore
2005/6. La nuova inizializzazione di `SKARAB_34` ha spostato il bordo IF
da 492 a 167 MHz. Al ritorno a NORMAL tramite `setMode`, il Boss simulato
ha esposto 400 MHz su entrambe le IF e `initialize` ha restituito 2005/6.
In tutti e quattro i rifiuti ingressi, sezioni e integrazione sono scesi
a zero, frequenze e Tsys erano vuote e il backend era libero.
Un nuovo `setup` a 800 MHz ha permesso il recupero a 492 MHz per entrambi
i ricevitori. Ripristinato KKC a 742 MHz.

Il container ha registrato due `SKARAB_RECEIVER_CHANGED` (CCC → CCCL
e CHC → CHCL) e due `SKARAB_IF_MISMATCH` (100–500 MHz a fronte di
100–900 MHz attesi). Il mock ha ricevuto solo le sette coppie valide
di `set-receiver` e `set-configuration` per CCC, CCCL, CCC, CHC, CHCL,
CHC e KKC. Nessun `freeze-calibration`, `set-section` o comando di
scrittura DIMED nel tratto esaminato.

**12H.1–12H.2 superati · Bordo IF negativo.** Su CCCL e CHCL i profili
5–8 avrebbero richiesto rispettivamente −200, −145, −81 e −12,5 MHz
come bordo inferiore. Tutti gli otto tentativi sono stati respinti
localmente con errore 2001/11. Sullo stesso ricevitore è rimasta valida
la configurazione `SKARAB_34` a 167 MHz con due sezioni, integrazione
37 ms e attenuazioni di 3 e 6,5 dB. Su entrambi i ricevitori
`SKARAB_9` è stato accettato con inizio IF 15 MHz, banda 320 MHz
e 32768 bin. Il log TCP contiene cinque configurazioni valide
(34 e 9 per ciascun ricevitore, poi 34 su KKC) e nessuna dei profili
rifiutati. Nessun `set-section` o comando di scrittura DIMED.

**12I superato · Tutti i 34 profili su sei codici Medicina.** Il client
ACS ha provato 204 combinazioni nell'istanza 8. Le 196 inizializzazioni
valide comprendono 112 profili L/R e 84 Stokes. Per ciascuna sono stati
verificati la mappatura dei due ingressi, la polarizzazione, la frequenza
iniziale, la banda, il sample rate, i bin, l'integrazione, le attenuazioni,
le Tsys iniziali e lo stato del backend.

| Codici TCP | Valide per codice | Rifiuti per codice |
|---|---:|---:|
| CCC, CHC, XXP, KKC | 34 | 0 |
| CCCL, CHCL | 30 | 4 |

Il conteggio distingue 24 casi in bypass a 1400 MHz, 160 finestre
decimate interamente coperte e 12 con copertura parziale. Gli otto
rifiuti previsti per bordo negativo hanno restituito 2001/11. La sequenza
dei 392 comandi TCP di selezione e configurazione coincide con le 196
coppie attese. Nessun `set-section` o comando di scrittura DIMED.
La sequenza si è conclusa su KKC con `SKARAB_34`, IF iniziale 742 MHz,
integrazione 37 ms e backend libero.

**12J.2–12J.3 superati · Finestre manuali su CCCL e CHCL.** Per entrambi
i ricevitori simulati, con IF utile 100–250 MHz e profilo `SKARAB_34`,
le richieste sulla sezione 1 hanno aggiornato entrambe le IF. Il frontend
ha accettato cinque `set-section` per ricevitore, tutti sulla sezione
globale 0. La ripetizione a 167,125 MHz non ha generato un secondo invio.

| Inizio IF richiesto (MHz) | Esito per ricevitore | Intervallo utile (MHz) |
|---:|---|---|
| 84 | Errore 2001/11, conservati 167 MHz | Nessuna sovrapposizione |
| 92 | Parziale, 8 MHz | 100–108 |
| 100 | Completa, 16 MHz | 100–116 |
| 167,125 | Completa, 16 MHz | 167,125–183,125 |
| 234 | Completa, 16 MHz | 234–250 |
| 242 | Parziale, 8 MHz | 242–250 |
| 250 | Errore 2001/11, conservati 242 MHz | Nessuna sovrapposizione |

Il log del container conferma le quattro segnalazioni `SKARAB_PARTIAL_IF`.
Le attenuazioni sono rimaste a 3 e 6,5 dB. Nessuna scrittura DIMED nel
log del mock. Ripristinato KKC con IF automatica a 742 MHz e integrazione
37 ms.

**13A.2–13A.3 superati · Protezione DIMED in sola lettura.** Con KKC e
`SKARAB_34` nell'istanza 8, il test ha caricato Tsys sintetiche di 100 e
200 K con `setKelvinCountsRatio`. Con `DMedWriteEnabled="0"` entrambi i
tentativi IDL e i quattro comandi testuali (L, R, LR e valore comune)
hanno restituito 2001/22. Le eccezioni IDL riportavano
`DIMED writes disabled in SKARAB CDB`. Il mock non ha ricevuto alcun
comando `A 8`. Dopo ogni rifiuto le attenuazioni di IF0 e IF1 erano
ancora 3 e 6,5 dB, le Tsys erano invariate e lo stato era 0.
Al termine il backend era libero con integrazione 37 ms.

**13B superato · Variazioni esterne sul mock DIMED.** Con le scritture
di SKARAB ancora disabilitate, il client di prova ha modificato direttamente
il simulatore locale della scheda 8. Dopo ogni variazione ha chiamato
`setTime()` per eseguire subito la verifica dello stato e rileggere i
livelli. La prova non misura il tempo di rilevamento del controllo periodico.

| Operazione sul mock | IF0 / IF1 (dB) | Tsys IF0 / IF1 (K) |
|---|---|---|
| Valori iniziali | 3 / 6,5 | 100 / 200 |
| Canale 0 a 5,5 dB | 5,5 / 6,5 | 0 / 200 |
| Ripristino del canale 0 | 3 / 6,5 | 0 / 200 |
| Nuova calibrazione sintetica | 3 / 6,5 | 100 / 200 |
| Canale 2 a 8 dB | 3 / 8 | 100 / 0 |
| Ripristino del canale 2 | 3 / 6,5 | 100 / 0 |

Il log contiene quattro scritture esterne con risposta `ack`, inclusi i
due ripristini. I canali 1 e 3 sono rimasti a 4,5 e 17,5 dB. Ogni
variazione ha invalidato solo la Tsys della IF interessata. Riportare
l'attenuazione al valore iniziale ha lasciato quella Tsys a zero.
Al termine `busy=MNG_FALSE` e integrazione 37 ms.

**13C.2 superato · Arresto del solo SkarabContainer Medicina.** Il log
di Medicina registra l'arresto del monitoraggio, la distruzione dei
thread sender e supervisore e l'uscita del container con codice 0.
Il Manager dell'istanza 8 ha confermato l'arresto e la porta 3852 era
libera. MedMockContainer è rimasto attivo sulla porta 3850. A SRT,
SkarabContainer era attivo sulla 4042 e il processo 1782 conservava la
connessione da 127.0.0.1:56340 al mock su 127.0.0.1:18003.

**13C.3A superato · Disallineamento dopo la modifica del CDB.** Il
controllo ha confermato il backup identico al file iniziale e il mock
Medicina (PID 2324) in ascolto su loopback alle porte 15003 e 18004.
Sul DAL dell'istanza 8 (porta 3812), `cdbWrite` ha riportato il passaggio
di `DMedWriteEnabled` da 0 a 1. Sul disco sono cambiati solo il flag e
la cronologia jDAL. La successiva lettura `cdbRead -raw` restituiva
ancora 0. Gli endpoint erano invariati.

**13C.4 superato · Valore effettivo dopo la riattivazione.** Il nuovo
container Medicina ha registrato `SKARAB_DMED board=8 host=127.0.0.1
port=15003 writable=1`. Il componente ha quindi caricato il flag abilitato.
La lettura diretta del DAO del test 13C.3B non è inclusa nei risultati
ricevuti. La causa del disallineamento con la precedente lettura
`cdbRead -raw` resta da determinare.

Prima di inizializzare un profilo, il backend ha restituito protocollo
1.6.3, stato 0, `busy=MNG_FALSE`, zero ingressi e zero sezioni. Il PID
6055 era collegato al mock Medicina sulla porta 18004. La connessione
di SRT (PID 1782, porta 18003) è rimasta invariata.

**13C.5–13C.6 superati · Scritture tramite SKARAB su DIMED simulato.**
Con KKC e `SKARAB_34` la richiesta IDL di 3 dB su IF0, già impostata
a 3 dB, ha mantenuto le Tsys sintetiche di 100 e 200 K senza inviare
scritture. La successiva richiesta di 5,5 dB su IF0 ha portato le Tsys
a [0, 200] K. Dopo una nuova calibrazione il comando
`setAttenuation=0,R,8` ha portato le Tsys a [100, 0] K.

Il ripristino con `setAttenuation=0,LR,3,6.5` ha riportato IF0 e IF1 a
3 e 6,5 dB, lasciando entrambe le Tsys a zero. Il mock ha confermato
esattamente quattro scritture sulla scheda 8, in ordine
`A 8 0 5.5`, `A 8 2 8`, `A 8 0 3` e `A 8 2 6.5`.
Le letture dirette della scheda e le proprietà ACS concordavano dopo
ogni operazione. I canali 1 e 3 sono rimasti a 4,5 e 17,5 dB.
Il backend ha concluso la prova libero, con stato 0 e integrazione 37 ms.

**13C.7 superato · Limiti e validazione delle attenuazioni DIMED.**
SKARAB ha rifiutato sette richieste IDL e dieci comandi testuali con
errore 2001/11. La prova comprendeva ingressi e polarizzazioni inesistenti,
valori fuori intervallo o fuori passo, NaN, infinito e comandi LR con
un solo valore errato. Nessuna scrittura ha raggiunto il mock durante
questi tentativi. Le Tsys sono rimaste a 100 e 200 K.

Il simulatore ha confermato sei scritture sulla scheda 8. Su IF0 sono
stati verificati 0 e 0,5 dB, su IF1 31,5 e 31 dB. Ogni modifica ha
invalidato soltanto la Tsys associata. Il ripristino ha riportato i
quattro canali DIMED a 3, 4,5, 6,5 e 17,5 dB rispettivamente, con
entrambe le Tsys a zero. Stato finale 0, backend libero e integrazione
37 ms.

**13D.1–13D.2 · Ripresa del laboratorio Medicina.** Alla ripresa il
Manager dell'istanza 8 rispondeva, ma segnalava MedMockContainer e
SkarabContainer entrambi fermi. La richiesta di `RECEIVERS/Boss` è
fallita con `CannotGetComponentEx` 25/1 perché MedMockContainer non era
registrato. La causa dell'arresto dei due container resta da accertare.
Il mock Python (PID 2324) era ancora in ascolto su loopback alle porte
15003 e 18004, senza connessioni attive sulla 18004. SkarabContainer SRT
risultava attivo sulla 4042. La riga `writable=1` del 29 dicembre si
riferisce alla precedente attivazione.

**13D.4 superato · Ripristino del laboratorio Medicina.** Il 30 dicembre
alle 08:19:35 il nuovo log ha confermato la scheda 8 simulata su
`127.0.0.1:15003` con `writable=1`. Il componente Medicina (PID 8909)
era collegato al mock sulla porta 18004. La connessione SRT dal PID
1782 alla porta 18003 è rimasta invariata.

Con KKC in NORMAL e `SKARAB_34`, il backend ha esposto due ingressi e
due sezioni L/R a 742 MHz, integrazione 37 ms, attenuazioni di 3 e
6,5 dB e Tsys a zero. Il controllo ACS ha confermato stato 0, backend
libero, TPI [1000, 1001] e RMS [100, 101] nell'ordine IF0, IF1.

**13D.5–13D.6 superati · Polarizzazioni XXP e attenuazioni DIMED.**
Il ricevitore simulato XXP ha restituito IF 100–900 MHz, LO 8080 MHz
e polarizzazioni [1, 0]. Entrambi i profili hanno scelto la finestra
492–508 MHz, centrata a 500 MHz e interamente coperta.

| Profilo | Sezioni | inputSection | Bin per sezione | Integrazione ACS |
|---|---|---|---:|---:|
| SKARAB_34 | 2, RCP e LCP | [0, 1] | 65536 | 37 ms |
| SKARAB_33 | 1, Stokes | [0, 0] | 32768 | 39 ms |

Con Tsys sintetiche [100, 200] K, il comando `0,L,5.5` ha modificato
il canale 0 della scheda 8 e azzerato solo IF0 (RCP). Dopo la nuova
calibrazione, la scrittura IDL di 8 dB su IF1 (LCP) ha modificato
il canale 2 e azzerato solo IF1. Ripetere i valori già applicati via
IDL e comando ha conservato le Tsys senza ulteriori scritture TCP.

Il mock ha confermato otto scritture in totale, quattro per profilo
incluso il ripristino a 3 e 6,5 dB. I canali 1 e 3 sono rimasti a 4,5
e 17,5 dB. La prova verifica la convenzione elettrica L/R nel mock.
Resta da confermare il cablaggio XXP in stazione.

Al ritorno a KKC con `SKARAB_34` il log indica IF iniziale 742 MHz.
Il controllo ACS ha confermato due sezioni, stato 0, backend libero,
TPI [1000, 1001] e RMS [100, 101]. Le Tsys sono tornate a zero.
Al termine della prova le scritture DIMED del laboratorio erano ancora
abilitate. Il ripristino del flag a zero richiede una verifica separata.

## Test 14 · Regressione e ripristino degli ambienti

**14A superato · Regressione su discos-dev.** Il 30 dicembre sono
passati i test C++ di stato, canale comandi, DIMED e sender, i cinque
test Python e i controlli dei quattro cataloghi. Ciascun catalogo
contiene 34 profili, con 14 ingressi a SRT e 2 a Medicina. La libreria
compilata e quella installata in `$INTROOT/lib` hanno mantenuto lo
stesso SHA-256 della prima installazione della fase 4
(`920746f766cc7c81d127f0bf70dd8f5796a9017fec203e6c4c290a633071222f`).

**14B.1–14B.2 superati · Arresto di SkarabContainer Medicina.**
Il controllo preliminare ha confermato il CDB di laboratorio su ACS 8,
il backup presente e `DMedWriteEnabled=1` su disco. Alle 08:24:38 il
componente ha fermato il monitoraggio e distrutto sender e supervisore.
Alle 08:24:41 il container è uscito con codice 0. Durante l'arresto
`acsutilBlock` ha segnalato l'uso incompatibile di `-p` e `COMMAND`.
Il Manager ha confermato l'arresto, la porta 3852 era libera e la
connessione al mock sulla 18004 era chiusa. MedMockContainer era
ancora attivo sulla 3850. Il PID 1782 di SRT ha mantenuto la stessa
connessione alla 18003. FitsZillaContainer risultava già fermo a SRT
prima dell'arresto di SkarabContainer Medicina.

**14B.3–14B.4 superati · Ripristino della protezione DIMED.**
Con SkarabContainer fermo, `cdbWrite` sul DAL Medicina della porta 3812
ha riportato `DMedWriteEnabled` da 1 a 0. Tutti gli attributi della
radice XML su disco coincidono con quelli di `Skarab-before-13c.xml`.
La lettura diretta del DAO dell'istanza 8 ha confermato il valore 0,
l'indirizzo 127.0.0.1 e le porte 18004 per SKARAB e 15003 per DIMED.
Il controllo del DAO conferma il ripristino senza riavviare il componente.
Resta da chiarire la precedente discrepanza con `cdbRead -raw` in 13C.3A.

Al termine del controllo il Manager indicava come unico container attivo
MedMockContainer sulla porta 3850. Il processo `phase3-mock.py Medicina`
(PID 2324) era in ascolto su entrambe le porte di loopback del laboratorio.

**14B.5–14B.7 · Chiusura di ACS 8 e isolamento di SRT verificati.**
Il 30 dicembre `acsStop -b 8` ha terminato con codice 0. Il log riporta
l'arresto dei servizi dell'istanza 8, inclusi Manager e CDB, e la
rimozione del lock alle 08:28:13. Le porte 3800, 3812, 3850 e 3852
risultavano libere. L'estratto conferma lo stato finale di MedMockContainer
senza documentare separatamente l'esito di `acsStopContainer` del 14B.5.

È rimasto il solo lock di ACS 0. A SRT le porte 3000 e 3012 erano in
ascolto e il Manager riportava attivi CalibrationTool, Management,
Receivers, TotalPower e Skarab. Il PID 1782 conservava la connessione
da 127.0.0.1:56340 a 127.0.0.1:18003. Il mock Medicina indipendente
da ACS (PID 2324) era ancora in ascolto su 127.0.0.1 alle porte
15003 e 18004.

**14C.2 superato · Stato ACS prima del ripristino SRT.**
Gavino era in `MNG_OK` sul progetto Maintenance, senza schedule e con
scan e subscan a zero. Restavano selezionati Skarab, FitsZilla e device 0.
Il ricevitore era KKG in SINGLEDISH. Skarab rispondeva con protocollo
1.6.3, profilo SKARAB_33, stato 0, 14 ingressi, 7 sezioni e integrazione
di 39 ms. Le 14 Tsys erano a zero. Entrambi i backend erano liberi
con tutte le attenuazioni a 7 dB. TotalPower riportava stato 448,
come al controllo iniziale. CalibrationTool era in `MNG_OK` sul device 0
con registrazione inattiva. Gavino indicava ancora FitsZilla come recorder.

**14C.3 superato · Ripristino dello Scheduler SRT.** Gavino ha accettato
`chooseBackend=TotalPower` e `chooseRecorder=MANAGEMENT/CalibrationTool`.
La rilettura ha confermato entrambe le selezioni, stato `MNG_OK`,
device 0, progetto Maintenance, schedule vuota e scan e subscan a zero.

**14C.4 superato · Verifica degli endpoint prima del riavvio.** Nessun
listener sulle porte Medicina 3800, 3812, 3850, 3852, 15003 e 18004.
Questo conferma la chiusura delle porte del mock prevista dal test 14B.8.
Su SRT (ACS 0), XML e DAL indicavano entrambi `127.0.0.1:12803` e
`discos-simulato` era in ascolto sulla 12803. SkarabContainer sulla
4042 manteneva la connessione del PID 1782 al mock SRT (PID 38406)
su `127.0.0.1:18003`.

**14D.1 superato · Arresto del container SRT collegato al mock.**
Il 30 dicembre alle 08:32:01,245 il componente ha avviato la chiusura.
Il log conferma l'arresto del monitoraggio e la distruzione dei thread
sender e supervisore. Alle 08:32:02,780 SkarabContainer è uscito con
codice 0.

**14D.2–14D.3 superati · Riconnessione al simulatore originale SRT.**
Il nuovo SkarabContainer ha raggiunto `Ready` sul Manager dell'istanza 0.
Il PID 39143, in ascolto sulla 4042, era collegato da 127.0.0.1:45906
a 127.0.0.1:12803. Nessuna connessione attiva verso la 18003.
La libreria `libSkarabImpl.so` caricata dal processo e quella installata
in `$INTROOT/lib` avevano entrambe inode 23202224.

Il simulatore ha risposto con protocollo 1.2 e configurazione SKARAB_34.
`CCommandLine::getConfiguration()` interroga direttamente il frontend.
Il componente ACS appena attivato era libero, con stato 0, tempo positivo,
integrazione, ingressi e sezioni a zero. La verifica è avvenuta in sola
lettura.

**14E.1–14E.2 · Chiusura del mock SRT confermata.** Alla verifica finale
`ps -p 38406` non ha trovato il processo del mock e `ss -ltnp` non ha
rilevato listener sulla porta 18003.

**14E.3 superato · Verifica funzionale finale SRT.** Il controllo ACS
ha confermato Gavino in `MNG_OK`, senza schedule, con scan e subscan
a zero, device 0, backend TotalPower e recorder CalibrationTool.
Il ricevitore era KKG in SINGLEDISH. SKARAB rispondeva in protocollo 1.2,
stato 0, libero, con zero ingressi e sezioni. TotalPower era libero
con le 14 attenuazioni a 7 dB. CalibrationTool era in `MNG_OK` e non
registrava.

## Comportamento e compatibilità

- Le IF nominali vengono dalla tabella generata `ReceiverBands.inc`.
  La frequenza esposta è il bordo inferiore della finestra digitale, in MHz.
  Prima della programmazione si controllano la banda filtrata e l'ordine
  delle polarizzazioni su tutte le IF fisiche tramite `getIFOutput()`.
  Una discrepanza, anche per banda ridotta dal LO, blocca il setup.
  Un cambio di LO, banda filtrata o ricevitore rilevato dopo il setup
  richiede una nuova inizializzazione. Verificare `SKARAB_IF_MISMATCH`,
  `SKARAB_IF` e `SKARAB_PARTIAL_IF` nel log.
- I profili 5–8 di CCCL e CHCL sono bloccati per bordo negativo.
  Una finestra manuale interamente esterna alla IF utile è rifiutata.
  Con KKG e SKARAB_34 il test della fase 3 che spostava il bordo
  a 0 MHz ora deve fallire e conservare la frequenza precedente.
- Le misure ADC usano tutta la banda disponibile. È accettato soltanto
  `setTsysRange=0,0`. La Tcal calcolata dallo Scheduler dipende dalla banda
  RF della sezione. Verificare in stazione la validità fisica del rapporto
  per finestre ristrette. Lo zero rimane convenzionale. `getZero()` apre una
  nuova misura, invalida i fattori precedenti ed è vietato durante il campionamento.
- Prima di puntare serve una Tsys valida sul feed usato e livelli confermati.
  Ripetere la misura dopo variazioni dei livelli interessati, perdita di
  connessione di controllo, cambio di profilo o IF. Con il simulatore 1.2
  dopo una disconnessione in sessione confermare la selezione con `enable`
  o chiudere con `endSchedule`. Se la IF era personalizzata ripetere anche
  `initialize` e `setSection`.
  Il solo riordino conserva i fattori per coppia fisica. La lettura
  `systemTemperature` restituisce zero per ingressi senza misura e −1 per
  la sentinella dello Scheduler. Una nuova misura sostituisce la precedente.
- Il sender applica il fattore K/count una volta per IF. Il flusso CT
  usa IF0 e IF1 in L/R e IF0 in Stokes. Per XXP la corrispondenza è
  IF0 RCP e IF1 LCP. Gli identificativi DIMED restano quelli elettrici
  della scheda 8. La mappa dei comandi DIMED L/R va confermata sul cablaggio
  prima di qualsiasi uso reale. Le scritture di produzione restano disabilitate.

## Fase 4G · Verifica della configurazione del frontend

Queste modifiche sono successive al collaudo ACS del 28–30 dicembre.
All'apertura di ogni connessione di controllo il componente legge il saluto
e interroga `get-section` e `get-enabled-feeds`. Un errore di stato documentato,
come `unconfigured`, conferma la disponibilità del comando senza fornire dati
utilizzabili. Solo la risposta `fail,invalid command 'nome-comando'` con il
nome corrispondente identifica un comando assente. I frontend privi anche
di una sola lettura richiedono un aggiornamento. Il simulatore con saluto
esattamente `1.2` conserva il percorso precedente e non riceve i due comandi.

Il controllo confronta il profilo, il ricevitore, la IF nominale, la banda,
il sample rate, i bin, il codice di polarizzazione e l'origine della finestra.
Per Stokes il catalogo usa 3 e il comando manuale invia 2. La tolleranza
sull'inizio IF è 10⁻⁹ MHz. `get-ddcoffset` rimane diagnostico e la griglia
nominale resta invariata. Il controllo della selezione distingue una sessione
attiva dalla mappa a riposo e confronta gli identificativi fisici in ordine.
Per N feed occorrono 2N misure ADC anche in Stokes.

Le letture si ripetono dopo l'inizializzazione, il cambio IF, la selezione
dei feed e la chiusura della sessione. Vengono controllate anche durante
la supervisione, prima delle letture di potenza, alla pubblicazione e al
riutilizzo delle Tsys, alla preparazione dell'header e alla ripresa del
trasferimento. Rimangono i controlli di IF, LO e polarizzazione sul Boss.
Il sender di CalibrationTool verifica la propria connessione all'apertura
e a ogni riconnessione. A regime continua a chiedere un solo campione per ciclo.

Una discrepanza verificata sul canale di controllo invalida la configurazione.
Chiudere l'eventuale sessione, reinizializzare e ripetere la calibrazione.
Dopo una perdita della connessione di controllo, anche se la configurazione
e l'ordine dei feed vengono riconfermati, occorre una nuova Tsys. Se il sender
non può confermare il contesto, interrompe il puntamento e revoca i fattori.
Le due interrogazioni sono indipendenti. Durante una misura serve un solo
client di scrittura per evitare modifiche fra le letture.

### Collaudo locale 4G

- Superati i test C++ di stato, TCP, DIMED e sender, i sei test Python,
  i quattro cataloghi e i 306 confronti nominali. Le prove TCP includono
  scambio dei feed a parità di lunghezza, risposte malformate, supporto
  parziale, timeout, disconnessione e compatibilità 1.2.
- Prova supplementare su loopback con il client C++ e il frontend
  `discos_backend` a `4da97c0`. Un adattatore Python 3 temporaneo ha
  eseguito il dispatcher con schede e processi di acquisizione simulati.
  Accettate 102 combinazioni SRT e 196 Medicina. Confermati gli otto
  rifiuti previsti per CCCL e CHCL. Verificati anche 400,125375 MHz
  manuali, selezione, riconnessione, TPI, RMS e fine sessione.
  La suite `run_tests unit` ha registrato 296 successi e 3 test saltati.
- Prova isolata di `CommandLine.cpp` con servizi ACS sostituiti da stub
  temporanei e mock su loopback. Verificati il riordino richiesto, il
  rifiuto del riordino esterno, il cambio IF e LO, la revoca della scala
  e la riconnessione con selezione invariata e modificata. Il saluto 1.2
  è stato simulato. Restano da misurare latenza e cadenza su hardware.

### Collaudo ACS 4G

**SRT simulato su `discos-dev`, istanza 0, 30–31 dicembre 2026.**
Collaudo ACS 4G concluso con esito positivo. Le prove funzionali e le
verifiche di ripristino fino alla 4G.7F sono superate. SRT è tornato sul
simulatore originale con la libreria 4G.

**4G.2–4G.4 · Installazione e connessione.** La compilazione ACS è riuscita.
La libreria compilata e quella installata avevano lo stesso SHA256
(`affd5a7f851cb83497e7f432994afbc8c5a8ec17279bb0eab9e24c5db0b6bec4`).
Sul simulatore 1.2 alla porta 12803, `SKARAB_34` con KKG ha esposto 14
ingressi e 14 sezioni, IF 742 MHz, banda 16 MHz e integrazione 40 ms.
Sul mock 1.6.3 alla porta 18003, entrambe le letture iniziali hanno
restituito `fail,unconfigured`. Dopo l'inizializzazione di `SKARAB_33`
il frontend ha confermato prima i sette feed a riposo e poi la selezione
attiva [6, 2], con quattro ingressi e due sezioni Stokes.

Durante la commutazione, il file XML e il campo `Port` letto con
`get_DAO_Servant("alma/BACKENDS/Skarab").get_long("Port")` indicavano
18003. Sia `get_DAO()` sia `cdbRead -raw` restituivano ancora 12803,
con e senza slash iniziale. Il componente si è collegato a 18003.
Dopo il ripristino di XML e DAO a 12803, la connessione attiva è rimasta
sul mock. La causa della divergenza tra le letture resta da chiarire.

**4G.5 · Canale di controllo.** Le prove usavano `SKARAB_33`, feed [6, 2]
e quattro Tsys valide. L'integrazione pubblicata era 39 ms.

| Prova | Evidenza | Esito |
|---|---|---|
| 5B–5C, perdita TCP con selezione invariata | Da 33108 a 33174. Dopo una completion transitoria (20, 5), la seconda lettura di stato è riuscita a 1,003 s. | Riconfermati profilo, feed e integrazione senza ripetere i comandi di configurazione. Quattro Tsys azzerate, TPI e RMS corretti. La nuova calibrazione ha riprodotto i riferimenti. |
| 5D–5E, inversione esterna a connessione attiva | [6, 2] → [2, 6]. Errore 2005/7 con causa 2005/8, indice 0, atteso 6 e ricevuto 2. | Nessuna richiesta TPI. Configurazione invalidata. Dopo `endSchedule()` e reinizializzazione, nessuna Tsys residua sui 14 ingressi. Ricalibrazione riuscita. |
| 5F, inversione durante la disconnessione | Il client 33349 ha invertito i feed dopo la chiusura di 33174 e prima dell'apertura di 33350. Errori 2005/1 e poi 2005/7. | Nessuna richiesta TPI. Ingressi, sezioni e integrazione azzerati, Tsys vuote. La sessione remota è rimasta attiva fino a `endSchedule()`. |

**4G.6B–6E · Puntamento con CalibrationTool.** Due cross scan di 3c286
con KKG, `SKARAB_2` Stokes, feed [2, 6], device 0 e integrazione 40 ms.
Il confronto tra log TCP e file CT ha usato il feed 2, IF 0, con
1,10955057684279 K/count. I file sono `20261231-074620-Maintenance-3c286.dat`
e `20261231-074811-Maintenance-3c286.dat`.

| Scan | Asse | Porta client | Campioni | Frequenza (Hz) | Periodo medio (ms) | Errore massimo (K) |
|---|---|---:|---:|---:|---:|---:|
| 1 | LAT | 33524 | 294 | 9,79850 | 102,05645 | 0,004990066 |
| 1 | LON | 33526 | 294 | 9,79924 | 102,04868 | 0,004995102 |
| 2 | LAT | 33570 | 293 | 9,79217 | 102,12240 | 0,004985731 |
| 2 | LON | 33572 | 294 | 9,79954 | 102,04559 | 0,004980925 |

Tutti i 1 175 campioni rientrano nella tolleranza di 0,00501 K.
Il massimo dei 1 171 intervalli interni è stato 102,9681 ms. Su ciascuna
connessione il sender ha richiesto una sola volta `get-section` e
`get-enabled-feeds`, in quest'ordine, poi solo `get-calibration-data,2`.
Le frequenze medie per asse si discostano meno dello 0,05% dal test 8C.
La durata dei comandi è stata 85,73 e 85,62 s contro 83,60 s in 8C.
Le misure di cadenza non spiegano la differenza di durata complessiva.

**4G.6F · Protezione del sender.** Con quattro Tsys valide e BulkData
collegato direttamente a CalibrationTool, `sendHeader()` e `sendData()`
con avvio differito di 2 s sono riusciti. Il client 33676 ha invertito
i feed da [2, 6] a [6, 2]. Il sender sulla porta 33680 ha verificato
sezione e feed e ha chiuso la connessione prima di chiedere campioni.
Alle 07:54:56.064 `CSenderThread::pollPointing()` ha registrato
`get-enabled-feeds: index 0 expected 2 got 6`. Il canale di controllo
33350 non ha interrogato il mock durante l'inversione. Dopo il ripristino
di [2, 6] e la disconnessione BulkData, le quattro Tsys erano a zero.
SKARAB ha mantenuto quattro ingressi, due sezioni e 40 ms. CalibrationTool
era fuori registrazione con `MNG_WARNING`, coerente con la chiusura di un
flusso senza campioni in `CDataCollection::startStopStage()`.

**4G.7A–7D · Ripristino SRT.** Dopo `endSchedule()`, SKARAB ha riportato
stato 0, `MNG_FALSE` per `busy` e 14 Tsys azzerate. Il reset ha riportato
CalibrationTool da `MNG_WARNING` a `MNG_OK`. Lo scheduler è tornato su
TotalPower. XML e DAO indicavano entrambi `127.0.0.1:12803`. Il container
ha fermato il monitoraggio, distrutto sender e supervisore ed è uscito
con codice 0. Al riavvio il processo sulla porta 4042 si è collegato a
12803 con protocollo 1.2. La libreria caricata e quella installata avevano
lo stesso inode, 23202224. Lo SHA256 installato coincideva con quello 4G.
Il mock sulla porta 18003 non aveva connessioni attive.

**4G.7E · Arresto del mock temporaneo.** La verifica finale con `ss` e
`ps` ha confermato che la porta 18003 era libera e il processo del mock
(PID 15281) era terminato. SkarabContainer (PID 327) manteneva la stessa
connessione TCP da `127.0.0.1:47362` al simulatore originale su
`127.0.0.1:12803`.

**4G.7F · Verifica finale ACS.** `final-check.py` è terminato con codice 0.
Gavino era in `MNG_OK`, senza schedule, con scan e subscan a zero, progetto
`Maintenance`, device 0, TotalPower e CalibrationTool. Il ricevitore era
KKG in modalità `SINGLEDISH`. Il simulatore riportava `SKARAB_34` e il
componente ACS era a riposo, con integrazione, ingressi e sezioni a zero
e Tsys vuote. TotalPower era libero, con stato 448 e 14 attenuazioni a
7 dB. CalibrationTool era in `MNG_OK`, device 0, fuori registrazione.
Il DAO confermava `127.0.0.1:12803`.

## Verifiche ripetibili

Dalla radice del checkout, con ACE e un compilatore C++14 disponibili,
eseguire separatamente le prove seguenti.

```bash
T=Common/Servers/Skarab/test
bash "$T/run-command-channel.sh"
bash "$T/run-sender.sh"
python3 -B "$T/test-phase4.py" -v
python3 -B "$T/check-catalogs.py"
```

Con il checkout del frontend e PyYAML eseguire anche
`python3 -B "$T/check-catalogs.py" --frontend ../discos_backend`.
Dopo aver esaminato un cambio dei YAML, aggiungere `--generate-bands`
per aggiornare la tabella e controllare il diff. Il controllo confronta
i valori nominali anche per i casi che DISCOS rifiuta in fase di setup.

**Esiti locali precedenti alla 4G.** Superati i test C++ di stato, TCP, DIMED e sender,
i cinque test Python, i quattro cataloghi e i 306 confronti nominali.
Il confronto separato con le sezioni generate dal frontend simulato ha
dato zero differenze su 306 e sono passati i sei test ricevitore del frontend.
Il test del sender usa il codice C++ del thread, un socket locale e un
destinatario BulkData simulato. Le prove Python usano record sintetici
per CT e FITS. Le prove ACS con CalibrationTool sono riportate nei test 8C–8I.

## Collaudo mirato su discos-dev

Usare la procedura di isolamento della [fase 3](phase3.md). Verificare
l'assenza di scansioni, i riferimenti del Manager e del DAL, gli endpoint
locali e le connessioni effettive prima di inviare comandi. Usare un log
nuovo per ciascun mock e mantenere separate le istanze.

```bash
python3 -u "$T/phase3-mock.py" SRT --port 18003
```

Per Medicina in istanza 8 usare `Medicina --port 18004` e DIMED simulato
su 127.0.0.1 porta 15003. Il ricevitore simulato della fase 3 deve esporre
anche `getIFOutput(feeds, ifs)`. Per KKC con due ingressi restituire, ad
esempio, `([100.,100.], [2000.,2000.], [0,1], [21964.,21964.])`.
Per CCC e CHC esporre anche `mode`, variare la larghezza fra 800 e 150 MHz
e simulare 400 MHz in NORMAL per verificare il blocco prima dell'invio.
Per XXP invertire le polarizzazioni, mantenendo IF0 e IF1 in ordine.

Per SRT selezionare SKARAB_1, integrazione 40 ms, dispositivo 0 e
CalibrationTool. Dopo `freezeCalibration` e `enableChannels([6,2])`
eseguire `python "$T/check-state-acs.py" 6 2` prima di armare la misura.
Il comando seguente prepara le tre letture successive sul solo mock SRT.

```bash
python3 - <<'PY'
import socket
with socket.create_connection(("127.0.0.1", 18003), timeout=3) as sock:
    with sock.makefile("rb") as stream:
        assert stream.readline().strip() == b"!version,ok,1.6.3"
        sock.sendall(b"?mock-tsys,ok\r\n")
        print(stream.readline().decode().strip())
PY
```

Attendere `!mock-tsys,ok`. Lanciare una singola Tsys tramite lo Scheduler,
senza altre letture TPI intermedie. Confrontare `python "$T/check-phase4.py" tsys`
con la selezione ancora attiva. Annotare K/count per feed e IF.
Riarmare prima di ogni cross scan che misura la Tsys. Le modalità `off`,
`zero` e `on` provocano un errore allo stadio indicato. `flat` simula marca
senza differenza di potenza. Usare solo con ricevitore simulato e verificare
lo spegnimento della marca dopo un errore. Il mock gestisce i comandi
di registrazione e i campioni CT. Non genera file spettrali esterni.

Conservare il tratto di log TCP relativo a un solo cross scan in
`$LOG_SCAN` e il nome del file CT in `$CT_FILE`. Per `$RATIO` usare
il fattore del feed 6 IF0 calcolato nella stessa configurazione.
Per FITS usare il file chiuso del subscan in `$FITS_FILE`. Il secondo
esempio riguarda SKARAB_33, KKG e feed 6 e 2 con 39 ms effettivi in ACS.

```bash
python "$T/check-phase4.py" ct "$LOG_SCAN" "$CT_FILE" 6 0 "$RATIO"
python "$T/check-phase4.py" fits "$FITS_FILE" 742 16 6 2 --stokes --if-range 100 1400 --integration 39
```

Per XXP aggiungere `--xxp` al controllo FITS e a `check-state-acs.py`.
Verificare il ripristino descritto in 4F dopo le prove.

## Obiettivo e perimetro

Rendere verificabile l'associazione fra misura ADC, feed, IF e calibrazione,
dalla selezione dei canali alla temperatura pubblicata. Il punto 04 del
rapporto tecnico del 16 dicembre riguarda multifeed e calibrazione. Le
[fasi 2](phase2.md) e [3](phase3.md) hanno già verificato la selezione
ordinata, le letture complete, la Tsys nominale e il trasporto al Calibration
Tool in simulazione. La fase 4 include il centraggio IF per ricevitore, i cambi
di stato, gli errori e le unità fisiche.

Interventi limitati in `Common/Servers/Skarab`, inclusi i test.
Scheduler, CalibrationTool, FitsZilla, TotalPower, ricevitori, IDL, cataloghi
di produzione e frontend restano invariati. Usarli come riferimento o per
prove di integrazione. Mantenere disabilitate le scritture DIMED in produzione.

## 4A · Fissare il comportamento di riferimento

- Aggiungere al simulatore di test valori distinti per feed, IF e stato della
  marca. Rendere riproducibili TPI OFF, TPI ON, zero convenzionale, RMS e
  campioni di puntamento. Usare fattori diversi da 1 e diversi fra ingressi.
- Separare nelle prove il congelamento della calibrazione ADC
  (`freezeCalibration`) dalla misura di Tsys con la marca del ricevitore.
- Conservare come riferimento il test 25B della fase 3. I 589 campioni
  coincidono con le potenze grezze IF0. Questo verifica trasporto e ordine.
  Il nuovo confronto in kelvin dovrà usare lo stesso ingresso e un fattore noto.
- Definire casi ripetibili con i test C++ e il mock versionati nel componente.
  Evitare dipendenze da script temporanei della macchina di sviluppo.

## 4A.1 · Centraggio IF per ricevitore prima della calibrazione

**Verifica iniziale del 28 dicembre.** Confrontati in locale
`SkarabControl::spectralWindow` e la sezione passata da
`SkarabFrontend.set_configuration` alla scheda simulata. Frequenza iniziale
e frequenza di campionamento coincidono per 34 profili × 9 codici, 306
combinazioni. Passano i sei test frontend sui ricevitori e i controlli dei
quattro cataloghi. Il controllo permanente delle IF è incluso in `check-catalogs.py --frontend`.
I risultati descrivono i sorgenti di riferimento, senza misure all'ADC.

| Stazione e codice frontend | IF utile dopo il filtro (MHz) | Centro DDC (MHz) | Inizio SKARAB_16 (MHz) | Inizio SKARAB_34 (MHz) |
| --- | ---: | ---: | ---: | ---: |
| SRT CCB, CCG, KKG e Medicina KKC | 100–1400 | 750 | 686 | 742 |
| Medicina CCC, CHC, XXP | 100–900 | 500 | 436 | 492 |
| Medicina CCCL, CHCL | 100–250 | 175 | 111 | 167 |

**Due anomalie da coprire.**

- In [RecvBossCore_mc.i](../../ReceiversBoss/src/RecvBossCore_mc.i)
  il setup di CCC e CHC dichiara 100–900 MHz in `NORMAL`. Il successivo
  `setMode("NORMAL")` dichiara 100–500 MHz. Il frontend usa 100–900 MHz
  in entrambi i casi. Con SKARAB_16 la finestra 436–564 MHz viene quindi
  vista da `skyFrequency` per 128 oppure 64 MHz. Riprodurre anche la
  transizione stretto → normale. Verificare in stazione la banda reale
  prima di proporre una correzione separata del Boss. Le bande di
  `setSection` nelle procedure Medicina esaminate riguardano TotalPower.
- Con CCCL e CHCL i profili 5–14 superano i 150 MHz disponibili.
  Per i profili 5–8 il bordo iniziale è negativo. Per esempio SKARAB_5
  occupa da −200 a 550 MHz. [bandLimits](../../../Libraries/IRALibrary/src/IRATools.cpp)
  tratta il segno come indicazione di banda laterale e rifiuta questa
  finestra. Il ramo Medicina di `getCalibrationMark` assegna allora banda
  RF zero. Distinguere il caso di SKARAB_14, 95–255 MHz, che produce
  invece un'intersezione valida di 150 MHz.

**Requisiti e prove del componente SKARAB.**

1. Sostituire centri numerici e liste duplicate in `include/BackendState.h`
   e `src/CommandLine.cpp` con una tabella di limiti IF e filtro per stazione
   generata offline dai file YAML del frontend e versionata con SKARAB.
   Verificarla con `test/check-catalogs.py --frontend`. Nessuna dipendenza
   a runtime dal checkout Python. Derivare il codice da `actualSetup` e
   `mode`, con CCCL e CHCL per `NARROWBANDWIDTH`. Segnalare codici o
   modalità non riconosciuti prima di inviare la configurazione.
2. Mantenere `set-receiver` prima di `set-configuration`. Nei modi decimati
   calcolare il centro dell'intersezione fra IF e filtro, poi sottrarre
   metà banda del profilo per ottenere il bordo iniziale. I profili 1–4
   in bypass conservano 0–1400 MHz e campionamento a 2800 MHz.
   Registrare finestra nominale, banda utile e origine automatica o manuale.
   `get-configuration` espone il nome e `get-ddcoffset` il residuo DDC.
   Nessuno dei due conferma la finestra assoluta. Una futura lettura della
   finestra dal frontend richiederà un'estensione separata del protocollo.
3. Confrontare con `RECEIVERS/Boss.getIFOutput()` sulle IF fisiche valide
   alla configurazione e prima dell'uso dei dati calibrati. Distinguere
   finestra digitale, copertura utile del ricevitore e banda ADC del TPI.
   A parità di codice rilevare anche variazioni di banda. In caso di
   discordanza invalidare la calibrazione e proteggere la registrazione
   da metadati incoerenti. Evitare interrogazioni ACS per campione.
4. Conservare `setSection` come scelta esplicita del bordo IF globale.
   Preservare i parametri invariati e il ritorno al centro automatico con
   `initialize`. Rifiutare prima della programmazione finestre senza
   sovrapposizione o non rappresentabili da DISCOS. Per una copertura
   parziale rappresentabile segnalare la porzione utile, mantenendo banda
   e bin richiesti. Evitare spostamenti o cambi di profilo impliciti.
5. Estendere il mock e le prove ACS con CCC e CHC normale → stretto →
   normale, XXP e KKC, più regressione SRT. Simulare una discordanza
   con i limiti dichiarati, una IF manuale fuori banda e una riconnessione.
   Verificare `frequency`, `getInputs()`, `SECTION TABLE`, `RF INPUTS`
   e banda usata per Tcal. Per XXP verificare anche la sequenza RCP/LCP
   dichiarata dal Boss prima di associare i fattori alle due IF. Lasciare
   invariato il cablaggio DIMED.

## 4B · Mappa multifeed e nodding

File principali `include/BackendState.h`, `src/CommandLine.cpp`,
`src/SkarabImpl.cpp` e relativi header.

- Usare un'unica mappa tra indice logico, coppia fisica (feed, IF) e sezione
  per proprietà ACS, `getInputs()`, attenuazioni, Tsys e header. Distinguere
  l'ordine degli ingressi dall'ordine delle sezioni Stokes.
- Verificare tutte le transizioni della tabella e una sequenza di nodding
  con più subscan e segnali distinguibili. Includere il caso in cui il feed
  centrale compare per secondo. Confrontare anche il flusso di comandi di
  una procedura reale quando disponibile.
- Se un cambio di selezione ha esito incerto, impedire il riuso della
  precedente calibrazione fino al recupero di una mappa certa. Nessuna
  ripetizione automatica di comandi che avviano receiver.
- Il protocollo restituisce vettori senza identificatori. Una riselezione
  esterna con lo stesso numero di valori può essere indistinguibile. Vietare
  nelle prove scritture concorrenti di altri client e documentare il limite.

| Caso | Ordine fisico atteso | Ingressi | Sezioni L/R | Sezioni Stokes |
| --- | --- | ---: | ---: | ---: |
| SRT KKG prima di enable, `7,7` o dopo end-schedule | Feed da 0 a 6, IF0 e IF1 per feed | 14 | 14 | 7 |
| KKG `0,0` o `5,5` | Un feed, IF0 e IF1 | 2 | 2 | 1 |
| KKG `6,2` | 6/0, 6/1, 2/0, 2/1 | 4 | 4 | 2 |
| KKG `2,6` | 2/0, 2/1, 6/0, 6/1 | 4 | 4 | 2 |
| Medicina KKC `0,0` | 0/0, 0/1 | 2 | 2 | 1 |

A SRT provare anche il passaggio a un ricevitore monofeed. Distinguere
gli ingressi configurati dalla selezione accettata e verificare il rifiuto
di feed periferici e di `7,7` quando il ricevitore non è multifeed.

## 4C · Validità delle misure ADC

File principali `src/CommandChannel.cpp`, `src/CommandLine.cpp` e test.

- Conservare i controlli già presenti su lunghezza, finitezza e segno.
  Provare vettori corti, lunghi, troncati, campi vuoti, NaN, infinito,
  valori negativi, rifiuto, timeout e perdita di connessione. Verificare
  che ACS non restituisca misure parziali e che il recupero sia deterministico.
- Il frontend corrente calcola TPI sulla potenza ADC e ignora la finestra
  spettrale. Mantenere `setTsysRange=0,0` per la misura disponibile.
  Verificare le procedure esistenti prima di introdurre un rifiuto
  esplicito delle richieste di sottobanda non supportate.
  Documentare il limite relativo alla banda usata per Tcal.
- Conservare inizialmente la convenzione di `getZero()` con zero per ingresso
  e la sequenza di letture dello Scheduler. Provare l'errore anche nella
  lettura di zero. Non attribuire a questo valore il significato di
  una misura strumentale del fondo.

## 4D · Tsys e fattori di conversione coerenti

File principali `src/CommandLine.cpp`, `src/SkarabImpl.cpp`,
`include/DevIOTsys.h` e test dello stato.

- Sostituire i due aggiornamenti indipendenti di `saveTsys()` con una
  validazione congiunta dei vettori Tsys e rapporto. Applicare insieme i
  risultati in una sola operazione protetta. Separare esplicitamente la
  validità della calibrazione dal valore numerico del fattore.
- Rifiutare vettori di dimensione incoerente e valori non finiti.
  Gestire per ingresso la sentinella dello Scheduler `Tsys=-1, ratio=1`.
  Un fattore pari a 1, da solo, non identifica un errore. Impedire che una
  nuova misura fallita renda utilizzabile un vecchio fattore per errore.
- Rispettare la firma IDL di `setKelvinCountsRatio()`, priva di eccezioni
  applicative dichiarate. Definire la segnalazione compatibile con ACS,
  registrare la causa e bloccare l'uso dei valori invalidi nel punto in cui
  l'interfaccia consente di restituire un errore.
- Invalidare la calibrazione quando cambia la configurazione che la determina.
  Coprire ricevitore, profilo, frequenza, modifica dei livelli TotalPower o
  DIMED, selezione incerta e riconnessione con stato non verificabile.
  Verificare il caso di riordino senza cambio fisico e impedire il riuso
  per indice di un valore riferito a un'altra IF. Per cambi dei livelli,
  invalidare solo gli ingressi interessati quando identificabili.
- A SRT verificare i livelli effettivi prima di usare la calibrazione e
  distinguere il fallback CDB dalla lettura confermata. A Medicina verificare
  l'aggiornamento esterno con il mock della sola scheda 8.

Usare come riferimento indipendente il calcolo dello Scheduler per ingresso
con marca valida e differenza positiva.

```text
K_per_count = Tcal * scaleFactor / (TPI_on - TPI_off)
Tsys_K      = (TPI_off - TP0) * K_per_count
```

Provare anche marca nulla e differenza nulla o negativa. Per il confronto
numerico su dati simulati usare una tolleranza relativa 1e-6.

## 4E · Applicazione della calibrazione al puntamento

File principali `src/SkarabImpl.cpp`, `src/SenderThread.cpp` e relativi header.

- Conservare il flusso a un solo feed. Dare precedenza al feed 0 quando
  presente, altrimenti usare il primo selezionato. Verificare la coerenza
  fra device, sezione ridotta, IF e fattore, in particolare per `6,0`.
  In L/R provare IF0 e IF1. In Stokes mantenere il primo ingresso della
  sezione per il puntamento. Nessuna modifica alle sezioni spettrali.
- Passare al sender una copia coerente dei fattori associati agli ingressi
  del puntamento, senza accessi aggiuntivi al canale comandi per campione.
  Evitare inversioni dei lock fra sender e componente. Applicare la conversione
  una sola volta prima della pubblicazione BulkData.

```text
sample_K = (ADC_power - TP0) * K_per_count
```

- Per il percorso calibrato richiedere fattori validi per le IF pubblicate.
  Se mancano, segnalare l'errore prima di aprire il flusso. Verificare
  preventivamente l'impatto sui comandi manuali che oggi funzionano senza
  Tsys. Lasciare inalterate le unità di `getTpi()` e `getRms()` e il
  percorso FitsZilla `NO_DATA`.
- Verificare il formato al saluto del socket di puntamento. Per il frontend
  moderno richiedere timestamp, IF0 e IF1. Accettare la coppia senza
  timestamp solo per il simulatore legacy 1.2 esplicitamente riconosciuto.
  Una risposta moderna troncata non deve diventare una potenza.
- Confrontare i campioni TCP trasformati con il file CT, tolleranza assoluta
  0,00501 K per le ampiezze simulate. Il recorder usa la precisione
  dello stream C++ e il numero di decimali può variare con il valore.
  Verificare anche la selezione della IF e il conteggio dei campioni
  per asse. La validità fisica dello
  zero, della banda e della scala resta da verificare in stazione.

## 4F · Collaudo e chiusura

1. Eseguire i test C++ con ACE, i controlli dei quattro cataloghi e i test
   del mock. Compilare e installare il solo componente SKARAB su discos-dev.
2. Procedere con prove brevi su SRT simulato e Medicina isolata. Usare
   `SKARAB_1`, `SKARAB_2`, `SKARAB_33` e `SKARAB_34` per L/R e Stokes,
   banda piena e decimata. Ripetere le verifiche di struttura sui 34 profili.
3. Provare Tsys tramite Scheduler con mock differenziati e confrontare ogni
   ingresso con il calcolo indipendente. Simulare un errore TPI prima e
   dopo l'accensione della marca. Verificare in simulazione lo stato finale
   della marca e ripristinarla se necessario. Il test 7G.4 documenta
   l'anomalia dello Scheduler riprodotta durante la lettura ON.
4. Registrare FITS e cross scan. Usare attenuazioni distinte per riconoscere
   permutazioni. Controllare RF INPUTS, sezioni, cadenza, file chiusi e
   assenza di comandi di acquisizione spettrale durante il puntamento.
5. Ripristinare livelli, backend, recorder, CDB e simulatore originale.
   Controllare la chiusura dei thread e allegare risultati e limiti alla
   documentazione prima della revisione per la pubblicazione.

**Criterio di chiusura.** Finestra IF coerente con il profilo e il ricevitore,
nessun vettore parziale restituito come valido,
nessun fattore associato alla IF errata, conversione verificata su dati
noti, nessuna regressione nel FITS o nel ripristino. Registrare a parte
gli esiti che richiedono hardware o modifiche ad altri componenti.

**Lavori successivi.** Riservare alla fase 5 il consolidamento del
Calibration Tool con statistiche di perdita, recupero durante il subscan,
fit su gaussiana nota, verifica del ricevitore BulkData e regressione con
Total Power. Mantenere separate la diagnosi MACI S8 e le prove hardware
su protocollo DIMED, banda ADC effettiva, zero e sincronizzazione fra
spettri e metadati FITS.
