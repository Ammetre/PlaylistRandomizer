#pragma once
#include <cstdint>
#include <string>
#include <filesystem>

namespace fs = std::filesystem;
using i64 = std::int64_t;
using i128 = __int128_t;
using u128 = __uint128_t;

// Persistent, per-track playback timestamps. last and second are selection
// counter values, not wall-clock times, and initial-age flags mark synthetic ages.
struct Song {
    std::string path;
    i64 last = 0;   // Playback-clock timestamp of most recent play.
    i64 second = 0; // Timestamp of the play before that.
    bool lastInitial = true;
    bool secondInitial = true;
};

