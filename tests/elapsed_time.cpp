#include "../src/ElapsedTime.h"
#include <cassert>
#include <cstring>

int main() {
    struct Case { uint64_t seconds; const char* expected; };
    const Case cases[] = {
        {0, "0s"}, {59, "59s"}, {60, "1m 0s"}, {312, "5m 12s"},
        {3599, "59m 59s"}, {3600, "1h 0m"}, {8100, "2h 15m"},
        {86399, "23h 59m"}, {86400, "1g 0h"}, {275004, "3g 4h"},
        {4294967, "49g 17h"}, {4294968, "49g 17h"},
        {365ULL * 86400, "365g 0h"}
    };
    for (const auto& test : cases) {
        char result[24];
        formatElapsedTime(result, sizeof result, test.seconds);
        assert(strcmp(result, test.expected) == 0);
        // Il font 5x7 consente 25 caratteri per riga sul display 128 px.
        assert(strlen(result) + 2 + strlen("ARCH. ATTESA") <= 25);
    }
}
