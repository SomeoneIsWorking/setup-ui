// picture_renderer.h — an RmlUi render interface that draws a context into a picture in memory, for
// a program whose window is not SDL's. The program gives keys and the mouse to the Rml::Context
// itself, and shows the picture as it shows any other.
//
// What the interface does not offer (clip masks, layers, filters, transforms) keeps RmlUi's default
// of doing nothing.
#pragma once

#include <RmlUi/Core/RenderInterface.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
} // namespace Rml

namespace setup_ui {

class PictureRenderer final : public Rml::RenderInterface {
public:
  // Reads the picture a document names: straight (not premultiplied) RGBA bytes, `width` by
  // `height`. False when there is none.
  using Loader = std::function<bool(const std::string &source, int &width, int &height,
                                    std::vector<std::uint8_t> &pixels)>;
  // Without a loader, PNG files through RmlUi's file interface.
  explicit PictureRenderer(Loader loader = nullptr);
  ~PictureRenderer() override;
  PictureRenderer(const PictureRenderer &) = delete;
  PictureRenderer &operator=(const PictureRenderer &) = delete;

  // Premultiplied RGBA bytes, rows without a gap; transparent where the document draws nothing.
  // Valid until the next draw.
  struct Picture {
    int width = 0;
    int height = 0;
    const std::uint8_t *pixels = nullptr;
  };
  // Draws the context as its last Update() left it. Factor 1 is at the context's own size. With
  // factor 2 the picture is half that size, which smooths every slanted and round edge: the caller
  // has doubled the context's dimensions and its density-independent pixel ratio for it.
  Picture draw(Rml::Context &context, int factor = 1);

  // -- Rml::RenderInterface -------------------------------------------------
  Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                              Rml::Span<const int> indices) override;
  void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                      Rml::TextureHandle texture) override;
  void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
  Rml::TextureHandle LoadTexture(Rml::Vector2i &texture_dimensions,
                                 const Rml::String &source) override;
  Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source,
                                     Rml::Vector2i source_dimensions) override;
  void ReleaseTexture(Rml::TextureHandle texture) override;
  void EnableScissorRegion(bool enable) override;
  void SetScissorRegion(Rml::Rectanglei region) override;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace setup_ui
