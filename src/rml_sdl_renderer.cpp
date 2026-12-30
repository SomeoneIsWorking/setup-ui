#include "rml_sdl_renderer.h"

#include "png_file.h"

#include <SDL3/SDL.h>

#include <cstddef>
#include <utility>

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
}

SdlRmlRenderer::~SdlRmlRenderer() {
  for (SDL_Texture *texture : textures_) {
    SDL_DestroyTexture(texture);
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
  SDL_Texture *used = texture != 0 && texture <= textures_.size()
                          ? textures_[static_cast<std::size_t>(texture - 1)]
                          : nullptr;
  ++draw_calls_;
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
  SDL_RenderGeometry(renderer_, used, moved_.data(), static_cast<int>(moved_.size()),
                     geometry.indices.data(), static_cast<int>(geometry.indices.size()));
}

void SdlRmlRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle handle) {
  geometry_.erase(handle);
}

Rml::TextureHandle SdlRmlRenderer::LoadTexture(Rml::Vector2i &texture_dimensions,
                                               const Rml::String &source) {
  texture_dimensions = Rml::Vector2i{0, 0};
  SoftImage image;
  if (!load_png(source, image)) {
    return 0;
  }
  texture_dimensions = Rml::Vector2i{image.width, image.height};
  return GenerateTexture(image.pixels, texture_dimensions);
}

Rml::TextureHandle SdlRmlRenderer::GenerateTexture(Rml::Span<const Rml::byte> source,
                                                   Rml::Vector2i source_dimensions) {
  if (source_dimensions.x <= 0 || source_dimensions.y <= 0) {
    return 0;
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
  textures_.push_back(texture);
  return static_cast<Rml::TextureHandle>(textures_.size());
}

void SdlRmlRenderer::ReleaseTexture(Rml::TextureHandle texture) {
  if (texture == 0 || texture > textures_.size()) {
    return;
  }
  SDL_DestroyTexture(std::exchange(textures_[static_cast<std::size_t>(texture - 1)], nullptr));
}

void SdlRmlRenderer::EnableScissorRegion(bool enable) {
  scissor_enabled_ = enable;
  if (!enable) {
    SDL_SetRenderClipRect(renderer_, nullptr);
    return;
  }
  const SDL_Rect rect{scissor_.Left(), scissor_.Top(), scissor_.Width(), scissor_.Height()};
  SDL_SetRenderClipRect(renderer_, &rect);
}

void SdlRmlRenderer::SetScissorRegion(Rml::Rectanglei region) {
  scissor_ = region;
  if (scissor_enabled_) {
    const SDL_Rect rect{region.Left(), region.Top(), region.Width(), region.Height()};
    SDL_SetRenderClipRect(renderer_, &rect);
  }
}

} // namespace setup_ui
