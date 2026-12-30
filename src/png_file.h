// png_file.h — a PNG file, by RmlUi's file interface, as pixels to draw.
#pragma once

#include "soft_canvas.h"

#include <string>

namespace setup_ui {

// Premultiplied; what is wrong is logged, and the answer false.
bool load_png(const std::string &source, SoftImage &out);
// Straight RGBA bytes made premultiplied, in place.
void premultiply(SoftImage &image);

} // namespace setup_ui
