# LoRaScanPlus

**A pocket-sized LoRa radio explorer for the Heltec WiFi LoRa 32 V3.**

<p align="center">
  <img src="docs/lorascanplus-prototype.jpg" width="720" alt="LoRaScanPlus prototype running AUTO scan on a Heltec WiFi LoRa 32 V3">
</p>

*LoRaScanPlus in action / LoRaScanPlus in funzione.*

[English](#english) · [Italiano](#italiano)

## English

LoRaScanPlus is an experimental firmware project for exploring radio activity in the European 868 MHz band using an ESP32-S3 board with an SX1262 radio. The idea is simple: take the board with you, observe radio activity, collect your own or authorized test packets, and export the results for analysis on a computer. No phone, router or Internet connection is needed while scanning.

**Status:** v0.2.1, experimental firmware. The prototype has been built and tested on the Heltec board; field validation is ongoing. The installed firmware version appears on the OLED at every power-on or reset.

### Hardware and tools

- Heltec WiFi LoRa 32 V3 (ESP32-S3, SX1262, 128 × 64 OLED display), EU 868 MHz variant
- USB cable and, optionally, a suitable battery
- PlatformIO with the Arduino framework
- RadioLib and a compatible OLED display library

No additional hardware is required for the planned firmware.

### Features

- **Passive LoRa receiver:** configurable radio profiles, including common European Meshtastic MediumFast and LongFast settings.
- **Scan and lock:** cycle through profiles and remain on the first one where a valid packet is received.
- **Intelligent AUTO:** continuously explore profiles, stay longer where traffic is detected and periodically check the others.
- **Radio activity monitor:** an OLED bar graph of sequential RSSI measurements across 863–870 MHz.
- **On-device status:** current profile, frequency, packet count, last RSSI and SNR, listening time (e.g. `42s`, `5m 12s`, `2h 15m`, `3g 4h`; `g` = days), storage and battery percentage.
- **Persistent captures:** CSV files stored in internal flash using LittleFS, with approximately 1 MB targeted for acquisition data.
- **Offline export:** a temporary local Wi-Fi access point and a simple web page for downloading or explicitly clearing saved captures.

### Controls

The **PRG** button is used for all navigation. **RST** is reserved for hardware reset.

| Screen | Short press | Long press (~700 ms) |
| --- | --- | --- |
| Manual profile | Next profile | Start or resume scan-and-lock |
| AUTO | Next screen | Start / stop automatic scanning |
| Radio activity | Next screen | Start / stop RSSI monitor |
| Export | Next screen | Enable / disable local Wi-Fi |

Screen order: manual profiles → AUTO → radio activity → export → first profile. Leaving a screen stops its active function. AUTO, radio activity and export wait for a long press before starting. Session counters reset on a new manual scan or manual profile change; existing recordings remain saved.

### How AUTO works

The initial scan parameters are:

| Parameter | Default target |
| --- | --- |
| Minimum listening time per profile | 15 seconds |
| Inactivity timeout after a valid packet | 60 seconds |
| Maximum continuous dwell on one profile | 180 seconds |

The firmware can adapt its listening schedule to previous activity, while ensuring every profile remains eligible for scanning. The AUTO packet counter spans profile changes. These timing parameters can be refined during field tests.

### Export captures

1. Navigate to **Esportazione** and hold PRG to enable the temporary Wi-Fi network.
2. Connect your computer or phone to:
   - **SSID:** `LoRaScanPlus`
   - **Password:** The password configured for the device's access point.
3. Open [http://192.168.4.1](http://192.168.4.1) in a browser. The board provides local IP addresses via DHCP.
4. Choose **Scarica CSV** to download the captures.
5. After checking the file, use **Cancella acquisizioni** if you want to free the capture storage. Confirm explicitly before erasing.
6. Hold PRG again or leave the export screen to switch Wi-Fi off.

The CSV is intended to include session ID, elapsed time since boot, radio profile and parameters, RSSI (dBm), SNR (dB), packet length and the exact received payload as hexadecimal for authorized captures. Relative timestamps are not absolute dates. When storage is full, the firmware should continue monitoring but stop storing new records without overwriting existing ones.

### RX diagnostics

The CSV now records the RX result, interrupt flags, SPI return codes, buffer length and offset, and the result of a single retry when the first buffer read fails or returns zero. An unattempted or unsuccessful measurement is left blank. A zero-length, recovered-length or errored RX event is saved as suspicious, but does not stop scanning or cause AUTO to favour that profile. On the OLED, **Ril** is the number of detected events, **Dub** the suspicious subset and **Salvati** the number of rows saved. No application payload is read or saved unless the existing authorized-test configuration permits it. An old CSV remains downloadable; explicitly clear it after exporting to start recording with the new header.

### Build and upload

Open the project folder in PlatformIO. Check the board/environment in `platformio.ini`, connect the Heltec by USB, and use **Build** followed by **Upload**. With the PlatformIO CLI installed:

```bash
pio run
pio run -t upload
```

If multiple environments are defined, select the appropriate Heltec V3 environment. These commands are provided for manual testing; field validation is ongoing.

### Scope and limitations

LoRaScanPlus is a receiver, not a Meshtastic or MeshCore node. It does not transmit LoRa packets or decode application protocols. The SX1262 listens to one radio configuration at a time, so scanning can miss packets. The RSSI bar graph is a simple activity indicator, not an SDR or a calibrated spectrum analyzer.

Use packet recording only with your own networks or authorized tests; for other radio signals, limit observation to aggregate activity. Encrypted payloads remain encrypted. The planned Wireshark/PCAPNG conversion will run on a computer, keeping the firmware lightweight.

## Italiano

**Una piccola radiolina da esplorazione LoRa, da portare in tasca.**

LoRaScanPlus è un firmware sperimentale per Heltec WiFi LoRa 32 V3. Nasce per capire cosa succede nella banda europea degli 868 MHz, confrontare i profili radio e analizzare sul PC i pacchetti delle proprie reti o di prove autorizzate, senza aggiungere hardware e senza usare Internet durante le acquisizioni.

**Stato:** versione 0.2.1, firmware sperimentale. Il prototipo è stato compilato e provato sulla scheda Heltec; le prove sul campo continuano. La versione installata appare sul display a ogni accensione o riavvio.

### Hardware

- Heltec WiFi LoRa 32 V3, ESP32-S3, SX1262, OLED 128 × 64, variante EU 868 MHz.
- Cavo USB e batteria compatibile facoltativa.
- PlatformIO, framework Arduino, RadioLib e libreria del display.

### Funzionalità previste

- Ricezione LoRa passiva con profili configurabili, tra cui Meshtastic MediumFast e LongFast.
- Scansione con aggancio automatico al primo profilo sul quale viene ricevuto un pacchetto valido.
- Modalità **AUTO** continua: ascolto minimo 15 secondi, cambio dopo 60 secondi di inattività e permanenza massima 180 secondi, con adattamento in base al traffico osservato.
- Monitor di attività radio con barrette RSSI nella banda 863–870 MHz.
- Display con frequenza, profilo, pacchetti, RSSI, SNR, stato memoria, tempo di ascolto con unità automatiche (es. `42s`, `5m 12s`, `2h 15m`, `3g 4h`) e percentuale batteria.
- Acquisizioni persistenti in formato CSV su LittleFS (circa 1 MB previsto).
- Esportazione tramite Wi-Fi locale, senza router, e cancellazione con conferma esplicita.

### Come si usa

Un solo tasto: **PRG**. Il tasto **RST** rimane dedicato al riavvio.

| Schermata | Pressione breve | Pressione lunga (~700 ms) |
| --- | --- | --- |
| Profilo manuale | Profilo successivo | Avvia o riprende scansione con aggancio |
| AUTO | Schermata successiva | Avvia / ferma AUTO |
| Analizzatore | Schermata successiva | Avvia / ferma monitor RSSI |
| Esportazione | Schermata successiva | Accende / spegne Wi-Fi |

Ciclo: profili manuali → AUTO → Analizzatore → Esportazione → primo profilo. Le funzioni avanzate iniziano soltanto con una pressione lunga. Il cambio di schermata arresta la funzione precedente. I contatori di sessione non cancellano i dati già salvati.

### Scaricare i dati

Apri **Esportazione**, tieni premuto PRG e collegati alla rete Wi-Fi `LoRaScanPlus` utilizzando la password configurata per l'access point del dispositivo. Apri [192.168.4.1](http://192.168.4.1) nel browser e scegli **Scarica CSV**. La scheda assegna l'indirizzo IP automaticamente tramite DHCP.

Il CSV prevede parametri radio, potenza del segnale, rapporto segnale/rumore, lunghezza e payload esadecimale dei pacchetti autorizzati, oltre all'identificativo della sessione e al tempo relativo dall'avvio. I dati restano memorizzati dopo il riavvio; a memoria piena non vengono sovrascritti. **Cancella acquisizioni** permette di liberare lo spazio dopo aver scaricato i dati, con conferma. Il Wi-Fi viene spento quando si esce dalla modalità.

### Diagnostica RX

Il CSV registra ora esito, flag IRQ, codici di ritorno SPI, lunghezza e puntatore del buffer, oltre all'esito di un solo nuovo tentativo in caso di errore o lunghezza zero. Le misure non eseguite o fallite rimangono vuote. Gli eventi con lunghezza zero, recuperata o con errori vengono salvati come dubbi, senza bloccare la scansione o alterare le priorità della modalità AUTO. Sul display **Ril** indica tutti gli eventi rilevati, **Dub** quelli dubbi e **Salvati** le righe salvate. Il payload resta vuoto al di fuori delle prove autorizzate. Un CSV precedente resta scaricabile; dopo l'esportazione cancellalo esplicitamente per iniziare le acquisizioni con la nuova intestazione.

### Compilazione e caricamento

Apri il progetto in PlatformIO, verifica l'ambiente Heltec V3 in `platformio.ini`, collega la scheda via USB e seleziona **Build**, poi **Upload**. I comandi equivalenti da terminale sono riportati nella sezione inglese.

### Cosa non è

Non è un vero analizzatore di spettro SDR né un nodo Meshtastic. Una sola configurazione radio può essere ascoltata alla volta: durante la scansione qualche pacchetto può sfuggire. Il grafico RSSI indica energia radio, non necessariamente trasmissioni LoRa. Il firmware non trasmette pacchetti LoRa e non decodifica i protocolli applicativi. Le catture sono riservate alle proprie reti e alle prove autorizzate; per gli altri segnali si osserva solo l'attività aggregata.

La conversione CSV → PCAPNG per Wireshark sarà una fase successiva, su PC: niente elaborazioni inutili sull'ESP32.

---

**LoRaScanPlus · A small radio laboratory in your pocket.**

