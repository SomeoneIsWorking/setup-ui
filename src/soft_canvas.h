// soft_canvas.h — the screen drawn by the CPU, where SDL has only its software renderer: that one
// leaves cracks between the triangles of a round corner and refuses a picture as large as a window.
#pragma once

#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/Vertex.h>

#include <cstdint>
#include <vector>

namespace setup_ui {

// Premultiplied RGBA bytes.
struct SoftImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> pixels;
};

class SoftCanvas {
public:
  // An empty, transparent canvas of that many pixels.
  void clear(int width, int height);
  void clip(Rml::Rectanglei region);
  void clip_none();
  void draw(const std::vector<Rml::Vertex> &vertices, const std::vector<int> &indices,
            Rml::Vector2f translation, const SoftImage *image);

  const SoftImage &image() const {
    return image_;
  }
  // Every 2x2 pixels as one.
  SoftImage halved() const;

private:
  struct Corner {
    // x, y, then the values that vary over the triangle: r, g, b, a (0..255), u, v (texels).
    float x = 0.0F;
    float y = 0.0F;
    float value[6] = {};
  };
  void triangle(const Corner &a, const Corner &b, const Corner &c, const SoftImage *image);
  // The pixels of a row from one up to another.
  struct Span {
    int row = 0;
    int from = 0;
    int to = 0;
  };
  void span(const Span &run, const Corner &left, const float step[6], const SoftImage *image);

  SoftImage image_;
  Rml::Rectanglei clip_;
};

} // namespace setup_ui
