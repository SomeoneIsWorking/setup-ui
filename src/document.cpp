#include "document.h"

#include "assets.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>

namespace setup_ui {
namespace {

using Colour = std::array<int, 3>;

constexpr Colour kNight = {10, 11, 16};
constexpr Colour kDefaultAccent = {90, 162, 255};

std::optional<Colour> parse(std::string_view text) {
  if (text.size() != 7 || text.front() != '#') {
    return std::nullopt;
  }
  Colour colour{};
  for (std::size_t at = 0; at < colour.size(); ++at) {
    const char *first = text.data() + 1 + 2 * at;
    const auto [end, error] = std::from_chars(first, first + 2, colour[at], 16);
    if (error != std::errc{} || end != first + 2) {
      return std::nullopt;
    }
  }
  return colour;
}

std::string text(const Colour &colour) {
  std::array<char, 8> out{};
  std::snprintf(out.data(), out.size(), "#%02x%02x%02x", colour[0], colour[1], colour[2]);
  return out.data();
}

// `share` hundredths of `a` in `b`.
Colour mix(const Colour &a, const Colour &b, int share) {
  Colour out{};
  for (std::size_t at = 0; at < out.size(); ++at) {
    out[at] = (a[at] * share + b[at] * (100 - share)) / 100;
  }
  return out;
}

void replace_all(std::string &in, std::string_view token, const std::string &with) {
  for (std::size_t at = in.find(token); at != std::string::npos;
       at = in.find(token, at + with.size())) {
    in.replace(at, token.size(), with);
  }
}

// The built-in stylesheet's colours all follow from the accent.
void dress(std::string &sheet, const std::string &accent) {
  const Colour colour = parse(accent).value_or(kDefaultAccent);
  const bool light = colour[0] * 299 + colour[1] * 587 + colour[2] * 114 > 128000;
  // The longer names first: one is the start of the other.
  replace_all(sheet, "@accent-hover", text(mix(colour, {255, 255, 255}, 84)));
  replace_all(sheet, "@accent-deep", text(mix(colour, kNight, 26)));
  replace_all(sheet, "@accent-ink", light ? text(mix(colour, {0, 0, 0}, 9)) : "#ffffff");
  replace_all(sheet, "@accent", text(colour));
  replace_all(sheet, "@night", text(kNight));
}

} // namespace

Document::Document(Design design) : design_(std::move(design)) {
  markup_ = design_.document.empty() ? assets::kDocumentRml : design_.document;
  stylesheet_ = design_.stylesheet;
  if (stylesheet_.empty()) {
    stylesheet_ = assets::kDocumentRcss;
    dress(stylesheet_, design_.accent);
  }
}

const std::string *Document::file(const std::string &name) const {
  if (name == "setup.rml") {
    return &markup_;
  }
  if (name == "setup.rcss") {
    return &stylesheet_;
  }
  for (const DesignFile &file : design_.files) {
    if (file.name == name) {
      return &file.bytes;
    }
  }
  return nullptr;
}

} // namespace setup_ui
