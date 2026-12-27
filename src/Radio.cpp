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

const char* ReceivedPacket::resultName() const {
    switch (result) {
    case RxResult::Valid: return "valido";
    case RxResult::IrqReadError: return "errore_irq_spi";
    case RxResult::CrcOrHeaderError: return "errore_crc_header";
    case RxResult::BufferReadError: return "errore_buffer_spi";
    case RxResult::ZeroLength: return "lunghezza_zero";
    case RxResult::LengthRecovered: return "lunghezza_recuperata";
    case RxResult::PayloadReadError: return "errore_lettura_prova";
    }
    return "errore_sconosciuto";
}

bool Receiver::poll(const RadioProfile& profile, ReceivedPacket& packet, bool allowPayloadRead) {
    // Conserva l'IRQ e il vero stato SPI prima che startReceive cancelli i flag.
    if (!receiving_ || digitalRead(Board::RadioDio1) == LOW) return false;

    uint8_t irqBytes[2]{};
    packet.irqStatus = module.SPIreadStream(RADIOLIB_SX126X_CMD_GET_IRQ_STATUS, irqBytes, 2);
    if (packet.irqStatus != RADIOLIB_ERR_NONE) {
        packet.result = RxResult::IrqReadError;
        Serial.printf("[RX] Errore SPI lettura IRQ: %d\n", int(packet.irqStatus));
        armPacketReceive();
        return true;
    }
    packet.irq = (uint32_t(irqBytes[0]) << 8) | irqBytes[1];
    // Un semplice errore header/timeout senza RX_DONE non e' un pacchetto completo.
    if (!(packet.irq & RADIOLIB_SX126X_IRQ_RX_DONE)) {
        armPacketReceive();
        return false;
    }

    // RadioLib 7.1.2 getPacketLength() non espone l'esito SPI. Lo stesso comando
    // GET_RX_BUFFER_STATUS restituisce lunghezza e puntatore, senza leggere payload.
    uint8_t status[2]{};
    packet.bufferRead = true;
    packet.bufferStatus = module.SPIreadStream(RADIOLIB_SX126X_CMD_GET_RX_BUFFER_STATUS, status, 2);
    if (packet.bufferStatus == RADIOLIB_ERR_NONE) {
        packet.firstLength = status[0];
        packet.firstOffset = status[1];
        packet.length = packet.firstLength;
    }
    if (packet.bufferStatus != RADIOLIB_ERR_NONE || !packet.firstLength) {
        // Un solo tentativo aggiuntivo; non spacciare un valore recuperato per
        // una lettura valida e conserva entrambi gli esiti per la diagnosi.
        packet.retryRead = true;
        uint8_t retry[2]{};
        packet.retryStatus = module.SPIreadStream(RADIOLIB_SX126X_CMD_GET_RX_BUFFER_STATUS, retry, 2);
        if (packet.retryStatus == RADIOLIB_ERR_NONE) {
            packet.retryLength = retry[0];
            packet.retryOffset = retry[1];
            packet.length = packet.retryLength;
        }
    }

    packet.rssi = radio.getRSSI();
    packet.snr = radio.getSNR();

    if (packet.irq & (RADIOLIB_SX126X_IRQ_CRC_ERR | RADIOLIB_SX126X_IRQ_HEADER_ERR)) {
        packet.result = RxResult::CrcOrHeaderError;
    } else if (packet.retryRead && packet.retryStatus == RADIOLIB_ERR_NONE && packet.retryLength) {
        packet.result = RxResult::LengthRecovered;
    } else if (packet.bufferStatus != RADIOLIB_ERR_NONE ||
               (packet.retryRead && packet.retryStatus != RADIOLIB_ERR_NONE)) {
        packet.result = RxResult::BufferReadError;
    } else if (!packet.length) {
        packet.result = RxResult::ZeroLength;
    } else {
        packet.result = RxResult::Valid;
    }

    // Leggi il payload soltanto per una prova esplicitamente autorizzata.
    const size_t prefixLength = allowPayloadRead && packet.valid() ? authorizedPrefixLength(profile) : 0;
    if (prefixLength && packet.length >= prefixLength && packet.length <= sizeof(packet.payload)) {
        packet.payloadRead = true;
        packet.payloadStatus = radio.readData(packet.payload, packet.length);
        if (packet.payloadStatus != RADIOLIB_ERR_NONE) {
            packet.result = RxResult::PayloadReadError;
        } else {
            packet.authorized = memcmp(packet.payload, profile.authorizedPrefix.bytes, prefixLength) == 0;
        }
    }

    Serial.printf("[RX] %s IRQ=0x%04lX irqSPI=%d bufferSPI=%d len=%u offset=%u",
                  packet.resultName(), static_cast<unsigned long>(packet.irq),
                  int(packet.irqStatus), int(packet.bufferStatus),
                  unsigned(packet.firstLength), unsigned(packet.firstOffset));
    if (packet.retryRead) Serial.printf(" retrySPI=%d retryLen=%u retryOffset=%u",
                                       int(packet.retryStatus), unsigned(packet.retryLength), unsigned(packet.retryOffset));
    Serial.println();
    armPacketReceive();
    return true;
}

float Receiver::instantaneousRssi() {
    return radio.getRSSI(false);
}

void Receiver::stop() {
    receiving_ = false;
    if (ready_) error_ = radio.standby();
}
