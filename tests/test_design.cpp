// A title's own look and document, the buttons a pad and a finger press, and the CPU's painter.
#include "setup_ui/setup_ui.h"
#include "soft_canvas.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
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

constexpr int kWidth = 800;
constexpr int kHeight = 500;

std::string png(std::uint32_t argb) {
  SDL_Surface *surface = SDL_CreateSurface(8, 8, SDL_PIXELFORMAT_ARGB8888);
  SDL_FillSurfaceRect(surface, nullptr, argb);
  SDL_IOStream *stream = SDL_IOFromDynamicMem();
  SDL_SavePNG_IO(surface, stream, false);
  std::string bytes(static_cast<std::size_t>(SDL_GetIOSize(stream)), '\0');
  SDL_SeekIO(stream, 0, SDL_IO_SEEK_SET);
  SDL_ReadIO(stream, bytes.data(), bytes.size());
  SDL_CloseIO(stream);
  SDL_DestroySurface(surface);
  return bytes;
}

setup_ui::Config config() {
  setup_ui::Config out;
  out.title = "Add your game";
  out.message = "Choose it.";
  out.hint = "The PC version.";
  out.second_label = "Use a folder";
  out.files = {{"game", "", "Your game"}};
  out.placement = setup_ui::Placement::Adopt;
  return out;
}

struct Screen {
  setup_ui::Session session;
  setup_ui::View view;
  std::vector<std::uint32_t> pixels;

  explicit Screen(setup_ui::Design design, setup_ui::Config words = config(), int height = kHeight)
      : session(std::move(words), {}, nullptr), view(session, options(std::move(design), height)) {
    CHECK(view.open());
    view.frame();
  }

  static setup_ui::ViewOptions options(setup_ui::Design design, int height) {
    setup_ui::ViewOptions out;
    out.design = std::move(design);
    out.offscreen = true;
    out.width = kWidth;
    out.height = height;
    return out;
  }

  std::uint32_t at(int x, int y) {
    int width = 0;
    int height = 0;
    view.frame();
    CHECK(view.capture(pixels, width, height));
    return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                  static_cast<std::size_t>(x)] &
           0xFFFFFFU;
  }

  void pad(SDL_GamepadButton button) {
    SDL_Event event{};
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.button = static_cast<Uint8>(button);
    view.handle_event(event);
    view.frame();
  }

  void finger(Uint32 type, SDL_FPoint at) {
    SDL_Event event{};
    event.type = type;
    event.tfinger.x = at.x / static_cast<float>(kWidth);
    event.tfinger.y = at.y / static_cast<float>(kHeight);
    view.handle_event(event);
    view.frame();
  }
};

void test_a_picture_fills_the_screen() {
  setup_ui::Design design;
  design.files = {{"sky.png", png(0xFF2040C0U)}};
  design.picture = "sky.png";
  Screen screen(design);
  CHECK(screen.at(2, 2) == 0x2040C0U);
  CHECK(screen.at(2, kHeight - 3) == 0x2040C0U);
  // Where the words stand it is darkened.
  CHECK((screen.at(kWidth - 3, 2) & 0xFFU) < 0x60U);
}

const char *kOwnDocument = R"(<rml><head><link type="text/rcss" href="setup.rcss"/></head><body>
<div id="screen"><button id="browse"/><button id="second"/><div id="card"/></div>
<div id="picker"/></body></rml>)";
const char *kOwnStyle = R"(
body { width: 100%; height: 100%; font-family: setup; }
#screen { display: block; width: 100%; height: 100%; background-color: #000080; }
#screen.refused { background-color: #800000; }
#screen.moved { background-color: #808000; }
#screen.copying { background-color: #008000; }
#card { display: block; position: absolute; left: 100dp; top: 100dp; width: 50dp; height: 50dp;
  decorator: image("card.png" fill); }
button { display: block; position: absolute; left: 300dp; width: 100dp; height: 40dp; }
#browse { top: 200dp; } #second { top: 300dp; }
button:focus-visible { background-color: #ffff00; })";

setup_ui::Design own_design() {
  setup_ui::Design design;
  design.document = kOwnDocument;
  design.stylesheet = kOwnStyle;
  design.files = {{"card.png", png(0xFFFF00FFU)}};
  return design;
}

void test_a_title_brings_its_own_document() {
  Screen screen(own_design());
  CHECK(screen.at(700, 400) == 0x000080U);
  CHECK(screen.at(125, 125) == 0xFF00FFU);
  screen.session.refuse("not this one");
  CHECK(screen.at(700, 400) == 0x800000U);
  screen.session.refuse("it is gone", {"Your disc isn't there", "moved"});
  CHECK(screen.at(700, 400) == 0x808000U);
  screen.session.refuse("not this one");
  CHECK(screen.at(700, 400) == 0x800000U);
  screen.session.set_progress(0.5);
  CHECK(screen.at(700, 400) == 0x008000U);
}

void test_a_pad_presses_the_lit_button() {
  Screen screen(own_design());
  CHECK(screen.at(395, 236) == 0x000080U);
  screen.pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  CHECK(screen.at(395, 336) == 0xFFFF00U);
  screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
  CHECK(screen.view.take_second_request());
  CHECK(!screen.view.take_second_request());
  CHECK(screen.view.poll().empty());
  screen.pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  CHECK(screen.at(395, 236) == 0xFFFF00U);
  screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
  CHECK(screen.view.poll().size() == 1);
  // A copy under way takes no press.
  screen.session.set_progress(0.5);
  screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
  CHECK(screen.view.poll().empty());
}

void test_a_finger_taps_or_drags() {
  {
    Screen tapped(own_design());
    tapped.finger(SDL_EVENT_FINGER_DOWN, {350, 320});
    tapped.finger(SDL_EVENT_FINGER_UP, {350, 320});
    CHECK(tapped.view.take_second_request());
  }

  setup_ui::Config words = config();
  for (int line = 0; line < 40; ++line) {
    words.hint += "\nanother line";
  }
  Screen dragged({}, words);
  const std::uint32_t before = dragged.at(0, 0);
  const std::vector<std::uint32_t> top = dragged.pixels;
  dragged.finger(SDL_EVENT_FINGER_DOWN, {400, 400});
  dragged.finger(SDL_EVENT_FINGER_MOTION, {400, 250});
  dragged.finger(SDL_EVENT_FINGER_UP, {400, 250});
  CHECK(dragged.at(0, 0) == before);
  CHECK(dragged.pixels != top);
  CHECK(dragged.view.poll().empty() && !dragged.view.take_second_request());
}

void test_a_refusal_brings_its_own_details() {
  Screen screen({});
  const auto opened = [&screen](const std::string &details) {
    screen.session.reset();
    screen.at(0, 0);
    screen.session.refuse("another version", {.details = details});
    screen.at(0, 0);
    screen.pad(SDL_GAMEPAD_BUTTON_DPAD_UP);
    screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
    screen.at(0, 0);
    return screen.pixels;
  };
  const std::vector<std::uint32_t> general = opened("");
  const std::vector<std::uint32_t> own = opened("CRC32 01234567");
  CHECK(own != general);
  CHECK(opened("") == general);
}

void test_a_second_step_has_its_own_words() {
  Screen screen({});
  screen.at(0, 0);
  const std::vector<std::uint32_t> first = screen.pixels;
  setup_ui::Config words = screen.session.config();
  const std::string before = std::exchange(words.browse_label, "Choose the ZIP");
  words.files.clear();
  screen.session.reword(words);
  screen.at(0, 0);
  CHECK(screen.pixels != first);
  CHECK(screen.session.config().files.size() == screen.session.entries().size());
  words.browse_label = before;
  screen.session.reword(words);
  screen.at(0, 0);
  CHECK(screen.pixels == first);
}

void test_details_open_beside_a_refusal() {
  Screen screen({});
  screen.session.refuse("another version");
  screen.at(0, 0);
  const std::vector<std::uint32_t> closed = screen.pixels;
  screen.pad(SDL_GAMEPAD_BUTTON_DPAD_UP);
  screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
  screen.at(0, 0);
  const std::vector<std::uint32_t> open = screen.pixels;
  CHECK(open != closed);
  screen.pad(SDL_GAMEPAD_BUTTON_SOUTH);
  screen.at(0, 0);
  CHECK(screen.pixels != open);
  CHECK(screen.view.poll().empty());
}

// Triangles that share an edge leave no gap and paint nothing twice, which a half seen fill shows.
void test_the_painter_joins_triangles() {
  setup_ui::SoftCanvas canvas;
  canvas.clear(97, 61);
  const Rml::ColourbPremultiplied half(100, 100, 100, 128);
  std::vector<Rml::Vertex> fan;
  for (const Rml::Vector2f at : {Rml::Vector2f(3.3F, 2.7F),
                                 {90.1F, 4.2F},
                                 {94.8F, 30.9F},
                                 {88.4F, 58.6F},
                                 {5.2F, 57.3F},
                                 {1.1F, 29.5F}}) {
    fan.push_back({at, half, {0.0F, 0.0F}});
  }
  canvas.draw(fan, {0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5}, {0.0F, 0.0F}, nullptr);
  const setup_ui::SoftImage &image = canvas.image();
  int wrong = 0;
  for (int row = 8; row < 54; ++row) {
    for (int column = 8; column < 86; ++column) {
      const std::size_t pixel = static_cast<std::size_t>(row * image.width + column) * 4;
      wrong += image.pixels[pixel] != 100 ? 1 : 0;
    }
  }
  CHECK(wrong == 0);
  CHECK(image.pixels[0] == 0);
}

} // namespace

int main() {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  test_a_picture_fills_the_screen();
  test_a_title_brings_its_own_document();
  test_a_pad_presses_the_lit_button();
  test_a_finger_taps_or_drags();
  test_details_open_beside_a_refusal();
  test_a_refusal_brings_its_own_details();
  test_a_second_step_has_its_own_words();
  test_the_painter_joins_triangles();
  if (g_failures == 0) {
    std::puts("test_design: passed");
  }
  return g_failures == 0 ? 0 : 1;
}
