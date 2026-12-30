#include "setup_ui/picture_renderer.h"

#include "png_file.h"
#include "soft_canvas.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Log.h>

#include <cstddef>
#include <unordered_map>
#include <utility>

namespace setup_ui {

// The tables' types are complete here: an unordered_map of an incomplete type is rejected by
// libstdc++ 11. Handles are plain integers, looked up rather than cast to pointers.
struct PictureRenderer::Impl {
  struct Geometry {
    std::vector<Rml::Vertex> vertices;
    std::vector<int> indices;
  };
  Loader loader;
  SoftCanvas canvas;
  SoftImage halved;
  std::unordered_map<Rml::CompiledGeometryHandle, Geometry> geometry;
  std::unordered_map<Rml::TextureHandle, SoftImage> textures;
  Rml::CompiledGeometryHandle next_geometry = 1;
  Rml::TextureHandle next_texture = 1;
  bool scissor_enabled = false;
  Rml::Rectanglei scissor;

  Rml::TextureHandle keep(SoftImage image) {
    const Rml::TextureHandle handle = next_texture++;
    textures.emplace(handle, std::move(image));
    return handle;
  }
  void clip() {
    if (scissor_enabled) {
      canvas.clip(scissor);
    } else {
      canvas.clip_none();
    }
  }
};

PictureRenderer::PictureRenderer(Loader loader) : impl_(std::make_unique<Impl>()) {
  impl_->loader = std::move(loader);
}

PictureRenderer::~PictureRenderer() = default;

PictureRenderer::Picture PictureRenderer::draw(Rml::Context &context, int factor) {
  const Rml::Vector2i size = context.GetDimensions();
  impl_->canvas.clear(size.x, size.y);
  context.Render();
  const SoftImage *shown = &impl_->canvas.image();
  if (factor == 2) {
    impl_->halved = impl_->canvas.halved();
    shown = &impl_->halved;
  }
  return {shown->width, shown->height, shown->pixels.data()};
}

Rml::CompiledGeometryHandle PictureRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                             Rml::Span<const int> indices) {
  const Rml::CompiledGeometryHandle handle = impl_->next_geometry++;
  impl_->geometry.emplace(
      handle, Impl::Geometry{{vertices.begin(), vertices.end()}, {indices.begin(), indices.end()}});
  return handle;
}

void PictureRenderer::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
                                     Rml::TextureHandle texture) {
  const auto found = impl_->geometry.find(handle);
  if (found == impl_->geometry.end()) {
    return;
  }
  const auto image = impl_->textures.find(texture);
  impl_->canvas.draw(found->second.vertices, found->second.indices, translation,
                     image != impl_->textures.end() ? &image->second : nullptr);
}

void PictureRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle handle) {
  impl_->geometry.erase(handle);
}

Rml::TextureHandle PictureRenderer::LoadTexture(Rml::Vector2i &texture_dimensions,
                                                const Rml::String &source) {
  texture_dimensions = Rml::Vector2i{0, 0};
  SoftImage image;
  if (impl_->loader) {
    if (!impl_->loader(source, image.width, image.height, image.pixels) || image.width <= 0 ||
        image.height <= 0 ||
        image.pixels.size() !=
            static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4) {
      Rml::Log::Message(Rml::Log::LT_ERROR, "setup-ui: no picture %s", source.c_str());
      return 0;
    }
    premultiply(image);
  } else if (!load_png(source, image)) {
    return 0;
  }
  texture_dimensions = Rml::Vector2i{image.width, image.height};
  return impl_->keep(std::move(image));
}

// RmlUi's own pictures (the letters) are premultiplied already.
Rml::TextureHandle PictureRenderer::GenerateTexture(Rml::Span<const Rml::byte> source,
                                                    Rml::Vector2i source_dimensions) {
  if (source_dimensions.x <= 0 || source_dimensions.y <= 0) {
    return 0;
  }
  return impl_->keep({source_dimensions.x, source_dimensions.y, {source.begin(), source.end()}});
}

void PictureRenderer::ReleaseTexture(Rml::TextureHandle texture) {
  impl_->textures.erase(texture);
}

void PictureRenderer::EnableScissorRegion(bool enable) {
  impl_->scissor_enabled = enable;
  impl_->clip();
}

void PictureRenderer::SetScissorRegion(Rml::Rectanglei region) {
  impl_->scissor = region;
  impl_->clip();
}

} // namespace setup_ui
