#pragma once
#include <cstdint>

struct SdStatus {
    bool mounted = false;
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
};

bool sdcard_start();
SdStatus sdcard_status();
bool sdcard_mounted();
void sdcard_stop();
