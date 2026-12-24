#pragma once

#include "Profiles.h"

struct ReceivedPacket {
    float rssi;
    float snr;
    size_t length;
    bool authorized;
    uint8_t payload[255];
};

class Receiver {
public:
    bool listen(const RadioProfile& profile);
    bool listenForRssi(float frequencyMHz);
    bool poll(const RadioProfile& profile, ReceivedPacket& packet, bool allowPayloadRead);
    float instantaneousRssi();
    void stop();
    int16_t error() const { return error_; }

private:
    bool initialize();
    bool configure(const RadioProfile& profile);
    bool armPacketReceive();
    bool ready_ = false;
    bool receiving_ = false;
    int16_t error_ = 0;
};
