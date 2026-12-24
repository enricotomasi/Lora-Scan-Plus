#pragma once

#include <LittleFS.h>
#include "Radio.h"

enum class StorageState { Ready, Full, Error };

class CaptureLog {
public:
    void begin();
    bool append(uint64_t uptimeMs, uint32_t bootId, uint32_t session,
                const RadioProfile& profile, const ReceivedPacket& packet);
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
};
