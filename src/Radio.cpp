#include "Radio.h"

#include <RadioLib.h>
#include <SPI.h>

namespace {
Module module(Board::RadioCs, Board::RadioDio1, Board::RadioReset, Board::RadioBusy);
SX1262 radio(&module);

const RadioProfile RssiProfile = {
    "RSSI", 863.125f, Config::SpectrumBinMHz * 1000, 7, 5, 0x12, 8, {}
};
}

bool Receiver::initialize() {
    if (ready_) return true;

    SPI.begin(Board::RadioSck, Board::RadioMiso, Board::RadioMosi, Board::RadioCs);
    pinMode(Board::RadioDio1, INPUT);
    error_ = radio.begin(869.525f, 250.0f, 11, 5, 0x2B, 0, 16, Board::TcxoVolts);
    ready_ = error_ == RADIOLIB_ERR_NONE;
    return ready_;
}

bool Receiver::configure(const RadioProfile& profile) {
    stop();
    if (!initialize()) return false;
    if ((error_ = radio.setFrequency(profile.frequencyMHz)) != RADIOLIB_ERR_NONE ||
        (error_ = radio.setBandwidth(profile.bandwidthKHz)) != RADIOLIB_ERR_NONE ||
        (error_ = radio.setSpreadingFactor(profile.spreadingFactor)) != RADIOLIB_ERR_NONE ||
        (error_ = radio.setCodingRate(profile.codingRate)) != RADIOLIB_ERR_NONE ||
        (error_ = radio.setSyncWord(profile.syncWord)) != RADIOLIB_ERR_NONE ||
        (error_ = radio.setPreambleLength(profile.preamble)) != RADIOLIB_ERR_NONE) {
        return false;
    }
    return true;
}

bool Receiver::listen(const RadioProfile& profile) {
    return configure(profile) && armPacketReceive();
}

bool Receiver::armPacketReceive() {
    // Notifica anche gli errori, per non lasciare pendente un errore di header.
    error_ = radio.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF,
                                RADIOLIB_IRQ_RX_DEFAULT_FLAGS, RADIOLIB_IRQ_RX_DEFAULT_FLAGS);
    receiving_ = error_ == RADIOLIB_ERR_NONE;
    return receiving_;
}

bool Receiver::listenForRssi(float frequencyMHz) {
    RadioProfile profile = RssiProfile;
    profile.frequencyMHz = frequencyMHz;
    if (!configure(profile)) return false;
    // RX continuo, senza eventi dei pacchetti sul DIO1.
    error_ = radio.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF, 0, 0);
    return error_ == RADIOLIB_ERR_NONE;
}

bool Receiver::poll(const RadioProfile& profile, ReceivedPacket& packet, bool allowPayloadRead) {
    // DIO1 resta alto fino alla cancellazione del flag nel chip.
    if (!receiving_ || digitalRead(Board::RadioDio1) == LOW) return false;

    const uint32_t irq = radio.getIrqFlags();
    bool valid = (irq & RADIOLIB_SX126X_IRQ_RX_DONE) &&
        !(irq & (RADIOLIB_SX126X_IRQ_CRC_ERR | RADIOLIB_SX126X_IRQ_HEADER_ERR));
    if (valid) {
        packet.rssi = radio.getRSSI();
        packet.snr = radio.getSNR();
        packet.length = 0;
        packet.authorized = false;
        const size_t prefixLength = allowPayloadRead ? authorizedPrefixLength(profile) : 0;
        if (prefixLength) {
            packet.length = radio.getPacketLength();
            if (packet.length && packet.length <= sizeof(packet.payload)) {
                valid = radio.readData(packet.payload, packet.length) == RADIOLIB_ERR_NONE;
                packet.authorized = valid && packet.length >= prefixLength &&
                    memcmp(packet.payload, profile.authorizedPrefix.bytes, prefixLength) == 0;
            }
        }
    }

    armPacketReceive();
    return valid;
}

float Receiver::instantaneousRssi() {
    return radio.getRSSI(false);
}

void Receiver::stop() {
    receiving_ = false;
    if (ready_) error_ = radio.standby();
}
