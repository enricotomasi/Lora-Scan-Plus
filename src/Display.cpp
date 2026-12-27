#include "Display.h"
#include "Version.h"

#include <Wire.h>

void Battery::begin(uint32_t now) {
    pinMode(Board::BatteryEnable, OUTPUT);
    digitalWrite(Board::BatteryEnable, LOW);
    analogReadResolution(12);
    analogSetPinAttenuation(Board::BatteryRead, ADC_2_5db);
    changedAt_ = now;
}

uint16_t Battery::sampleMv() const {
    uint32_t total = 0;
    for (uint8_t i = 0; i < 8; ++i) total += analogReadMilliVolts(Board::BatteryRead);
    return uint16_t(total * Board::BatteryDivider / 8.0f + 0.5f);
}

void Battery::tick(uint32_t now) {
    if (!sampling_) {
        if (now - changedAt_ >= Config::BatteryIntervalMs) {
            digitalWrite(Board::BatteryEnable, level_);
            sampling_ = true;
            changedAt_ = now;
        }
        return;
    }
    if (now - changedAt_ < Config::BatterySettleMs) return;

    uint16_t mv = sampleMv();
    // GPIO37 e attivo basso su V3, alto nel riferimento Heltec V3.2.
    if (identifying_ && level_ == LOW) {
        lowMv_ = mv;
        level_ = HIGH;
        digitalWrite(Board::BatteryEnable, level_);
        changedAt_ = now;
        return;
    }
    if (identifying_) {
        if (lowMv_ > mv) {
            level_ = LOW;
            mv = lowMv_;
        }
        if (mv >= 2500 && mv <= 4600) identifying_ = false;
        else level_ = LOW;  // Riprova alla prossima lettura se manca la batteria.
    }
    digitalWrite(Board::BatteryEnable, level_ == LOW ? HIGH : LOW);
    sampling_ = false;
    changedAt_ = now;
    percent_ = mv < 2500 || mv > 4600 ? -1 : constrain(
        (int(mv) - Config::BatteryEmptyMv) * 100 /
            (Config::BatteryFullMv - Config::BatteryEmptyMv), 0, 100);
}

void Screen::begin() {
    pinMode(Board::Vext, OUTPUT);
    digitalWrite(Board::Vext, LOW);
    delay(25);  // Stabilizzazione Vext prima dell'inizializzazione OLED.
    oled_.setBusClock(400000);
    oled_.setI2CAddress(Board::OledAddress << 1);
    oled_.begin();
    oled_.setFont(u8g2_font_5x7_tf);
    oled_.clearDisplay();
}

void Screen::splash() {
    oled_.clearBuffer();
    const auto centered = [this](uint8_t baseline, const char* text) {
        const int width = oled_.getStrWidth(text);
        oled_.drawStr(width < 128 ? (128 - width) / 2 : 0, baseline, text);
    };
    oled_.setFont(u8g2_font_9x15B_tf);
    centered(22, "LoRaScanPlus");
    oled_.drawHLine(18, 30, 92);
    oled_.setFont(u8g2_font_6x10_tf);
    char version[24];
    snprintf(version, sizeof(version), "v%s", Firmware::Version);
    centered(44, version);
    centered(57, "EU 868 MHz");
    show();
    // Ripristina il font originale per tutti i successivi frame operativi.
    oled_.setFont(u8g2_font_5x7_tf);
}

void Screen::setSleeping(bool sleeping) {
    if (sleeping) {
        oled_.setPowerSave(1);
        return;
    }

    // SSD1306: control byte per comandi, seguito da DISPLAY ON.
    // Verifica l'ACK; il reset hardware e' solo un recupero in caso di errore.
    Wire.beginTransmission(Board::OledAddress);
    Wire.write(uint8_t(0x00));
    Wire.write(uint8_t(0xAF));
    const uint8_t error = Wire.endTransmission();
    if (error) {
        Serial.printf("[OLED] Risveglio I2C fallito (%u). Reinizializzazione.\n", unsigned(error));
        oled_.initDisplay();
        oled_.setPowerSave(0);
    }
    refreshOnWake_ = true;
}

void Screen::startFrame(const char* title, int percent) {
    oled_.clearBuffer();
    line(0, title);
    char battery[8];
    if (percent < 0) strcpy(battery, "--%");
    else snprintf(battery, sizeof(battery), "%d%%", percent);
    oled_.drawStr(128 - oled_.getStrWidth(battery), 8, battery);
}

void Screen::line(uint8_t row, const char* text) {
    oled_.drawStr(0, 8 + row * 9, text);
}

void Screen::spectrum(const int16_t* bins, size_t lastBin) {
    constexpr uint8_t PlotLeft = 17;
    constexpr uint8_t PlotTop = 13;
    constexpr uint8_t PlotBottom = 44;
    for (const uint8_t y : {PlotTop, PlotBottom}) oled_.drawHLine(PlotLeft, y, 111);
    char scale[8];
    snprintf(scale, sizeof(scale), "%d", int(Config::SpectrumMaxDbm));
    oled_.drawStr(0, PlotTop + 6, scale);
    snprintf(scale, sizeof(scale), "%d", int(Config::SpectrumMinDbm));
    oled_.drawStr(0, PlotBottom, scale);
    for (size_t i = 0; i < Config::SpectrumBins; ++i) {
        if (bins[i] < -127) continue;
        const int value = constrain(bins[i], Config::SpectrumMinDbm, Config::SpectrumMaxDbm);
        const int height = 1 + (value - Config::SpectrumMinDbm) * (PlotBottom - PlotTop - 1) /
            (Config::SpectrumMaxDbm - Config::SpectrumMinDbm);
        const int x = PlotLeft + 1 + i * 110 / Config::SpectrumBins;
        oled_.drawBox(x, PlotBottom - height, 3, height);
    }
    char details[30];
    if (lastBin < Config::SpectrumBins) {
        const float frequency = Config::SpectrumStartMHz + (lastBin + 0.5f) * Config::SpectrumBinMHz;
        snprintf(details, sizeof(details), "%.3f MHz  %d dBm", frequency, int(bins[lastBin]));
    } else {
        strcpy(details, "863-870 MHz  dBm");
    }
    line(5, details);
}

void Screen::show() {
    const uint8_t* buffer = oled_.getBufferPtr();
    if (!refreshOnWake_ && memcmp(previous_, buffer, sizeof(previous_)) == 0) return;
    oled_.sendBuffer();
    memcpy(previous_, buffer, sizeof(previous_));
    refreshOnWake_ = false;
}
