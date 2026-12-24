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
constexpr size_t MaxRowBytes = 720;

bool blankPartition(const esp_partition_t* partition) {
    uint8_t bytes[1024];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
        const size_t count = min(sizeof(bytes), size_t(partition->size) - offset);
        const esp_err_t error = esp_partition_read(partition, offset, bytes, count);
        if (error != ESP_OK) {
            Serial.printf("[LittleFS] Lettura flash fallita a 0x%06X: %s (%d)\n",
                          unsigned(partition->address + offset), esp_err_to_name(error), int(error));
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            if (bytes[i] != 0xFF) {
                Serial.printf("[LittleFS] Partizione non vergine a 0x%06X. Dati preservati.\n",
                              unsigned(partition->address + offset + i));
                return false;
            }
        }
    }
    return true;
}
}

const char CaptureLog::Header[] =
    "sessione,tempo_ms,profilo,frequenza_mhz,bw_khz,sf,cr,sync_word,preambolo,"
    "rssi_dbm,snr_db,lunghezza,payload_hex\n";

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
        Serial.println("[LittleFS] Montaggio fallito. Verifica se l'intera partizione e' vergine.");
        if (!blankPartition(partition)) return;
        Serial.println("[LittleFS] Partizione interamente a 0xFF. Prima inizializzazione.");
        const esp_err_t error = esp_littlefs_format_partition(partition);
        Serial.printf("[LittleFS] Inizializzazione: %s (%d)\n", esp_err_to_name(error), int(error));
        if (error != ESP_OK) return;
        mounted_ = LittleFS.begin(false, MountPath, 4, Partition);
        if (!mounted_) {
            Serial.println("[LittleFS] Montaggio fallito anche dopo l'inizializzazione.");
            return;
        }
    }

    state_ = StorageState::Ready;
    refreshSpace();
    Serial.printf("[LittleFS] Montato. Usati=%u byte, totali=%u byte.\n",
                  unsigned(used_), unsigned(total_));

    struct stat csvInfo;
    if (stat(VfsCsvPath, &csvInfo) != 0) {
        const int error = errno;
        if (error == ENOENT) {
            Serial.println("[LittleFS] CSV assente. Verra' creato alla prima acquisizione autorizzata.");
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
    if (headerBytes != sizeof(header) || memcmp(header, Header, sizeof(header)) != 0) {
        Serial.printf("[LittleFS] Intestazione CSV illeggibile o incompatibile. Letti=%u, attesi=%u.\n",
                      unsigned(headerBytes), unsigned(sizeof(header)));
        state_ = StorageState::Error;
        return;
    }
    csvBytes_ = sizeof(header);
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

void CaptureLog::append(uint64_t uptimeMs, uint32_t bootId, uint32_t session,
                        const RadioProfile& profile, const ReceivedPacket& packet) {
    if (state_ != StorageState::Ready || !packet.authorized) return;

    char row[MaxRowBytes];
    // Il nome del profilo proviene dalla tabella locale. Raddoppia le virgolette
    // e normalizza gli a capo per mantenere una riga fisica per acquisizione.
    char name[64];
    size_t end = 0;
    for (const char* c = profile.name; *c && end < sizeof(name) - 2; ++c) {
        if (*c == '"') name[end++] = '"';
        name[end++] = (*c == '\r' || *c == '\n') ? ' ' : *c;
    }
    name[end] = '\0';
    const int prefix = snprintf(row, sizeof(row),
        "%08lX-%lu,%llu,\"%s\",%.3f,%.2f,%u,4/%u,0x%02X,%u,%.1f,%.2f,%u,",
        static_cast<unsigned long>(bootId), static_cast<unsigned long>(session),
        static_cast<unsigned long long>(uptimeMs), name, profile.frequencyMHz,
        profile.bandwidthKHz, unsigned(profile.spreadingFactor), unsigned(profile.codingRate),
        unsigned(profile.syncWord), unsigned(profile.preamble), packet.rssi, packet.snr,
        unsigned(packet.length));
    if (prefix < 0 || size_t(prefix) + 2 * packet.length + 1 > sizeof(row)) {
        Serial.println("[LittleFS] Riga CSV oltre il limite del buffer.");
        state_ = StorageState::Error;
        return;
    }
    size_t length = prefix;
    for (size_t i = 0; i < packet.length; ++i) {
        const uint8_t byte = packet.payload[i];
        row[length++] = Hex[byte >> 4];
        row[length++] = Hex[byte & 0x0F];
    }
    row[length++] = '\n';

    if (pendingBytes_ + length > sizeof(pending_)) flush();
    if (state_ != StorageState::Ready) return;
    if (!pendingRows_) firstPendingAt_ = millis();
    if (!csvBytes_ && !pendingBytes_) {
        pendingBytes_ = sizeof(Header) - 1;
        memcpy(pending_, Header, pendingBytes_);
    }
    memcpy(pending_ + pendingBytes_, row, length);
    pendingBytes_ += length;
    ++pendingRows_;
}

void CaptureLog::tick(uint32_t now) {
    if (pendingRows_ && now - firstPendingAt_ >= Config::CsvFlushMs) flush();
}

void CaptureLog::flush() {
    if (!pendingBytes_) return;
    if (state_ == StorageState::Ready) {
        if (total_ - used_ < Config::CsvReserveBytes + pendingBytes_) {
            state_ = StorageState::Full;
        } else {
            const int fd = open(VfsCsvPath, O_WRONLY | O_CREAT | O_APPEND, 0666);
            bool committed = false;
            if (fd >= 0) {
                const ssize_t written = write(fd, pending_, pendingBytes_);
                if (written != ssize_t(pendingBytes_)) {
                    Serial.printf("[LittleFS] Scrittura CSV incompleta: %d di %u byte, errno=%d.\n",
                                  int(written), unsigned(pendingBytes_), written < 0 ? errno : 0);
                } else if (fsync(fd) != 0) {
                    Serial.printf("[LittleFS] Sincronizzazione CSV fallita: errno=%d.\n", errno);
                } else {
                    committed = true;
                }
                if (close(fd) != 0) {
                    Serial.printf("[LittleFS] Chiusura CSV fallita: errno=%d.\n", errno);
                    committed = false;
                }
            } else {
                Serial.printf("[LittleFS] Apertura CSV in append fallita: errno=%d.\n", errno);
            }
            if (committed) {
                csvBytes_ += pendingBytes_;
                saved_ += pendingRows_;
            } else {
                state_ = StorageState::Error;
            }
            refreshSpace();
        }
    }
    pendingBytes_ = 0;
    pendingRows_ = 0;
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
