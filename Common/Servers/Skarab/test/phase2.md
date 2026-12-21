# SKARAB · Prove dello stato e della selezione dei feed

La fase 2 riguarda il componente DISCOS. Riferimento per il protocollo
`discos_backend` alla revisione `6b105d5`. La patch cumulativa comprende anche i cataloghi
SKARAB per SRT e Medicina.

## Controlli

Dalla radice del checkout eseguire `bash Common/Servers/Skarab/test/run-command-channel.sh`.
I test usano C++14, ACE e un socket locale, senza servizi ACS.

Con ACS attivo, mantenere aperto un client operatore durante le prove.
Sul simulatore SRT selezionare SKARAB e inizializzare SKARAB_1 dopo il setup KKG.
In un secondo terminale, con il backend stabile, eseguire

```bash
python Common/Servers/Skarab/test/check-state-acs.py --repeat 3 0 1 2 3 4 5 6
```

Lo script legge proprietà e campioni. Non cambia la configurazione.
Per SRT usare un simulatore con sette FPGA. Prima di `enable`, `get-tpi`
e `get-rms` devono restituire 14 valori ciascuno, anche in Full Stokes.
Una risposta con due soli valori in questa fase viene rifiutata. Per la
selezione è richiesta la calibrazione ADC congelata. I numeri da passare
allo script sono i feed attesi, senza duplicati.

| Condizione | Argomenti dello script | Ordine degli ingressi |
| --- | --- | --- |
| Prima di enable su sette schede | 0 1 2 3 4 5 6 | IF0 e IF1 per ciascun feed |
| enable=6,2 | 6 2 | 6/0, 6/1, 2/0, 2/1 |
| enable=2,6 | 2 6 | 2/0, 2/1, 6/0, 6/1 |
| enable=7,7 | 0 1 2 3 4 5 6 | Tutti, in ordine crescente |
| enable=0,0 | 0 | 0/0, 0/1 |
| Dopo end-schedule confermato | 0 1 2 3 4 5 6 | Tutti, in ordine crescente |

Per verificare fisicamente l'associazione dei valori serve un segnale
distinguibile per feed e IF. Il protocollo trasporta vettori senza identificatori.
La verifica di configurazione confronta il nome e lo stato del frontend.
Una riselezione esterna degli stessi feed in ordine diverso a parità di lunghezza
non è individuabile dal solo vettore. Evitare più client che cambiano selezione.
Durante un cross scan con CalibrationTool verificare nel log
`SKARAB_POINTING_FEED feed=0` e sul canale TCP `?get-calibration-data,0`.
Se la selezione esclude il feed 0 viene usato il primo feed selezionato.
La riduzione a un feed riguarda solo il flusso di calibrazione.

## Stato atteso

Con clock sincronizzato e nessun errore, lo stato vale 0 a riposo, 2 con i soli
receiver attivi, 6 dopo la preparazione o sospensione e 10 durante il campionamento.
La chiusura del trasferimento lascia 2 se i receiver sono ancora attivi.
Il bit 0 segnala il clock fuori tolleranza, il bit 4 il canale comandi e il bit 5
l'errore del frontend. Controllare anche la completion ACS in caso di disconnessione.

Ripetere le letture durante una fase stabile della registrazione e oltre un ciclo
di supervisione (90 s nei CDB esaminati). Il controllo periodico usa il timestamp
di status e verifica get-configuration quando inizializzato. Il limite di un secondo
si applica separatamente a connessione, saluto e singoli scambi del supervisore.
Dopo una riconnessione con nome diverso o configurazione non valida le letture
devono fallire fino alla nuova inizializzazione. Verificare che un cambio di feed
dall'esito incerto blocchi l'uso delle misure fino al successivo enable riuscito
o alla chiusura confermata della sessione.

## Cataloghi SKARAB

Dalla radice di DISCOS controllare gli XML con Python 3. Il secondo comando
richiede il checkout del frontend e PyYAML e confronta i profili risolti dai
file di stazione, inclusi eventuali override.

```bash
python3 Common/Servers/Skarab/test/check-catalogs.py
python3 -B Common/Servers/Skarab/test/check-catalogs.py --frontend ../discos_backend
```

I quattro cataloghi espongono SKARAB_1 … SKARAB_34. Sia in test sia in
produzione SRT usa sette coppie di ingressi e Medicina una. Il campo XML
`sections` conta gli ingressi fisici, 14 a SRT e 2 a Medicina. Ogni coppia
produce due sezioni L/R oppure una sezione Full Stokes con due ingressi.

Il default XML SKARAB_2 conserva banda, bin e prodotti del vecchio SKARAB_1S.
Controllare le procedure esterne prima di usare i nuovi cataloghi. I nomi con
suffisso S sono stati rimossi e a SRT alcuni identificatori numerici hanno
cambiato significato. Per esempio il precedente SKARAB_2 da 187,5 MHz con
32768 bin L/R non ha un equivalente esatto. SKARAB_12 usa 65536 bin.

Dopo il caricamento verificare nel DAL il contenuto di `/alma/DataBlock/Skarab`
e l'indirizzo di `/alma/BACKENDS/Skarab`. Sul simulatore SRT con KKG,
controllare i seguenti valori delle proprietà ACS dopo ciascun initialize
e prima di enable, per i modi supportati dal simulatore.

| Modo | Sezioni | Prodotti | Frequenza iniziale IF (MHz) | Banda (MHz) | Sample rate (MHz) | Bin |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| SKARAB_1 | 14 | L/R | 0 | 1400 | 2800 | 2048 |
| SKARAB_2 | 7 | Full Stokes | 0 | 1400 | 2800 | 2048 |
| SKARAB_13 | 7 | Full Stokes | 670 | 160 | 160 | 32768 |
| SKARAB_29 | 7 | Full Stokes | 738,28125 | 23,4375 | 23,4375 | 32768 |
| SKARAB_30 | 14 | L/R | 738,28125 | 23,4375 | 23,4375 | 65536 |

Per i modi decimati, `spectralWindow` usa il centro della IF utile dopo il
filtro di ingresso del frontend. Il centro vale 750 MHz per KKG, CCB, CCG
e KKC, 500 MHz per CCC, CHC e XXP, 175 MHz per CCCL e CHCL. Se cambiano
i limiti IF o il filtro nelle configurazioni di stazione, aggiornare anche
questi valori nel componente. Quando la banda supera la IF utile, il
frontend mantiene la finestra centrata anche con inizio negativo. Prima
di osservare verificare che la banda sia adatta al ricevitore.

## Verifiche integrate su SRT simulato con KKG

Prima delle prove registrare la mappa di `TotalPower.getInputs()` e le
attenuazioni di tutti i canali. Ripristinare e rileggere i livelli originali
anche in caso di errore. Verificare che una nuova inizializzazione SKARAB
rilegga i livelli. Il log `SKARAB_ATTENUATION_CDB_FALLBACK` segnala che
alcuni valori provengono dal CDB.

1. Con SKARAB_2 e i feed 6,2 assegnare agli ingressi logici 0…3 i valori
   1,75, 2, 3 e 4 dB. Il protocollo TotalPower tronca al dB intero.
   Per la mappa KKG standard i canali 12,13,4,5 devono riportare
   1,2,3,4 dB. Invertendo i feed la proprietà ACS deve mostrare 3,4,1,2.
   Un indice fuori selezione deve essere rifiutato.
2. Registrare 10 s con FitsZilla a 40 ms per integrazione, prima con tutti
   i feed e poi con 6,2. Usare attenuazioni diverse sulle due IF. Verificare
   7 e 2 sezioni Stokes, rispettivamente 14 e 4 righe in RF INPUTS, con
   IF0 e IF1 consecutive per sezione e attenuazioni uguali ai valori ACS.
   In modalità NO_DATA la DATA TABLE contiene solo dati ausiliari.
   Dopo l'invio dell'header una modifica dell'attenuazione deve fallire
   con BackendBusy (2005, 5).
3. Simulare un aumento di 50 conteggi con la marca accesa e zero nullo.
   Verificare per ognuno dei quattro ingressi che la temperatura di sistema
   sia pari a `TPI * Tcal * scaleFactor / 50`.
4. Con SKARAB_1, feed 6,2 e device 0, eseguire un cross scan di 30 s
   per asse su una sorgente in tracking. Verificare che tutte le richieste
   di calibrazione usino il feed 6 e confrontare ciascun campione IF0
   con il file del Calibration Tool tenendo conto dell'arrotondamento
   a due decimali. Per misurare la cadenza usare i timestamp TCP oppure
   il prefisso temporale FIVPT con i centesimi di secondo.
