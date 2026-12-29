#include "drives.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace setup_ui {

std::vector<std::filesystem::path> system_drives() {
  std::vector<std::filesystem::path> drives;
#if defined(_WIN32)
  // Opening a card reader without a card fails quietly instead of with a system message box.
  SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);
  const DWORD there = GetLogicalDrives();
  for (int at = 0; at < 26; ++at) {
    if (((there >> at) & 1U) != 0) {
      drives.emplace_back(std::wstring{static_cast<wchar_t>(L'A' + at), L':', L'\\'});
    }
  }
#endif
  return drives;
}

} // namespace setup_ui
