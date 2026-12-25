// The system's file window, through SDL's own Linux path with a stand-in for `zenity`: no window
// opens. Elsewhere only the build is checked.
#include "setup_ui/system_dialog.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifdef __linux__
namespace {

namespace fs = std::filesystem;
using setup_ui::DialogRequest;
using setup_ui::SystemDialog;
using State = SystemDialog::State;

int failures = 0;

void check(bool holds, const char *what) {
  if (!holds) {
    std::cerr << "FAILED: " << what << '\n';
    ++failures;
  }
}

SystemDialog::Answer wait(const SystemDialog &dialog) {
  constexpr int kTries = 1000;
  constexpr Uint32 kStepMs = 10;
  for (int i = 0; i < kTries && dialog.answer().state == State::Open; ++i) {
    SDL_PumpEvents();
    SDL_Delay(kStepMs);
  }
  return dialog.answer();
}

void write(const fs::path &file, const std::string &text) {
  std::ofstream(file) << text;
}

std::string read(const fs::path &file) {
  std::ifstream in(file);
  return {std::istreambuf_iterator<char>(in), {}};
}

void test_no_window_to_show() {
  // First: SDL keeps a driver it has once found.
  SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none");
  const SystemDialog::Answer answer = wait(SystemDialog({.kind = DialogRequest::Kind::Folder}));
  check(answer.state == State::Failed, "a system without the window fails");
  check(!answer.error.empty(), "the failure says why");
}

void test_answers(const fs::path &dir) {
  SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "zenity");
  const fs::path folder = dir / u8"Łukasz's games";
  write(dir / "answer", folder.string() + "\n");
  SystemDialog::Answer answer =
      wait(SystemDialog({.kind = DialogRequest::Kind::Folder, .start = dir}));
  check(answer.state == State::Chosen && answer.paths.size() == 1 && answer.paths[0] == folder,
        "a folder outside ASCII comes back whole");
  check(read(dir / "asked").find("--directory") != std::string::npos, "a folder is asked for");

  write(dir / "asked", "");
  answer = wait(SystemDialog({.filters = {{.name = "Disc image", .endings = "chd;cue"}}}));
  check(answer.state == State::Chosen, "a file is chosen");
  check(read(dir / "asked").find("--directory") == std::string::npos, "a file is asked for");
  check(read(dir / "asked").find("Disc image") != std::string::npos, "the filter is shown");

  fs::remove(dir / "answer");
  answer = wait(SystemDialog({}));
  check(answer.state == State::Dismissed && answer.paths.empty(), "closing it chooses nothing");

  // SDL hands over what an empty line stands for: one name without a letter.
  write(dir / "answer", "\n");
  answer = wait(SystemDialog({}));
  check(answer.state == State::Dismissed && answer.paths.empty(), "an empty name is no choice");
}

void test_dropped_before_the_answer(const fs::path &dir) {
  write(dir / "answer", "/late\n");
  write(dir / "asked", "");
  {
    const SystemDialog dropped({});
  }
  check(wait(SystemDialog({})).state == State::Chosen, "a dropped dialog harms no later one");
}

int run() {
  std::string pattern = (fs::temp_directory_path() / "setup-ui-dialog-XXXXXX").string();
  if (mkdtemp(pattern.data()) == nullptr) {
    std::cerr << "no temporary folder\n";
    return 1;
  }
  const fs::path dir = pattern;
  write(dir / "zenity", "#!/bin/sh\necho \"$@\" >> '" + (dir / "asked").string() +
                            "'\n[ \"$1\" = --version ] && exit 0\ncat '" +
                            (dir / "answer").string() + "' 2>/dev/null || exit 1\n");
  fs::permissions(dir / "zenity", fs::perms::owner_all);
  const char *path = std::getenv("PATH"); // NOLINT(concurrency-mt-unsafe): one thread yet
  // NOLINTNEXTLINE(concurrency-mt-unsafe): one thread yet
  setenv("PATH", (dir.string() + ":" + (path != nullptr ? path : "")).c_str(), 1);
  test_no_window_to_show();
  test_answers(dir);
  test_dropped_before_the_answer(dir);
  fs::remove_all(dir);
  SDL_Quit();
  if (failures == 0) {
    std::cout << "system dialog: all passed\n";
  }
  return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
  try {
    return run();
  } catch (const std::exception &error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
}
#else
int main() {
  std::cout << "system dialog: built, tried on Linux only\n";
  return 0;
}
#endif
