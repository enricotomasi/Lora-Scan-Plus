#pragma once

#include <stdint.h>
#include <stdio.h>

// Mostra solo le due unita' piu' significative nel poco spazio dell'OLED.
inline void formatElapsedTime(char* out, size_t size, uint64_t seconds) {
    constexpr uint64_t Minute = 60;
    constexpr uint64_t Hour = 60 * Minute;
    constexpr uint64_t Day = 24 * Hour;
    if (seconds < Minute) {
        snprintf(out, size, "%us", static_cast<unsigned>(seconds));
    } else if (seconds < Hour) {
        snprintf(out, size, "%um %us", static_cast<unsigned>(seconds / Minute),
                 static_cast<unsigned>(seconds % Minute));
    } else if (seconds < Day) {
        snprintf(out, size, "%uh %um", static_cast<unsigned>(seconds / Hour),
                 static_cast<unsigned>((seconds % Hour) / Minute));
    } else {
        snprintf(out, size, "%llug %uh", static_cast<unsigned long long>(seconds / Day),
                 static_cast<unsigned>((seconds % Day) / Hour));
    }
}
