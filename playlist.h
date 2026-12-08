#pragma once
#include "scheduler.h"

// Filesystem and M3U helpers. Paths are normalized and saved as absolute paths
// so the playlist remains stable even if VLC or Qt resolves relative paths differently.
bool isMediaFile(const fs::path &path);
std::string absoluteFile(const fs::path &path);
std::vector<std::string> scanDirectory(const fs::path &root);
std::vector<std::string> readPlaylist(const fs::path &playlist);
bool writePlaylist(const fs::path &playlist, const Scheduler &scheduler);
