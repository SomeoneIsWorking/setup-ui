// The setup screen's own list of folders and files: its logic, then the page driven by a pad, the
// keys and the mouse. SETUP_UI_SHOTS names a folder for raw frames (tools/frame_png.py).
#include "file_list.h"
#include "setup_ui/setup_ui.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using setup_ui::DialogRequest;
using setup_ui::FileList;
using Kind = FileList::Row::Kind;
using Chosen = std::optional<std::vector<fs::path>>;

int g_failures = 0;

#define CHECK(condition)                                                                           \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);                    \
      ++g_failures;                                                                                \
    }                                                                                              \
  } while (0)

// Games/{Action,puzzle}, disc.CUE, game.chd, notes.txt, .hidden and many saves.
fs::path make_tree() {
  const fs::path root =
      fs::temp_directory_path() / ("setup-ui-chooser-" + std::to_string(SDL_rand(1000000000)));
  const fs::path games = root / "Games";
  fs::create_directories(games / "Action");
  fs::create_directories(games / "puzzle");
  fs::create_directories(games / ".hidden");
  for (const char *name : {"disc.CUE", "game.chd", "notes.txt", ".secret"}) {
    std::ofstream(games / name) << "x";
  }
  fs::create_directories(root / "Saves");
  constexpr int kSaves = 60;
  for (int i = 10; i < 10 + kSaves; ++i) {
    std::ofstream(root / "Saves" /
                  ("a rather long name of a save, number " + std::to_string(i) +
                   ", made to be wider than the whole of a narrow page (USA).sav"))
        << "x";
  }
  return root;
}

std::size_t row_of(const FileList &list, const std::string &name) {
  const auto found = std::ranges::find_if(list.rows(), [&](const FileList::Row &row) {
    return row.kind != Kind::Parent && row.path.filename() == name;
  });
  CHECK(found != list.rows().end());
  return static_cast<std::size_t>(found - list.rows().begin());
}

void test_a_folder(const fs::path &root) {
  FileList list(DialogRequest::Kind::Folder, {});
  list.enter(root / "Games");
  CHECK(list.folders() == 2 && list.files() == 3);
  CHECK(list.rows().front().kind == Kind::Take);
  CHECK(row_of(list, "Action") < row_of(list, "puzzle"));
  // Down from the last folder comes to the top: the files are only to see.
  list.move(-1, true);
  CHECK(list.selected() == row_of(list, "puzzle"));
  list.move(1, true);
  CHECK(list.selected() == 0);
  CHECK(!list.press(row_of(list, "notes.txt")) && list.folder() == root / "Games");

  CHECK(!list.press(row_of(list, "puzzle")) && list.folder() == root / "Games" / "puzzle");
  CHECK(list.take() == Chosen({root / "Games" / "puzzle"}));
  list.parent();
  CHECK(list.selected() == row_of(list, "puzzle"));

  list.enter(root / "not there");
  CHECK(list.unreadable());
  list.parent();
  CHECK(!list.unreadable() && list.folder() == root);
  list.enter("/");
  list.parent();
  CHECK(list.folder() == "/");
}

// As on Windows, where the game may lie on another drive than the one the list opens on.
void test_from_one_drive_to_another(const fs::path &root) {
  FileList list(DialogRequest::Kind::Folder, {}, [&] {
    return std::vector<fs::path>{"/", root / "Saves"};
  });
  list.enter("/");
  CHECK(list.rows()[1].kind == Kind::Parent);
  list.parent();
  CHECK(list.folder().empty() && !list.unreadable());
  CHECK(list.rows().size() == 2 && list.rows()[list.selected()].path == "/");
  // The drives together are no folder to take.
  CHECK(!list.take());
  CHECK(!list.press(1) && list.folder() == root / "Saves");
  CHECK(list.take() == Chosen({root / "Saves"}));
}

void test_one_file(const fs::path &root) {
  FileList list(DialogRequest::Kind::File, {{"Disc images", "chd;cue"}, {"All files", "*"}});
  list.enter(root / "Games");
  CHECK(list.files() == 2);
  CHECK(!list.take());
  CHECK(list.press(row_of(list, "disc.CUE")) == Chosen({root / "Games" / "disc.CUE"}));
  CHECK(list.next_filter() != nullptr && list.next_filter()->name == "All files");
  list.change_filter();
  CHECK(list.files() == 3);
  list.change_filter();
  CHECK(list.files() == 2);
}

void test_several_files(const fs::path &root) {
  FileList list(DialogRequest::Kind::Files, {});
  list.enter(root / "Games");
  CHECK(list.next_filter() == nullptr && list.files() == 3);
  CHECK(!list.press(row_of(list, "game.chd")));
  CHECK(list.rows().front().kind == Kind::Take && list.selected() == row_of(list, "game.chd"));
  CHECK(!list.press(row_of(list, "disc.CUE")));
  CHECK(list.press(0) == Chosen({root / "Games" / "disc.CUE", root / "Games" / "game.chd"}));
  CHECK(!list.press(row_of(list, "game.chd")));
  CHECK(!list.press(row_of(list, "disc.CUE")));
  CHECK(list.marked() == 0 && list.rows().front().kind == Kind::Parent);
  CHECK(!list.take());
}

struct Size {
  int width;
  int height;
  float ratio;
};

// The screen without a window, its log kept.
struct Page {
  std::vector<std::string> log;
  setup_ui::Session session;
  setup_ui::View view;

  static setup_ui::Config config() {
    setup_ui::Config config;
    config.title = "Game setup";
    config.files = {{.key = "game", .name = "", .label = "The game"}};
    config.placement = setup_ui::Placement::Adopt;
    return config;
  }
  setup_ui::ViewOptions options(const Size &size) {
    setup_ui::ViewOptions options;
    options.offscreen = true;
    options.width = size.width;
    options.height = size.height;
    options.density_ratio = size.ratio;
    options.log = [this](const std::string &line) {
      log.push_back(line);
    };
    return options;
  }
  explicit Page(const Size &size) : session(config(), {}, nullptr), view(session, options(size)) {
    const bool open = view.open();
    CHECK(open);
  }

  bool last(const std::string &start) const {
    return !log.empty() && log.back().starts_with(start);
  }
  void send(SDL_Event event) {
    view.handle_event(event);
    view.frame();
  }
  void button(SDL_GamepadButton button) {
    SDL_Event event{};
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.button = static_cast<Uint8>(button);
    send(event);
    event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    send(event);
  }
  void key(SDL_Keycode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = code;
    event.key.timestamp = SDL_GetTicksNS() + SDL_NS_PER_SECOND;
    send(event);
  }
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void click(float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.x = x;
    event.button.y = y;
    send(event);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    send(event);
  }
  void choose(DialogRequest request) {
    view.choose(std::move(request), "Where is the game?");
    view.frame();
    view.frame();
  }
  void shot(const std::string &name) {
    std::vector<std::uint32_t> pixels;
    int width = 0;
    int height = 0;
    CHECK(view.capture(pixels, width, height));
    const char *folder = std::getenv("SETUP_UI_SHOTS"); // NOLINT(concurrency-mt-unsafe)
    if (folder != nullptr) {
      std::ofstream(fs::path(folder) / (name + "-" + std::to_string(width) + "x" +
                                        std::to_string(height) + ".raw"),
                    std::ios::binary)
          .write(reinterpret_cast<const char *>(pixels.data()),
                 static_cast<std::streamsize>(pixels.size() * sizeof(std::uint32_t)));
    }
  }
};

void test_a_pad_alone(const fs::path &root) {
  Page page({.width = 1280, .height = 720, .ratio = 1.5F});
  page.button(SDL_GAMEPAD_BUTTON_SOUTH);
  CHECK(page.view.poll().size() == 1);
  page.choose({.kind = DialogRequest::Kind::File,
               .start = root / "Games",
               .filters = {{"Disc images", "chd;cue"}, {"All files", "*"}}});
  CHECK(page.view.choosing());
  CHECK(page.last("row .."));
  // Each row is told once, which an input test counts on.
  CHECK(std::ranges::count(page.log, "row ..") == 1);
  page.shot("file-pad");
  for (int i = 0; i < 3; ++i) {
    page.button(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  }
  CHECK(page.last("row disc.CUE"));
  page.button(SDL_GAMEPAD_BUTTON_BACK);
  CHECK(page.last("row .."));
  page.button(SDL_GAMEPAD_BUTTON_EAST);
  CHECK(page.last("row Games"));
  page.button(SDL_GAMEPAD_BUTTON_SOUTH);
  page.button(SDL_GAMEPAD_BUTTON_DPAD_UP);
  CHECK(page.last("row notes.txt"));
  page.button(SDL_GAMEPAD_BUTTON_SOUTH);
  CHECK(!page.view.choosing());
  CHECK(page.view.take_choice() == Chosen({root / "Games" / "notes.txt"}));
  CHECK(!page.view.take_choice());
  page.log.clear();
  // The next one opens where that one ended, unless the port says where.
  page.choose({.kind = DialogRequest::Kind::File});
  CHECK(std::ranges::find(page.log, "in " + (root / "Games").string() + " (2 folders, 3 files)") !=
        page.log.end());
  CHECK(page.last("row .."));
  page.button(SDL_GAMEPAD_BUTTON_EAST);
  page.button(SDL_GAMEPAD_BUTTON_NORTH);
  CHECK(page.view.take_choice() == Chosen(std::vector<fs::path>{}));
  page.log.clear();
  page.choose({.kind = DialogRequest::Kind::Folder});
  CHECK(std::ranges::find(page.log, "in " + root.string() + " (2 folders, 0 files)") !=
        page.log.end());
  page.button(SDL_GAMEPAD_BUTTON_NORTH);
  CHECK(page.view.take_choice().has_value());
  // The screen under it heard none of that, and answers again now.
  CHECK(page.view.poll().empty());
  page.button(SDL_GAMEPAD_BUTTON_EAST);
  CHECK(page.view.poll().size() == 1);

  // A port that has tried the system's window itself gets the list at once.
  page.log.clear();
  page.view.choose({.kind = DialogRequest::Kind::Folder}, "Where is the game?",
                   setup_ui::View::Way::OwnList);
  page.view.frame();
  CHECK(std::ranges::find(page.log, "the system's window") == page.log.end());
  CHECK(page.view.choosing());
  page.button(SDL_GAMEPAD_BUTTON_NORTH);
  CHECK(page.view.take_choice().has_value());

  // The stick goes on while it is held.
  page.choose({.kind = DialogRequest::Kind::Files, .start = root / "Saves"});
  const std::size_t before = page.log.size();
  SDL_Event stick{};
  stick.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
  stick.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTY;
  stick.gaxis.value = SDL_JOYSTICK_AXIS_MAX;
  page.send(stick);
  constexpr Uint32 kHeldMs = 600;
  SDL_Delay(kHeldMs);
  page.view.frame();
  stick.gaxis.value = 0;
  page.send(stick);
  CHECK(page.log.size() == before + 2);
  for (int i = 0; i < 4; ++i) {
    page.button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
  }
  page.button(SDL_GAMEPAD_BUTTON_SOUTH);
  page.button(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  page.button(SDL_GAMEPAD_BUTTON_SOUTH);
  page.shot("files-pad");
  page.button(SDL_GAMEPAD_BUTTON_START);
  const Chosen saves = page.view.take_choice();
  CHECK(saves && saves->size() == 2);
  page.choose({.kind = DialogRequest::Kind::Folder, .start = root});
  page.button(SDL_GAMEPAD_BUTTON_NORTH);
  CHECK(page.view.take_choice() == Chosen(std::vector<fs::path>{}));
}

void test_keys_and_the_mouse(const fs::path &root) {
  Page page({.width = 960, .height = 540, .ratio = 1.0F});
  page.choose({.kind = DialogRequest::Kind::Folder, .start = root / "Games"});
  page.shot("folder-keys");
  CHECK(page.last("row Use this folder"));
  page.key(SDLK_BACKSPACE);
  CHECK(page.last("row Games"));
  // The first row under the title and the path takes the folder.
  constexpr float kFirstRowX = 480.0F;
  constexpr float kFirstRowY = 100.0F;
  page.click(kFirstRowX, kFirstRowY);
  CHECK(page.view.take_choice() == Chosen({root}));

  page.choose({.kind = DialogRequest::Kind::Folder, .start = root});
  page.key(SDLK_ESCAPE);
  CHECK(page.view.take_choice() == Chosen(std::vector<fs::path>{}));
  CHECK(page.view.poll().empty());

  page.choose({.kind = DialogRequest::Kind::Folder, .start = root});
  SDL_Event close{};
  close.type = SDL_EVENT_QUIT;
  page.send(close);
  CHECK(page.view.take_choice() == Chosen(std::vector<fs::path>{}));
  CHECK(page.view.poll().size() == 1);
}

void test_a_phone_on_its_side(const fs::path &root) {
  Page page({.width = 2340, .height = 1080, .ratio = 3.0F});
  page.choose({.kind = DialogRequest::Kind::Files, .start = root / "Saves"});
  // A finger moves the rows and presses none.
  SDL_Event finger{};
  finger.type = SDL_EVENT_FINGER_DOWN;
  finger.tfinger.x = 0.5F;
  finger.tfinger.y = 0.6F;
  page.send(finger);
  finger.type = SDL_EVENT_FINGER_MOTION;
  finger.tfinger.y = 0.3F;
  finger.tfinger.dy = -0.3F;
  const std::size_t before = page.log.size();
  page.send(finger);
  finger.type = SDL_EVENT_FINGER_UP;
  page.send(finger);
  CHECK(page.log.size() == before);
  CHECK(page.view.choosing());
  page.shot("files-phone");
}

int run() {
  // As on a system without a file window; nothing opens on the desktop of whoever runs this.
  SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none");
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  const fs::path root = make_tree();
  test_a_folder(root);
  test_from_one_drive_to_another(root);
  test_one_file(root);
  test_several_files(root);
  test_a_pad_alone(root);
  test_keys_and_the_mouse(root);
  test_a_phone_on_its_side(root);
  fs::remove_all(root);
  if (g_failures == 0) {
    std::fputs("chooser: all passed\n", stdout);
  }
  return g_failures == 0 ? 0 : 1;
}

} // namespace

int main() {
  try {
    return run();
  } catch (const std::exception &error) {
    std::fprintf(stderr, "FAILED: %s\n", error.what());
    return 1;
  }
}
