#pragma once

#include "Profiles.h"
#include <cmath>

enum class RxResult : uint8_t {
    Valid, IrqReadError, CrcOrHeaderError, BufferReadError, ZeroLength,
    LengthRecovered, PayloadReadError
};

struct ReceivedPacket {
    float rssi = NAN;
    float snr = NAN;
    size_t length = 0;
    bool authorized = false;
    uint8_t payload[255];
    RxResult result = RxResult::IrqReadError;
    uint32_t irq = 0;
    int16_t irqStatus = 0;
    bool bufferRead = false;
    int16_t bufferStatus = 0;
    uint8_t firstLength = 0;
    uint8_t firstOffset = 0;
    bool retryRead = false;
    int16_t retryStatus = 0;
    uint8_t retryLength = 0;
    uint8_t retryOffset = 0;
    bool payloadRead = false;
    int16_t payloadStatus = 0;

    bool valid() const { return result == RxResult::Valid; }
    const char* resultName() const;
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
