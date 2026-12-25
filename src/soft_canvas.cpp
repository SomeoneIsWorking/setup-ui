#include "soft_canvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace setup_ui {
namespace {

constexpr std::size_t kValues = 6;

// Where the edge crosses the middle of a row. Its ends are taken in one order whichever triangle
// asks, so that two triangles sharing it agree to the last bit and leave neither gap nor overlap.
template <typename Corner> float crossing(const Corner &a, const Corner &b, float y) {
  const bool ordered = a.y < b.y || (a.y == b.y && a.x <= b.x);
  const Corner &top = ordered ? a : b;
  const Corner &bottom = ordered ? b : a;
  return top.x + (bottom.x - top.x) * ((y - top.y) / (bottom.y - top.y));
}

// The first pixel whose middle is at or past `at`.
int first_past(float at) {
  return static_cast<int>(std::ceil(at - 0.5F));
}

std::array<float, 4> sample(const SoftImage &image, Rml::Vector2f texel_at) {
  const float x = std::clamp(texel_at.x - 0.5F, 0.0F, static_cast<float>(image.width - 1));
  const float y = std::clamp(texel_at.y - 0.5F, 0.0F, static_cast<float>(image.height - 1));
  const int left = static_cast<int>(x);
  const int top = static_cast<int>(y);
  const int right = std::min(left + 1, image.width - 1);
  const int bottom = std::min(top + 1, image.height - 1);
  const float across = x - static_cast<float>(left);
  const float down = y - static_cast<float>(top);
  const auto texel = [&image](int column, int row) {
    return image.pixels.data() +
           4 * (static_cast<std::size_t>(row) * static_cast<std::size_t>(image.width) +
                static_cast<std::size_t>(column));
  };
  const std::uint8_t *corners[4] = {texel(left, top), texel(right, top), texel(left, bottom),
                                    texel(right, bottom)};
  std::array<float, 4> out{};
  for (std::size_t at = 0; at < out.size(); ++at) {
    const auto value = [&](int corner) {
      return static_cast<float>(corners[corner][at]);
    };
    const float above = value(0) + (value(1) - value(0)) * across;
    const float below = value(2) + (value(3) - value(2)) * across;
    out[at] = above + (below - above) * down;
  }
  return out;
}

} // namespace

void SoftCanvas::clear(int width, int height) {
  image_.width = width;
  image_.height = height;
  image_.pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
  for (std::size_t alpha = 3; alpha < image_.pixels.size(); alpha += 4) {
    image_.pixels[alpha] = 255;
  }
  clip_none();
}

void SoftCanvas::clip_none() {
  clip_ = Rml::Rectanglei::FromSize({image_.width, image_.height});
}

void SoftCanvas::clip(Rml::Rectanglei region) {
  const auto all = Rml::Rectanglei::FromSize({image_.width, image_.height});
  clip_ = region.Valid() ? region.IntersectIfValid(all) : all;
}

void SoftCanvas::draw(const std::vector<Rml::Vertex> &vertices, const std::vector<int> &indices,
                      Rml::Vector2f translation, const SoftImage *image) {
  const auto corner = [&](std::size_t at) {
    const Rml::Vertex &vertex = vertices[static_cast<std::size_t>(indices[at])];
    Corner out;
    out.x = vertex.position.x + translation.x;
    out.y = vertex.position.y + translation.y;
    out.value[0] = vertex.colour.red;
    out.value[1] = vertex.colour.green;
    out.value[2] = vertex.colour.blue;
    out.value[3] = vertex.colour.alpha;
    if (image != nullptr) {
      out.value[4] = vertex.tex_coord.x * static_cast<float>(image->width);
      out.value[5] = vertex.tex_coord.y * static_cast<float>(image->height);
    }
    return out;
  };
  for (std::size_t at = 0; at + 2 < indices.size(); at += 3) {
    triangle(corner(at), corner(at + 1), corner(at + 2), image);
  }
}

void SoftCanvas::triangle(const Corner &a, const Corner &b, const Corner &c,
                          const SoftImage *image) {
  const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
  if (area == 0.0F) {
    return;
  }
  // How much each value changes with a pixel across and a pixel down.
  float across[kValues];
  float down[kValues];
  for (std::size_t at = 0; at < kValues; ++at) {
    const float ab = b.value[at] - a.value[at];
    const float ac = c.value[at] - a.value[at];
    across[at] = (ab * (c.y - a.y) - ac * (b.y - a.y)) / area;
    down[at] = (ac * (b.x - a.x) - ab * (c.x - a.x)) / area;
  }
  const int first = std::max(clip_.Top(), first_past(std::min({a.y, b.y, c.y})));
  const int last = std::min(clip_.Bottom(), first_past(std::max({a.y, b.y, c.y})));
  for (int row = first; row < last; ++row) {
    const float y = static_cast<float>(row) + 0.5F;
    float left = INFINITY;
    float right = -INFINITY;
    for (const auto &[from, to] : {std::pair(&a, &b), std::pair(&b, &c), std::pair(&c, &a)}) {
      if ((from->y <= y) != (to->y <= y)) {
        const float x = crossing(*from, *to, y);
        left = std::min(left, x);
        right = std::max(right, x);
      }
    }
    if (left > right) {
      continue;
    }
    const int start = std::max(clip_.Left(), first_past(left));
    const int end = std::min(clip_.Right(), first_past(right));
    if (start >= end) {
      continue;
    }
    Corner at;
    for (std::size_t value = 0; value < kValues; ++value) {
      at.value[value] = a.value[value] + (static_cast<float>(start) + 0.5F - a.x) * across[value] +
                        (y - a.y) * down[value];
    }
    span({.row = row, .from = start, .to = end}, at, across, image);
  }
}

void SoftCanvas::span(const Span &run, const Corner &left, const float step[6],
                      const SoftImage *image) {
  std::uint8_t *pixel = image_.pixels.data() + 4 * (static_cast<std::size_t>(run.row) *
                                                        static_cast<std::size_t>(image_.width) +
                                                    static_cast<std::size_t>(run.from));
  const auto blend = [&pixel](const std::array<float, 4> &source) {
    const float kept = 1.0F - std::clamp(source[3], 0.0F, 255.0F) / 255.0F;
    for (std::size_t at = 0; at < source.size(); ++at) {
      pixel[at] = static_cast<std::uint8_t>(
          std::clamp(source[at] + static_cast<float>(pixel[at]) * kept + 0.5F, 0.0F, 255.0F));
    }
    pixel += 4;
  };
  for (int column = run.from; column < run.to; ++column) {
    const auto along = static_cast<float>(column - run.from);
    std::array<float, 4> source{};
    for (std::size_t at = 0; at < source.size(); ++at) {
      source[at] = left.value[at] + step[at] * along;
    }
    if (image != nullptr) {
      const std::array<float, 4> texel =
          sample(*image, {left.value[4] + step[4] * along, left.value[5] + step[5] * along});
      for (std::size_t at = 0; at < source.size(); ++at) {
        source[at] *= texel[at] / 255.0F;
      }
    }
    blend(source);
  }
}

SoftImage SoftCanvas::halved() const {
  SoftImage out;
  out.width = image_.width / 2;
  out.height = image_.height / 2;
  out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
  const std::size_t pitch = static_cast<std::size_t>(image_.width) * 4;
  std::uint8_t *to = out.pixels.data();
  for (int row = 0; row < out.height; ++row) {
    const std::uint8_t *from = image_.pixels.data() + 2 * static_cast<std::size_t>(row) * pitch;
    for (int column = 0; column < out.width; ++column, from += 8) {
      for (std::size_t at = 0; at < 4; ++at) {
        *to++ = static_cast<std::uint8_t>(
            (from[at] + from[at + 4] + from[at + pitch] + from[at + pitch + 4] + 2) / 4);
      }
    }
  }
  return out;
}

} // namespace setup_ui
