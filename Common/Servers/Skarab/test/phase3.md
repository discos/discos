# SKARAB · Collaudo della fase 3

## Prove locali

Dalla radice del checkout, con ACE e un compilatore C++14 disponibili, eseguire

```bash
bash Common/Servers/Skarab/test/run-command-channel.sh
python3 Common/Servers/Skarab/test/check-catalogs.py
```

Per confrontare i quattro cataloghi anche con il frontend locale aggiungere
`--frontend ../discos_backend` al secondo comando. Le prove C++ usano socket
su loopback. Comprendono le risposte errate, il rifiuto della seconda scrittura,
la mancata conferma e la variazione di un canale da preservare.

## Prove con ACS su una copia di test del CDB

Avviare il simulatore della stazione in un terminale dedicato. Per Medicina usare

```bash
python3 -u Common/Servers/Skarab/test/phase3-mock.py Medicina
```

Per SRT sostituire `Medicina` con `SRT`. Il simulatore espone il frontend
1.6.3 su 127.0.0.1 porta 18003 e, solo per Medicina, DIMED sulla porta 15003.
Simula il canale comandi. Le registrazioni e le scansioni richiedono un
simulatore che gestisca anche le acquisizioni.

**Prima di attivare il componente** usare un CDB isolato e controllare il DAL
con `cdbRead /alma/BACKENDS/Skarab -raw`. Impostare nella copia di test
`IPAddress="127.0.0.1"` e `Port="18003"`. Il CDB Medicina del repository
mantiene l'indirizzo preesistente del frontend, che non è locale.
Per Medicina verificare anche `DMedSimulatorPort="15003"` e
`DMedWriteEnabled="1"`. Un valore diverso da zero per la porta del simulatore
forza DIMED su loopback. Un valore zero seleziona l'indirizzo in
`alma/DataBlock/DMed`. La sola selezione del CDB di test non isola tutti i
dispositivi della stazione.

Controllare la versione con `getCommProtVersion()` e le connessioni TCP
effettive. Usare un ricevitore simulato KKG a SRT o KKC a Medicina.
Tenere aperto il client operatore. Selezionare `chooseBackend=Skarab`.

### Integrazione e frequenza

1. Eseguire `initialize=SKARAB_34` e `integration=40`. La lettura
   `getIntegration` deve restituire 37 ms. Verificare nel log
   `acc_len=9` e `effective_ms=36.864000000`. La durata effettiva si ricava
   dal numero di accumuli, dai bin e dalla banda. La proprietà ACS e
   l'intestazione FITS esprimono millisecondi interi. Lo zero rimane riservato
   all'intestazione del Calibration Tool. Il simulatore 1.2 usa il valore
   richiesto perché non espone il registro.
2. Con KKG o KKC provare `setSection=0,400.125,16,0,LEFT,16,65536`.
   Verificare che ogni sezione abbia la stessa frequenza iniziale e che
   il log riporti il residuo DDC separatamente. La riprogrammazione coinvolge
   tutte le FPGA e richiede una nuova calibrazione. Un cambio di banda o
   di numero di bin richiede un altro profilo tramite `initialize`.
3. Cambiare ricevitore simulato. Verificare che il controllo periodico o la
   preparazione dell'intestazione invalidi la configurazione precedente.
   Dopo la perdita della connessione con una IF personalizzata ripetere
   `initialize` e `setSection`. Il nome del profilo da solo non identifica la IF.

### DIMED simulato a Medicina

La scheda 8 parte da 3, 4.5, 6.5 e 17.5 dB. Con `initialize=SKARAB_1`
leggere la proprietà ACS `attenuation` dopo ogni operazione.

| Comando | L in dB | R in dB |
| --- | ---: | ---: |
| `setAttenuation=0,L,5.5` | 5.5 | 6.5 |
| `setAttenuation=1,31.5` | 5.5 | 31.5 |
| `setAttenuation=0,LR,0,7` | 0 | 7 |
| `setAttenuation=2` | 2 | 2 |
| `setAttenuation=0,LR,3,6.5` | 3 | 6.5 |

Ripetere in Stokes con `SKARAB_2`. Verificare due ingressi e una sezione.
Il metodo ACS `setAttenuation(input, dB)` usa 0 per L e 1 per R.
Il passo è 0,5 dB da 0 a 31,5 inclusi. Provare `0,L,1.2`, `1,R,2` e
`0,LR,2,32`. Nessun comando di scrittura deve raggiungere il simulatore.
Controllare che gli ID 1 e 3 conservino i valori iniziali anche nelle
scritture doppie. I due aggiornamenti sono sequenziali. Un errore può lasciare
un solo canale modificato. Il componente rilegge i quattro livelli, segnala
l'errore e non ripete automaticamente le scritture.

### Verifiche prima dell'uso in stazione

La scrittura in produzione è disabilitata con `DMedWriteEnabled="0"`.
La lettura rimane necessaria per inizializzare SKARAB a Medicina e per
preparare l'intestazione. Prima del rilascio verificare sul dispositivo
il formato TCP ipotizzato per `? 8` (ack seguito da 12 interi, slot e
indirizzo 8, tipo 5, livelli in mezzi dB nei campi 6–9). Confrontare con
`inject_snap dimed=8`. Verificare che `A 8 0 <dB>` e `A 8 2 <dB>`
corrispondano rispettivamente a IF0/L e IF1/R. Evitare scritture concorrenti
da SNAP e dai preset solari. Il mutex del componente serializza solo i propri comandi.

Con un simulatore di acquisizione verificare infine i valori nella tabella
FITS RF INPUTS, la cadenza di DATA TABLE e il flusso di puntamento del
Calibration Tool. A SRT ripetere la verifica Total Power con i feed 6 e 2.

## Esito su discos-dev del 22 dicembre 2026

**Collaudo in simulazione superato.** I test C++ di stato, canale TCP e DIMED
sono passati. I quattro cataloghi di test e produzione corrispondono ai 34
profili del frontend, con 14 ingressi a SRT e 2 a Medicina.

- **SRT, istanza ACS 0.** Con KKG e i feed `[6, 2]`, gli ingressi SKARAB
  da 0 a 3 hanno selezionato i canali Total Power `[12, 13, 4, 5]`.
  Invertendo i feed, le attenuazioni sono rimaste associate alle rispettive
  coppie feed/IF. A fine prova tutti i canali sono tornati a 7 dB.
- **Medicina, istanza ACS 8 isolata.** Con KKC e la scheda 8 simulata,
  le scritture singole e doppie hanno interessato solo gli ID 0 e 2.
  I test hanno verificato anche Stokes, la rilettura dopo una modifica
  esterna e il blocco delle scritture con `DMedWriteEnabled="0"`.
- **Riconnessione.** Dopo la perdita del collegamento, il profilo nominale
  è tornato leggibile alla richiesta successiva. Con IF personalizzata
  il componente ha invalidato la configurazione e richiesto una nuova
  inizializzazione. Un rifiuto esplicito di `get-rms` ha preservato la IF.

### Registrazioni SRT con il simulatore di acquisizione esteso 1.6.3

Per entrambe le acquisizioni FitsZilla su 3c48 la richiesta era di 40 ms.
Le tabelle DATA, ANTENNA TEMP e SERVO avevano lo stesso numero di righe
in ciascun file.

| Profilo | Feed | Sezioni / ingressi | Integrazione simulata | Header FITS | Periodo medio DATA | Righe |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `SKARAB_34` L/R | Tutti | 14 / 14 | 36,864 ms | 37 ms | 37,00009 ms | 261 |
| `SKARAB_33` Stokes | 6, 2 | 2 / 4 | 38,912 ms | 39 ms | 38,99992 ms | 248 |

In Stokes la tabella RF INPUTS riportava i feed `[6, 6, 2, 2]`, le IF
`[0, 1, 0, 1]` e le sezioni `[0, 0, 1, 1]`. La modalità `NO_DATA`
ha permesso di verificare i metadati e la cadenza generata da FitsZilla.
Resta da confrontare questa cadenza con gli spettri delle FPGA reali
su acquisizioni lunghe, tenendo conto dell'arrotondamento ai millisecondi.

Nella cross scan con `SKARAB_1`, feed `[6, 2]` e `device=0`, tutti i 589
campioni del Calibration Tool corrispondevano a IF0 del feed 6 entro 0,00501.
Le due passate hanno registrato 294 e 295 campioni, senza intervalli TCP
superiori a 150 ms.

### Arresto e ripristino

Nel test 26B il monitoraggio si è fermato nello stesso millisecondo di
`SKARAB_CLEANUP_BEGIN`. I log hanno confermato `SKARAB_SENDER_DESTROYED`
dopo 11 ms e `SKARAB_SUPERVISOR_DESTROYED` dopo 82 ms. Il container è
uscito con codice 0 dopo 1,211 s dall'inizio del cleanup.

Nel test 26C il nuovo processo si è collegato al simulatore originale
1.2 su `127.0.0.1:12803`. Il mock sulla porta 18003 era spento. Gavino
era stato riportato su TotalPower e CalibrationTool.
