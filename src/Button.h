#pragma once

#include "Config.h"

enum class Press { None, Down, Short, Long };

class Button {
public:
    void begin() {
        pinMode(Board::Prg, INPUT_PULLUP);
        raw_ = pressed_ = digitalRead(Board::Prg) == LOW;
        longSent_ = pressed_;  // Ignora un tasto gia premuto all'avvio.
        changedAt_ = pressedAt_ = millis();
    }

    void suppressAction() { longSent_ = true; }
    bool isPressed() const { return pressed_; }

    Press poll(uint32_t now, uint32_t pressDebounceMs) {
        const bool reading = digitalRead(Board::Prg) == LOW;
        if (reading != raw_) {
            raw_ = reading;
            changedAt_ = now;
        }
        const uint32_t debounceMs = raw_ ? pressDebounceMs : Config::DebounceMs;
        if (raw_ != pressed_ && now - changedAt_ >= debounceMs) {
            pressed_ = raw_;
            if (pressed_) {
                pressedAt_ = changedAt_;
                longSent_ = false;
                return Press::Down;
            } else if (!longSent_) {
                return changedAt_ - pressedAt_ >= Config::LongPressMs
                    ? Press::Long : Press::Short;
            }
        }
        if (pressed_ && raw_ && !longSent_ && now - pressedAt_ >= Config::LongPressMs) {
            longSent_ = true;
            return Press::Long;
        }
        return Press::None;
    }

private:
    bool raw_ = false;
    bool pressed_ = false;
    bool longSent_ = false;
    uint32_t changedAt_ = 0;
    uint32_t pressedAt_ = 0;
};
