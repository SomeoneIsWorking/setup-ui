// fonts.h — the system's own font for a port that ships none.
#pragma once

#include <RmlUi/Core/Types.h>

#include <string>
#include <vector>

namespace setup_ui {

bool read_file_bytes(const std::string &path, std::vector<Rml::byte> &bytes);
// Empty where none of the known ones is there.
std::string default_font_path();

} // namespace setup_ui
