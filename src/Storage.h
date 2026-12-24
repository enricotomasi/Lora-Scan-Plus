#pragma once

#include <LittleFS.h>
#include "Radio.h"

enum class StorageState { Ready, Full, Error };

class CaptureLog {
public:
    void begin();
    void append(uint64_t uptimeMs, uint32_t bootId, uint32_t session,
                const RadioProfile& profile, const ReceivedPacket& packet);
    void tick(uint32_t now);
    void flush();
    bool erase();
    File openCsv() const;
    size_t csvBytes() const { return csvBytes_; }
    size_t usedBytes() const { return used_; }
    size_t totalBytes() const { return total_; }
    uint32_t savedPackets() const { return saved_; }
    StorageState state() const { return state_; }

    static const char Header[];

private:
    void refreshSpace();
    bool mounted_ = false;
    StorageState state_ = StorageState::Error;
    uint32_t saved_ = 0;
    size_t csvBytes_ = 0;
    size_t used_ = 0;
    size_t total_ = 0;
    char pending_[2048];
    size_t pendingBytes_ = 0;
    uint32_t pendingRows_ = 0;
    uint32_t firstPendingAt_ = 0;
};
