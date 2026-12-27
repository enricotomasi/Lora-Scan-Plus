#include "Storage.h"

#include <cerrno>
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr char Partition[] = "spiffs";  // Etichetta LittleFS usata da Arduino/PlatformIO.
constexpr size_t PartitionOffset = 0x310000;
constexpr size_t PartitionSize = 0x100000;
constexpr char MountPath[] = "/littlefs";
constexpr char CsvPath[] = "/acquisizioni.csv";
constexpr char VfsCsvPath[] = "/littlefs/acquisizioni.csv";
constexpr char Hex[] = "0123456789ABCDEF";
constexpr size_t MaxRowBytes = 900;
constexpr char LegacyHeader[] =
    "sessione,tempo_ms,profilo,frequenza_mhz,bw_khz,sf,cr,sync_word,preambolo,"
    "rssi_dbm,snr_db,lunghezza,payload_hex\n";

// Un campo non misurato resta vuoto, anziche' sembrare una lettura zero.
void optionalNumber(char* out, size_t capacity, bool present, int value) {
    if (present) snprintf(out, capacity, "%d", value);
    else out[0] = '\0';
}

}

const char CaptureLog::Header[] =
    "sessione,tempo_ms,profilo,frequenza_mhz,bw_khz,sf,cr,sync_word,preambolo,"
    "rssi_dbm,snr_db,lunghezza,esito,irq_hex,spi_irq,spi_buffer,lunghezza_prima,"
    "offset_primo,spi_retry,lunghezza_retry,offset_retry,spi_payload,payload_hex\n";

void CaptureLog::begin() {
    Serial.printf("[LittleFS] Flash=%u byte. Atteso %s a 0x%06X, %u byte, mount=%s\n",
                  unsigned(ESP.getFlashChipSize()), Partition, unsigned(PartitionOffset),
                  unsigned(PartitionSize), MountPath);
    const esp_partition_t* partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, Partition);
    if (!partition) {
        Serial.println("[LittleFS] Partizione dati assente nella tabella in flash.");
        return;
    }
    Serial.printf("[LittleFS] Trovata %s: subtype=0x%02X offset=0x%06X size=%u cifrata=%u\n",
                  partition->label, unsigned(partition->subtype), unsigned(partition->address),
                  unsigned(partition->size), unsigned(partition->encrypted));
    if (partition->subtype != ESP_PARTITION_SUBTYPE_DATA_SPIFFS ||
        partition->address != PartitionOffset || partition->size != PartitionSize ||
        partition->encrypted) {
        Serial.println("[LittleFS] Layout incompatibile con partitions.csv.");
        return;
    }
    Serial.println("[LittleFS] Tentativo di montaggio (formattazione su errore disabilitata).");
    mounted_ = LittleFS.begin(false, MountPath, 4, Partition);
    if (!mounted_) {
        Serial.println("[LittleFS] Montaggio fallito. Partizione preservata.");
        return;
    }

    state_ = StorageState::Ready;
    refreshSpace();
    Serial.printf("[LittleFS] Montato. Usati=%u byte, totali=%u byte.\n",
                  unsigned(used_), unsigned(total_));

    struct stat csvInfo;
    if (stat(VfsCsvPath, &csvInfo) != 0) {
        const int error = errno;
        if (error == ENOENT) {
            Serial.println("[LittleFS] CSV assente. Verra' creato al primo evento RX registrato.");
        } else {
            Serial.printf("[LittleFS] Accesso a %s fallito: errno=%d\n", CsvPath, error);
            state_ = StorageState::Error;
        }
        return;
    }

    File file = openCsv();
    if (!file || file.isDirectory()) {
        Serial.printf("[LittleFS] %s presente ma non leggibile come file.\n", CsvPath);
        state_ = StorageState::Error;
        return;
    }
    const size_t fileSize = file.size();
    if (!fileSize) {
        Serial.println("[LittleFS] CSV vuoto.");
        return;
    }

    char header[sizeof(Header) - 1];
    const size_t headerBytes = file.read(reinterpret_cast<uint8_t*>(header), sizeof(header));
    if (headerBytes == sizeof(header) && memcmp(header, Header, sizeof(header)) == 0) {
        csvBytes_ = sizeof(header);
    } else if (headerBytes >= sizeof(LegacyHeader) - 1 &&
               memcmp(header, LegacyHeader, sizeof(LegacyHeader) - 1) == 0) {
        // Mantieni esportabile il vecchio CSV ma non mescolare schemi differenti.
        csvBytes_ = sizeof(LegacyHeader) - 1;
        state_ = StorageState::Error;
        Serial.println("[LittleFS] CSV precedente: scaricalo e cancellalo esplicitamente per iniziare la nuova diagnostica.");
    } else {
        Serial.printf("[LittleFS] Intestazione CSV illeggibile o incompatibile. Letti=%u, attesi=%u.\n",
                      unsigned(headerBytes), unsigned(sizeof(header)));
        state_ = StorageState::Error;
        return;
    }
    if (!file.seek(csvBytes_)) {
        state_ = StorageState::Error;
        return;
    }
    size_t offset = csvBytes_;
    uint8_t block[512];
    while (offset < fileSize) {
        const size_t count = file.read(block, sizeof(block));
        if (!count) break;
        for (size_t i = 0; i < count; ++i) {
            if (block[i] == '\n') {
                ++saved_;
                csvBytes_ = offset + i + 1;
            }
        }
        offset += count;
    }
    // Dopo un errore esporta le righe complete e blocca ulteriori append.
    if (csvBytes_ != fileSize) {
        Serial.printf("[LittleFS] CSV troncato o illeggibile. Validi=%u byte su %u.\n",
                      unsigned(csvBytes_), unsigned(fileSize));
        state_ = StorageState::Error;
    }
    Serial.printf("[LittleFS] Righe CSV recuperate: %lu\n", static_cast<unsigned long>(saved_));
}

void CaptureLog::refreshSpace() {
    const esp_err_t error = esp_littlefs_info(Partition, &total_, &used_);
    if (error != ESP_OK || !total_ || used_ > total_) {
        Serial.printf("[LittleFS] Capacita' non valida: %s (%d), usati=%u, totali=%u.\n",
                      esp_err_to_name(error), int(error), unsigned(used_), unsigned(total_));
        state_ = StorageState::Error;
        return;
    }
    if (state_ == StorageState::Error) return;
    if (total_ - used_ <= Config::CsvReserveBytes + MaxRowBytes) state_ = StorageState::Full;
    else state_ = StorageState::Ready;
}

bool CaptureLog::append(uint64_t uptimeMs, uint32_t bootId, uint32_t session,
                        const RadioProfile& profile, const ReceivedPacket& packet) {
    if (state_ != StorageState::Ready) return false;

    char record[sizeof(Header) - 1 + MaxRowBytes];
    const size_t headerLength = csvBytes_ ? 0 : sizeof(Header) - 1;
    if (headerLength) memcpy(record, Header, headerLength);
    char* row = record + headerLength;
    // Il nome del profilo proviene dalla tabella locale. Raddoppia le virgolette
    // e normalizza gli a capo per mantenere una riga fisica per acquisizione.
    char name[64];
    size_t end = 0;
    for (const char* c = profile.name; *c && end < sizeof(name) - 2; ++c) {
        if (*c == '"') name[end++] = '"';
        name[end++] = (*c == '\r' || *c == '\n') ? ' ' : *c;
    }
    name[end] = '\0';
    char irq[12] = "", bufferStatus[8], firstLength[8], firstOffset[8],
         retryStatus[8], retryLength[8], retryOffset[8], payloadStatus[8];
    if (packet.irqStatus == 0) snprintf(irq, sizeof(irq), "0x%04lX", static_cast<unsigned long>(packet.irq));
    optionalNumber(bufferStatus, sizeof(bufferStatus), packet.bufferRead, packet.bufferStatus);
    optionalNumber(firstLength, sizeof(firstLength), packet.bufferRead && packet.bufferStatus == 0, packet.firstLength);
    optionalNumber(firstOffset, sizeof(firstOffset), packet.bufferRead && packet.bufferStatus == 0, packet.firstOffset);
    optionalNumber(retryStatus, sizeof(retryStatus), packet.retryRead, packet.retryStatus);
    optionalNumber(retryLength, sizeof(retryLength), packet.retryRead && packet.retryStatus == 0, packet.retryLength);
    optionalNumber(retryOffset, sizeof(retryOffset), packet.retryRead && packet.retryStatus == 0, packet.retryOffset);
    optionalNumber(payloadStatus, sizeof(payloadStatus), packet.payloadRead, packet.payloadStatus);
    char rssi[16] = "", snr[16] = "";
    if (std::isfinite(packet.rssi)) snprintf(rssi, sizeof(rssi), "%.1f", packet.rssi);
    if (std::isfinite(packet.snr)) snprintf(snr, sizeof(snr), "%.2f", packet.snr);
    const int prefix = snprintf(row, MaxRowBytes,
        "%08lX-%lu,%llu,\"%s\",%.3f,%.2f,%u,4/%u,0x%02X,%u,%s,%s,%u,%s,%s,%d,%s,%s,%s,%s,%s,%s,%s,",
        static_cast<unsigned long>(bootId), static_cast<unsigned long>(session),
        static_cast<unsigned long long>(uptimeMs), name, profile.frequencyMHz,
        profile.bandwidthKHz, unsigned(profile.spreadingFactor), unsigned(profile.codingRate),
        unsigned(profile.syncWord), unsigned(profile.preamble), rssi, snr,
        unsigned(packet.length), packet.resultName(), irq, int(packet.irqStatus),
        bufferStatus, firstLength, firstOffset, retryStatus, retryLength, retryOffset, payloadStatus);
    const size_t payloadBytes = packet.valid() && packet.authorized ? packet.length : 0;
    if (prefix < 0 || payloadBytes > sizeof(packet.payload) ||
        size_t(prefix) + 2 * payloadBytes + 1 > MaxRowBytes) {
        Serial.println("[LittleFS] Riga CSV oltre il limite del buffer.");
        state_ = StorageState::Error;
        return false;
    }
    size_t length = prefix;
    for (size_t i = 0; i < payloadBytes; ++i) {
        const uint8_t byte = packet.payload[i];
        row[length++] = Hex[byte >> 4];
        row[length++] = Hex[byte & 0x0F];
    }
    row[length++] = '\n';

    // Una sola append per evento RX, intestazione inclusa al primo salvataggio.
    const size_t bytes = headerLength + length;
    if (total_ - used_ < Config::CsvReserveBytes + bytes) {
        state_ = StorageState::Full;
        return false;
    }
    const int fd = open(VfsCsvPath, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) {
        Serial.printf("[LittleFS] Apertura CSV fallita: errno=%d.\n", errno);
        state_ = StorageState::Error;
        return false;
    }
    const ssize_t written = write(fd, record, bytes);
    const bool synced = written == ssize_t(bytes) && fsync(fd) == 0;
    const int error = synced ? 0 : errno;
    if (close(fd) != 0 || !synced) {
        Serial.printf("[LittleFS] Salvataggio fallito: %d/%u byte, errno=%d.\n",
                      int(written), unsigned(bytes), synced ? errno : error);
        state_ = StorageState::Error;
        return false;
    }
    csvBytes_ += bytes;
    ++saved_;
    refreshSpace();
    Serial.printf("[LittleFS] Righe CSV salvate: %lu\n", static_cast<unsigned long>(saved_));
    return true;
}

bool CaptureLog::erase() {
    if (!mounted_) return false;
    if (LittleFS.exists(CsvPath) && !LittleFS.remove(CsvPath)) return false;
    csvBytes_ = 0;
    saved_ = 0;
    state_ = StorageState::Ready;
    refreshSpace();
    return true;
}

File CaptureLog::openCsv() const {
    return LittleFS.open(CsvPath, FILE_READ);
}
