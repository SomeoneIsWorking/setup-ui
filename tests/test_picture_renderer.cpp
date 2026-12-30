// A context drawn into a picture that a program without an SDL window lays over its own.
#include "setup_ui/picture_renderer.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/SystemInterface.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(condition)                                                                           \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);                    \
      ++g_failures;                                                                                \
    }                                                                                              \
  } while (0)

using Pixel = std::array<int, 4>;

Pixel at(const setup_ui::PictureRenderer::Picture &picture, int x, int y) {
  const std::uint8_t *pixel =
      picture.pixels + static_cast<std::ptrdiff_t>(4 * (y * picture.width + x));
  return {pixel[0], pixel[1], pixel[2], pixel[3]};
}

// `body` in a context of 40x40 that is drawn `factor` times as large.
struct Page {
  Rml::Context *context;

  Page(const std::string &body, int factor)
      : context(Rml::CreateContext("page", {40 * factor, 40 * factor})) {
    context->SetDensityIndependentPixelRatio(static_cast<float>(factor));
    Rml::ElementDocument *document = context->LoadDocumentFromMemory(
        "<rml><head><style>body { width: 100%; height: 100%; } div, img { display: block; "
        "position: absolute; }</style></head><body>" +
        body + "</body></rml>");
    document->Show();
    context->Update();
  }
  ~Page() {
    Rml::RemoveContext("page");
  }
  Page(const Page &) = delete;
  Page &operator=(const Page &) = delete;
};

// Wrong here, and the game behind a half seen panel is too dark, or the panel has a dark rim.
void test_a_translucent_panel(setup_ui::PictureRenderer &renderer) {
  const Page page("<div style='left: 10dp; top: 10dp; width: 20dp; height: 20dp; "
                  "background-color: #ff000080;'/>",
                  1);
  const auto picture = renderer.draw(*page.context);
  CHECK(picture.width == 40 && picture.height == 40);
  CHECK((at(picture, 20, 20) == Pixel{128, 0, 0, 128}));
  CHECK((at(picture, 10, 10) == Pixel{128, 0, 0, 128}));
  CHECK((at(picture, 29, 29) == Pixel{128, 0, 0, 128}));
  CHECK((at(picture, 9, 10) == Pixel{0, 0, 0, 0}));
  CHECK((at(picture, 30, 29) == Pixel{0, 0, 0, 0}));
}

// Half a pixel of a panel is half as much of it, in its alpha too.
void test_twice_as_fine(setup_ui::PictureRenderer &renderer) {
  const Page page("<div style='left: 10.5dp; top: 10dp; width: 20dp; height: 20dp; "
                  "background-color: #ff000080;'/>",
                  2);
  const auto picture = renderer.draw(*page.context, 2);
  CHECK(picture.width == 40 && picture.height == 40);
  CHECK((at(picture, 20, 20) == Pixel{128, 0, 0, 128}));
  CHECK((at(picture, 10, 20) == Pixel{64, 0, 0, 64}));
  CHECK((at(picture, 9, 20) == Pixel{0, 0, 0, 0}));
}

// The loader's colours are straight, and get their alpha once.
void test_a_picture_of_the_loader(setup_ui::PictureRenderer &renderer) {
  const Page page("<img src='half' style='left: 0; top: 0; width: 8dp; height: 8dp;'/>", 1);
  const auto picture = renderer.draw(*page.context);
  CHECK((at(picture, 4, 4) == Pixel{100, 50, 0, 128}));
  CHECK((at(picture, 8, 4) == Pixel{0, 0, 0, 0}));
}

} // namespace

int main() {
  Rml::SystemInterface system;
  setup_ui::PictureRenderer renderer(
      [](const std::string &source, int &width, int &height, std::vector<std::uint8_t> &pixels) {
        width = 8;
        height = 8;
        for (int pixel = 0; pixel < width * height; ++pixel) {
          pixels.insert(pixels.end(), {200, 100, 0, 128});
        }
        return source == "half";
      });
  Rml::SetSystemInterface(&system);
  Rml::SetRenderInterface(&renderer);
  CHECK(Rml::Initialise());
  test_a_translucent_panel(renderer);
  test_twice_as_fine(renderer);
  test_a_picture_of_the_loader(renderer);
  Rml::Shutdown();
  if (g_failures == 0) {
    std::puts("test_picture_renderer: passed");
  }
  return g_failures == 0 ? 0 : 1;
}
