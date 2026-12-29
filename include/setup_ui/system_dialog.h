// system_dialog.h — a file or a folder chosen in the system's own window.
//
// Optional: the setup screen itself never opens one. The port keeps its event loop: it makes a
// SystemDialog, goes on polling its events (the answer comes through them on some systems, from
// another thread on others), and asks answer() each time round. Failed means that the system has
// no such window to show; only then does a port need a chooser of its own.
//
// On Linux SDL asks the desktop portal, then `zenity`; SDL_FILE_DIALOG_DRIVER=none in the
// environment turns both off, which keeps a test run from opening a window on somebody's desktop.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct SDL_Window;

namespace setup_ui {

struct DialogFilter {
  // What the player reads, such as "Disc image".
  std::string name;
  // Endings without the dot, such as "chd;cue;bin", or "*" for every file.
  std::string endings;
};

struct DialogRequest {
  enum class Kind : std::uint8_t { File, Files, Folder };
  Kind kind = Kind::File;
  // The window it belongs to, or none.
  SDL_Window *window = nullptr;
  // Where it opens; empty leaves that to the system.
  std::filesystem::path start = {};
  // For files only.
  std::vector<DialogFilter> filters = {};
  // The window's heading, where the system shows one; empty leaves it to the system.
  std::string title = {};
};

class SystemDialog {
public:
  // Opens the window. Called on the thread that polls the events. The dialog may be dropped before
  // the player has answered; the answer is then dropped too.
  explicit SystemDialog(const DialogRequest &request);

  enum class State : std::uint8_t {
    Open,
    Chosen,
    // Closed without a choice.
    Dismissed,
    // The system could not show it.
    Failed,
  };
  struct Answer {
    State state = State::Open;
    // What was chosen, for Chosen. Android names files as content:// addresses.
    std::vector<std::filesystem::path> paths;
    // Why not, for Failed.
    std::string error;
  };
  Answer answer() const;

private:
  struct Shared;
  std::shared_ptr<Shared> shared_;
};

} // namespace setup_ui
