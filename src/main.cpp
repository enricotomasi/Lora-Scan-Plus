#include <esp_system.h>
#include <esp_timer.h>

#include "Button.h"
#include "Display.h"
#include "ElapsedTime.h"
#include "Version.h"
#include "Export.h"
#include "Profiles.h"
#include "Radio.h"
#include "Storage.h"

namespace {
enum class Page { Profiles, Auto, Spectrum, Export };
enum class Manual { Listening, Scanning, Locked };

constexpr int16_t NoRssi = -128;
constexpr uint32_t RadioRetryMs = 1000;

Button button;
Battery battery;
Screen screen;
Receiver receiver;
CaptureLog logFile;
ExportServer web;

Page page = Page::Profiles;
Manual manual = Manual::Listening;
bool autoRunning = false;
bool spectrumRunning = false;
bool visitHasPackets = false;
size_t profileIndex = 0;
uint8_t activityScore[ProfileCount]{};
uint32_t visitAt = 0;
uint32_t lastPacketAt = 0;
uint32_t lastDetectionAt = 0;
uint32_t explorationMs = 0;
uint32_t radioAttemptAt = 0;

uint32_t bootId = 0;
uint32_t sessionId = 0;
uint32_t packets = 0;
uint32_t suspicious = 0;
uint32_t savedInSession = 0;
int64_t sessionStartedUs = 0;
float lastRssi = 0;
float lastSnr = 0;
uint32_t renderedAt = 0;
uint32_t lastPressAt = 0;
bool oledSleeping = false;
bool scanNoticeVisible = false;
uint32_t scanNoticeAt = 0;
uint32_t packetLedAt = 0;
bool packetLedOn = false;

int16_t spectrumBins[Config::SpectrumBins];
size_t currentBin = 0;
size_t lastBin = Config::SpectrumBins;
uint32_t binAt = 0;
uint32_t sampledAt = 0;
int16_t binPeak = NoRssi;

void startSession() {
    ++sessionId;
    packets = 0;
    suspicious = 0;
    savedInSession = 0;
    sessionStartedUs = esp_timer_get_time();
}

void tuneProfile(size_t index) {
    profileIndex = index;
    visitHasPackets = false;
    explorationMs = Config::AutoMinimumMs + activityScore[index] * Config::AutoBonusStepMs;
    receiver.listen(Profiles[index]);
    radioAttemptAt = visitAt = millis();
}

void nextProfile() {
    tuneProfile((profileIndex + 1) % ProfileCount);
}

void tuneBin() {
    const float frequency = Config::SpectrumStartMHz +
        (currentBin + 0.5f) * Config::SpectrumBinMHz;
    receiver.listenForRssi(frequency);
    radioAttemptAt = binAt = sampledAt = millis();
    binPeak = NoRssi;
}

void nextPage() {
    switch (page) {
    case Page::Profiles:
        if (profileIndex + 1 < ProfileCount) {
            nextProfile();
            startSession();
        } else {
            receiver.stop();
            page = Page::Auto;
        }
        break;
    case Page::Auto:
        page = Page::Spectrum;
        break;
    case Page::Spectrum:
        spectrumRunning = false;
        receiver.stop();
        page = Page::Export;
        break;
    case Page::Export:
        web.stop();
        page = Page::Profiles;
        manual = Manual::Listening;
        tuneProfile(0);
        startSession();
        break;
    }
}

void toggle() {
    switch (page) {
    case Page::Profiles: {
        if (manual == Manual::Scanning || (manual == Manual::Locked && scanNoticeVisible)) {
            manual = Manual::Listening;
        } else {
            const bool resume = manual == Manual::Locked;
            manual = Manual::Scanning;
            if (resume) nextProfile();
            else tuneProfile(profileIndex);
            startSession();
        }
        break;
    }
    case Page::Auto:
        autoRunning = !autoRunning;
        if (autoRunning) {
            tuneProfile(0);
            startSession();
        } else {
            receiver.stop();
        }
        break;
    case Page::Spectrum:
        spectrumRunning = !spectrumRunning;
        if (spectrumRunning) {
            for (auto& bin : spectrumBins) bin = NoRssi;
            currentBin = 0;
            lastBin = Config::SpectrumBins;
            tuneBin();
        } else {
            receiver.stop();
        }
        break;
    case Page::Export:
        if (web.ownsStorage()) web.stop();
        else {
            web.start();
        }
        break;
    }
}

void pollPackets(uint32_t now) {
    const RadioProfile& profile = Profiles[profileIndex];
    if (receiver.error() && now - radioAttemptAt >= RadioRetryMs) {
        receiver.listen(profile);
        radioAttemptAt = millis();
        return;
    }

    ReceivedPacket packet;
    const bool maySave = !web.ownsStorage() && logFile.state() == StorageState::Ready;
    if (receiver.poll(profile, packet, maySave)) {
        ++packets;
        if (!packetLedOn) digitalWrite(Board::PacketLed, HIGH);
        packetLedOn = true;
        packetLedAt = now;
        lastDetectionAt = now;
        if (packet.valid()) {
            lastPacketAt = now;
            visitHasPackets = true;
            if (page == Page::Profiles && manual == Manual::Scanning) manual = Manual::Locked;
        } else {
            ++suspicious;
        }
        lastRssi = packet.rssi;
        lastSnr = packet.snr;
        if (oledSleeping) {
            screen.setSleeping(false);
            oledSleeping = false;
            renderedAt = now - Config::DisplayFrameMs;
        }
        if (maySave && logFile.append(esp_timer_get_time() / 1000ULL, bootId, sessionId, profile, packet)) {
            ++savedInSession;
        }
    }

    const uint32_t elapsed = now - visitAt;
    if (page == Page::Profiles && manual == Manual::Scanning && elapsed >= Config::ScanDwellMs) {
        nextProfile();
        return;
    }
    if (!autoRunning) return;

    const bool silent = visitHasPackets
        ? elapsed >= Config::AutoMinimumMs && now - lastPacketAt >= Config::AutoSilenceMs
        : elapsed >= explorationMs;
    if (silent || elapsed >= Config::AutoMaximumMs) {
        uint8_t& score = activityScore[profileIndex];
        if (visitHasPackets && score < Config::AutoMaxScore) ++score;
        if (!visitHasPackets && score > 0) --score;
        nextProfile();
    }
}

void pollSpectrum(uint32_t now) {
    if (receiver.error()) {
        if (now - radioAttemptAt >= RadioRetryMs) tuneBin();
        return;
    }
    if (now - binAt >= Config::SpectrumSettleMs && now - sampledAt >= Config::SpectrumSampleMs) {
        sampledAt = now;
        const float rssi = receiver.instantaneousRssi();
        if (rssi < 0 && rssi >= -127.5f) {
            const int16_t sample = max(-127L, lroundf(rssi));
            if (sample > binPeak) binPeak = sample;
        }
    }
    if (now - binAt >= Config::SpectrumDwellMs) {
        spectrumBins[currentBin] = binPeak;
        if (binPeak != NoRssi) lastBin = currentBin;
        else if (lastBin == currentBin) lastBin = Config::SpectrumBins;
        currentBin = (currentBin + 1) % Config::SpectrumBins;
        tuneBin();
    }
}

const char* memoryStatus() {
    if (web.ownsStorage()) return "ARCH. ATTESA";
    if (logFile.state() == StorageState::Full) return "MEM PIENA";
    if (logFile.state() == StorageState::Error) return "ERR MEMORIA";
    return "CSV PRONTO";
}

void drawReceiver() {
    const RadioProfile& profile = Profiles[profileIndex];
    const char* title = "ASCOLTO";
    const char* hint = "Tieni premuto: scansiona";
    if (page == Page::Auto) {
        title = visitHasPackets ? "AUTO CATTURA" : "AUTO SCANSIONE";
        hint = "Tieni premuto: stop";
    } else if (manual == Manual::Scanning) {
        title = "SCANSIONE";
        hint = "Tieni premuto: stop";
    } else if (manual == Manual::Locked) {
        title = "AGGANCIO";
        hint = "Tieni premuto: riprendi";
    }
    screen.startFrame(title, battery.percent());
    char line[32];
    const char* name = strncmp(profile.name, "Mesh ", 5) == 0 ? profile.name + 5 : profile.name;
    snprintf(line, sizeof(line), "%.14s %.3fMHz", name, profile.frequencyMHz);
    screen.line(1, line);
    snprintf(line, sizeof(line), "Ril:%lu Dub:%lu", static_cast<unsigned long>(packets),
             static_cast<unsigned long>(suspicious));
    screen.line(2, line);
    snprintf(line, sizeof(line), "Salvati: %lu", static_cast<unsigned long>(savedInSession));
    screen.line(3, line);
    if (receiver.error()) {
        snprintf(line, sizeof(line), "Errore radio %d", int(receiver.error()));
    } else if (packets && std::isfinite(lastRssi) && std::isfinite(lastSnr)) {
        snprintf(line, sizeof(line), "%.1f dBm  SNR %.1f dB", lastRssi, lastSnr);
    } else {
        strcpy(line, "RSSI --   SNR --");
    }
    screen.line(4, line);
    char elapsed[16];
    formatElapsedTime(elapsed, sizeof(elapsed), (esp_timer_get_time() - sessionStartedUs) / 1000000ULL);
    snprintf(line, sizeof(line), "%s  %s", elapsed, memoryStatus());
    screen.line(5, line);
    screen.line(6, hint);
}

void draw() {
    if (scanNoticeVisible) {
        screen.startFrame(manual == Manual::Locked && page == Page::Profiles
                          ? "CATTURA IN CORSO" : "SCANSIONE IN CORSO", battery.percent());
        screen.line(2, "Tieni premuto PRG");
        screen.line(3, "per interrompere");
        screen.show();
        return;
    }

    switch (page) {
    case Page::Profiles:
        drawReceiver();
        break;
    case Page::Auto:
        if (autoRunning) drawReceiver();
        else {
            screen.startFrame("AUTO", battery.percent());
            screen.line(2, "Acquisizione in attesa");
            screen.line(5, memoryStatus());
            screen.line(6, "Tieni premuto: avvia");
        }
        break;
    case Page::Spectrum:
        screen.startFrame("ANALIZZATORE", battery.percent());
        if (spectrumRunning) {
            screen.spectrum(spectrumBins, lastBin);
            if (receiver.error()) screen.line(6, "Errore radio / ritento");
            else screen.line(6, "Tieni premuto: stop");
        } else {
            screen.line(2, "RSSI 863-870 MHz");
            screen.line(6, "Tieni premuto: avvia");
        }
        break;
    case Page::Export:
        screen.startFrame("ESPORTAZIONE", battery.percent());
        switch (web.state()) {
        case ExportState::On:
            screen.line(2, Config::ApSsid);
            screen.line(3, Config::ApPassword);
            screen.line(4, "http://192.168.4.1");
            screen.line(6, "Tieni premuto: stop");
            break;
        case ExportState::Starting:
            screen.line(2, "Avvio Wi-Fi");
            screen.line(6, "Tieni premuto: stop");
            break;
        case ExportState::Stopping:
            screen.line(2, "Spegnimento Wi-Fi");
            break;
        case ExportState::Error:
            screen.line(2, "Errore avvio Wi-Fi");
            screen.line(6, "Tieni premuto: ritenta");
            break;
        case ExportState::Off:
            screen.line(2, "Wi-Fi spento");
            screen.line(6, "Tieni premuto: avvia");
            break;
        }
        break;
    }
    screen.show();
}
}

void setup() {
    Serial.begin(115200);
    Serial.printf("LoRaScanPlus v%s\n", Firmware::Version);
    button.begin();
    pinMode(Board::PacketLed, OUTPUT);
    digitalWrite(Board::PacketLed, LOW);
    screen.begin();
    screen.splash();
    const uint32_t splashStartedAt = millis();
    battery.begin(splashStartedAt);
    logFile.begin();
    web.begin(logFile);
    // Nessuno stack Bluetooth viene inizializzato.
    bootId = esp_random();
    // La splash copre almeno 1,8 s dell'avvio, incluse le inizializzazioni.
    // Avvia la ricezione soltanto dopo, cosi' nessun packet event resta in attesa.
    const uint32_t splashElapsed = millis() - splashStartedAt;
    if (splashElapsed < Firmware::SplashMs) delay(Firmware::SplashMs - splashElapsed);
    tuneProfile(0);
    startSession();
    lastPressAt = renderedAt = millis();
    draw();
}

void loop() {
    const uint32_t buttonNow = millis();
    const Press press = button.poll(buttonNow,
        oledSleeping ? Config::WakeDebounceMs : Config::DebounceMs);
    if (press == Press::Down) {
        lastPressAt = buttonNow;
        if (oledSleeping) {
            button.suppressAction();
            screen.setSleeping(false);
            oledSleeping = false;
            renderedAt = millis();
            draw();
            Serial.printf("[OLED] PRG: schermo riattivato, frame inviato in %lu ms.\n",
                          static_cast<unsigned long>(millis() - buttonNow));
        }
    }
    if (press == Press::Short) {
        const bool scanning = autoRunning || (page == Page::Profiles && manual != Manual::Listening);
        if (scanning) {
            scanNoticeVisible = true;
            scanNoticeAt = buttonNow;
        } else {
            nextPage();
        }
    }
    if (press == Press::Long) {
        toggle();
        scanNoticeVisible = false;
    }

    const uint32_t now = millis();
    if (scanNoticeVisible && !button.isPressed() && now - scanNoticeAt >= Config::ScanNoticeMs) {
        scanNoticeVisible = false;
    }
    if (packetLedOn && now - packetLedAt >= Config::PacketLedMs) {
        digitalWrite(Board::PacketLed, LOW);
        packetLedOn = false;
    }
    if (page == Page::Profiles || autoRunning) pollPackets(now);
    if (spectrumRunning) pollSpectrum(now);
    battery.tick(now);

    const bool packetAwake = packets && now - lastDetectionAt < Config::PacketWakeMs;
    if (!oledSleeping && !packetAwake && Config::OledTimeoutMs &&
        now - lastPressAt >= Config::OledTimeoutMs) {
        screen.setSleeping(true);
        oledSleeping = true;
        Serial.println("[OLED] Display spento per inattivita'.");
    }
    if (!oledSleeping && (press == Press::Short || press == Press::Long ||
                          now - renderedAt >= Config::DisplayFrameMs)) {
        renderedAt = now;
        draw();
    }
    delay(1);
}
