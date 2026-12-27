#pragma once

#include <U8g2lib.h>
#include "Config.h"

class Battery {
public:
    void begin(uint32_t now);
    void tick(uint32_t now);
    int percent() const { return percent_; }

private:
    uint16_t sampleMv() const;
    uint8_t level_ = LOW;
    uint16_t lowMv_ = 0;
    uint32_t changedAt_ = 0;
    bool identifying_ = true;
    bool sampling_ = true;
    int percent_ = -1;
};

class Screen {
public:
    void begin();
    void splash();
    void setSleeping(bool sleeping);
    void startFrame(const char* title, int percent);
    void line(uint8_t row, const char* text);
    void spectrum(const int16_t* bins, size_t lastBin);
    void show();

private:
    U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled_{U8G2_R0, Board::OledReset,
                                             Board::OledScl, Board::OledSda};
    uint8_t previous_[1024]{};
    bool refreshOnWake_ = false;
};
