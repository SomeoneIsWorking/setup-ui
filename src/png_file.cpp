#include "png_file.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>

namespace setup_ui {

bool load_png(const std::string &source, SoftImage &out) {
  std::string bytes;
  if (!Rml::GetFileInterface()->LoadFile(source, bytes)) {
    Rml::Log::Message(Rml::Log::LT_ERROR, "setup-ui: the design has no file %s", source.c_str());
    return false;
  }
  SDL_Surface *decoded = SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true);
  SDL_Surface *pixels =
      decoded != nullptr ? SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_RGBA32) : nullptr;
  SDL_DestroySurface(decoded);
  if (pixels == nullptr || pixels->pitch != pixels->w * 4) {
    Rml::Log::Message(Rml::Log::LT_ERROR, "setup-ui: %s is not a PNG: %s", source.c_str(),
                      SDL_GetError());
    SDL_DestroySurface(pixels);
    return false;
  }
  const auto *first = static_cast<const std::uint8_t *>(pixels->pixels);
  out.width = pixels->w;
  out.height = pixels->h;
  out.pixels.assign(first, first + static_cast<std::size_t>(pixels->pitch) *
                                       static_cast<std::size_t>(pixels->h));
  SDL_DestroySurface(pixels);
  premultiply(out);
  return true;
}

void premultiply(SoftImage &image) {
  SDL_PremultiplyAlpha(image.width, image.height, SDL_PIXELFORMAT_RGBA32, image.pixels.data(),
                       image.width * 4, SDL_PIXELFORMAT_RGBA32, image.pixels.data(),
                       image.width * 4, false);
}

} // namespace setup_ui
