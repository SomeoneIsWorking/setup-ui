// drives.h — the drives a player's files may lie on.
#pragma once

#include <filesystem>
#include <vector>

namespace setup_ui {

// The root of each drive on Windows. Empty elsewhere, where one root holds everything.
std::vector<std::filesystem::path> system_drives();

} // namespace setup_ui
