#pragma once

#include "Config.h"

struct CapturePrefix {
    const uint8_t* bytes;
    size_t length;
};

struct RadioProfile {
    const char* name;
    float frequencyMHz;
    float bandwidthKHz;
    uint8_t spreadingFactor;
    uint8_t codingRate;
    uint8_t syncWord;
    uint16_t preamble;
    CapturePrefix authorizedPrefix;
};

// Nomi brevi per OLED. Frequenza centrale dello slot EU_868 da 250 kHz.
// LoRaWAN: solo uplink DR5 (SF7), sui tre canali di base.
// Campo finale: prefisso binario distintivo dei payload di una prova autorizzata.
// {} = metadati CSV senza payload. Impostare {arrayDiByte, sizeof(arrayDiByte)}, almeno 8 byte,
// su un profilo riservato alla prova. Un prefisso condiviso non identifica la rete.
constexpr RadioProfile Profiles[] = {
    {"Mesh LongFast", 869.525f, 250.0f, 11, 5, 0x2B, 16, {}},
    {"Mesh MediumFast", 869.525f, 250.0f, 9, 5, 0x2B, 16, {}},
    {"Mesh MediumSlow", 869.525f, 250.0f, 10, 5, 0x2B, 16, {}},
    {"WAN DR5 868.1", 868.100f, 125.0f, 7, 5, 0x34, 8, {}},
    {"WAN DR5 868.3", 868.300f, 125.0f, 7, 5, 0x34, 8, {}},
    {"WAN DR5 868.5", 868.500f, 125.0f, 7, 5, 0x34, 8, {}},
};

constexpr size_t ProfileCount = sizeof(Profiles) / sizeof(Profiles[0]);
static_assert(ProfileCount >= 2, "La scansione richiede almeno due profili");

inline size_t authorizedPrefixLength(const RadioProfile& profile) {
    const size_t length = profile.authorizedPrefix.bytes ? profile.authorizedPrefix.length : 0;
    return length >= 8 && length <= 255 ? length : 0;
}
