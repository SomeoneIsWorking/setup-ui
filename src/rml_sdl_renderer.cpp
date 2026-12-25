#include "rml_sdl_renderer.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <SDL3/SDL.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace setup_ui {
namespace {

// Colours and textures stay premultiplied from RmlUi to the blend.
SDL_FColor to_sdl_color(const Rml::ColourbPremultiplied &colour) {
  const auto part = [](std::uint8_t channel) {
    return static_cast<float>(channel) / 255.0F;
  };
  return SDL_FColor{part(colour.red), part(colour.green), part(colour.blue), part(colour.alpha)};
}

} // namespace

SdlRmlRenderer::SdlRmlRenderer(SDL_Renderer *renderer) : renderer_(renderer) {
  const char *name = SDL_GetRendererName(renderer);
  soft_ = name != nullptr && std::string_view(name) == SDL_SOFTWARE_RENDERER;
}

SdlRmlRenderer::~SdlRmlRenderer() {
  for (const Texture &texture : textures_) {
    SDL_DestroyTexture(texture.texture);
  }
  textures_.clear();
}

Rml::CompiledGeometryHandle SdlRmlRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                            Rml::Span<const int> indices) {
  Geometry geometry;
  geometry.vertices.assign(vertices.begin(), vertices.end());
  geometry.indices.assign(indices.begin(), indices.end());
  const Rml::CompiledGeometryHandle handle = next_geometry_++;
  geometry_.emplace(handle, std::move(geometry));
  ++geometry_created_;
  return handle;
}

void SdlRmlRenderer::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
                                    Rml::TextureHandle texture) {
  const auto found = geometry_.find(handle);
  if (found == geometry_.end() || found->second.indices.empty()) {
    return;
  }
  const Geometry &geometry = found->second;
  const Texture *used = texture != 0 && texture <= textures_.size()
                            ? &textures_[static_cast<std::size_t>(texture - 1)]
                            : nullptr;
  ++draw_calls_;
  if (soft_) {
    canvas_.draw(geometry.vertices, geometry.indices, translation,
                 used != nullptr && used->image.width > 0 ? &used->image : nullptr);
    return;
  }
  moved_.clear();
  for (const Rml::Vertex &vertex : geometry.vertices) {
    SDL_Vertex out{};
    out.position = {vertex.position.x + translation.x, vertex.position.y + translation.y};
    out.color = to_sdl_color(vertex.colour);
    out.tex_coord = {vertex.tex_coord.x, vertex.tex_coord.y};
    moved_.push_back(out);
  }
  // What geometry without a texture is blended by.
  SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
  SDL_RenderGeometry(renderer_, used != nullptr ? used->texture : nullptr, moved_.data(),
                     static_cast<int>(moved_.size()), geometry.indices.data(),
                     static_cast<int>(geometry.indices.size()));
}

void SdlRmlRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle handle) {
  geometry_.erase(handle);
}

Rml::TextureHandle SdlRmlRenderer::LoadTexture(Rml::Vector2i &texture_dimensions,
                                               const Rml::String &source) {
  texture_dimensions = Rml::Vector2i{0, 0};
  std::string bytes;
  if (!Rml::GetFileInterface()->LoadFile(source, bytes)) {
    Rml::Log::Message(Rml::Log::LT_ERROR, "setup-ui: the design has no file %s", source.c_str());
    return 0;
  }
  SDL_Surface *decoded = SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true);
  SDL_Surface *pixels =
      decoded != nullptr ? SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_RGBA32) : nullptr;
  SDL_DestroySurface(decoded);
  if (pixels == nullptr || pixels->pitch != pixels->w * 4) {
    Rml::Log::Message(Rml::Log::LT_ERROR, "setup-ui: %s is not a PNG: %s", source.c_str(),
                      SDL_GetError());
    SDL_DestroySurface(pixels);
    return 0;
  }
  SDL_PremultiplySurfaceAlpha(pixels, false);
  texture_dimensions = Rml::Vector2i{pixels->w, pixels->h};
  const Rml::TextureHandle made = GenerateTexture(
      {static_cast<const Rml::byte *>(pixels->pixels),
       static_cast<std::size_t>(pixels->pitch) * static_cast<std::size_t>(pixels->h)},
      texture_dimensions);
  SDL_DestroySurface(pixels);
  return made;
}

Rml::TextureHandle SdlRmlRenderer::GenerateTexture(Rml::Span<const Rml::byte> source,
                                                   Rml::Vector2i source_dimensions) {
  if (source_dimensions.x <= 0 || source_dimensions.y <= 0) {
    return 0;
  }
  if (soft_) {
    textures_.push_back(
        {nullptr, {source_dimensions.x, source_dimensions.y, {source.begin(), source.end()}}});
    return static_cast<Rml::TextureHandle>(textures_.size());
  }
  SDL_Texture *texture =
      SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                        source_dimensions.x, source_dimensions.y);
  if (texture == nullptr) {
    return 0;
  }
  SDL_UpdateTexture(texture, nullptr, source.data(), source_dimensions.x * 4);
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
  textures_.push_back({texture, {}});
  return static_cast<Rml::TextureHandle>(textures_.size());
}

void SdlRmlRenderer::ReleaseTexture(Rml::TextureHandle texture) {
  if (texture == 0 || texture > textures_.size()) {
    return;
  }
  Texture &slot = textures_[static_cast<std::size_t>(texture - 1)];
  SDL_DestroyTexture(slot.texture);
  slot = {};
}

void SdlRmlRenderer::EnableScissorRegion(bool enable) {
  scissor_enabled_ = enable;
  if (soft_) {
    if (enable) {
      canvas_.clip(scissor_);
    } else {
      canvas_.clip_none();
    }
    return;
  }
  if (!enable) {
    SDL_SetRenderClipRect(renderer_, nullptr);
    return;
  }
  const SDL_Rect rect{scissor_.Left(), scissor_.Top(), scissor_.Width(), scissor_.Height()};
  SDL_SetRenderClipRect(renderer_, &rect);
}

void SdlRmlRenderer::SetScissorRegion(Rml::Rectanglei region) {
  scissor_ = region;
  if (soft_) {
    if (scissor_enabled_) {
      canvas_.clip(region);
    }
  } else if (scissor_enabled_) {
    const SDL_Rect rect{region.Left(), region.Top(), region.Width(), region.Height()};
    SDL_SetRenderClipRect(renderer_, &rect);
  }
}

} // namespace setup_ui
