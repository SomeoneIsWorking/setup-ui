#include "fonts.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <filesystem>
#include <fstream>

namespace setup_ui {

// Reads a whole file. A font face is registered from its bytes, so a partial
// read has to be a refusal and not a shorter face.
bool read_file_bytes(const std::string &path, std::vector<Rml::byte> &bytes) {
  bytes.clear();
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    return false;
  }
  const std::streamoff size = stream.tellg();
  if (size <= 0) {
    return false;
  }
  bytes.resize(static_cast<std::size_t>(size));
  stream.seekg(0);
  stream.read(reinterpret_cast<char *>(bytes.data()), size);
  return static_cast<std::streamoff>(stream.gcount()) == size;
}

// The first usable system UI font. A consumer that ships its own passes an
// explicit path instead; failing to find any font is reported, never ignored.
std::string default_font_path() {
#if defined(_WIN32)
  // Shipped in <Windows directory>\Fonts by every Windows release since Vista.
  static constexpr const wchar_t *kCandidates[] = {L"segoeui.ttf", L"arial.ttf", L"tahoma.ttf"};
  std::wstring windows(MAX_PATH, L'\0');
  const UINT length = GetWindowsDirectoryW(windows.data(), static_cast<UINT>(windows.size()));
  if (length == 0 || length >= windows.size()) {
    return {};
  }
  windows.resize(length);
  const std::filesystem::path fonts = std::filesystem::path(windows) / L"Fonts";
  for (const wchar_t *candidate : kCandidates) {
    const std::filesystem::path font = fonts / candidate;
    std::ifstream file(font, std::ios::binary);
    if (file) {
      return font.string();
    }
  }
  return {};
#else
  static constexpr const char *kCandidates[] = {
      "/system/fonts/Roboto-Regular.ttf",
      "/usr/share/fonts/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/TTF/DejaVuSans.ttf",
      "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
      "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/noto-sans/NotoSans-Regular.ttf",
      "/Library/Fonts/Arial.ttf",
      "/System/Library/Fonts/Helvetica.ttc"};
  for (const char *candidate : kCandidates) {
    std::ifstream file(candidate, std::ios::binary);
    if (file) {
      return candidate;
    }
  }
  return {};
#endif
}

} // namespace setup_ui
