// setup_ui.h — an in-app first-run setup screen for native game ports.
//
// A port that needs player-supplied files (disc images, ROMs, disk sets)
// shows this screen inside its own window instead of opening a browser or a
// system message box. The screen owns presentation and staged-file state; the
// consumer owns the platform's file picker, file identity, persistence, and
// the decision to start.
//
// Layout: Session holds what the title requires and what has been provided.
// View renders a Session through RmlUi (HTML/CSS-like markup) in an SDL3
// window and reports the player's requests back as events. A consumer loop
// looks like:
//
//   setup_ui::Session session(config, validator);
//   setup_ui::View view(session, view_options);
//   if (!view.open()) { ... }
//   while (view.running()) {
//     for (const auto &request : view.poll()) {
//       if (request.kind == setup_ui::RequestKind::Browse)
//         platform_picker([&](auto paths) { session.add_selected(paths); });
//     }
//     view.frame();
//   }
//
// Everything here runs on the thread that owns the SDL window.
#pragma once

#include "setup_ui/design.h"
#include "setup_ui/system_dialog.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Surface;
union SDL_Event;

namespace setup_ui {

// One required input, in the order the player should provide them.
struct FileSpec {
  std::string key; // stable identifier used by the consumer ("disk1")
  // Exact expected file name ("Disk.1"). An empty name makes this the port's
  // single requirement, satisfied by whichever one thing the player selects —
  // a ROM, a disc image, an original installer, an archive, or an existing
  // install directory — with the consumer's Validator deciding whether it is
  // the right one. A config that uses an empty name has exactly one FileSpec,
  // because there is nothing to tell two such selections apart by.
  std::string name;
  std::string label; // human-readable row label ("Game disc 1")
};

// Where a chosen selection is handed to the Validator.
enum class Placement : std::uint8_t {
  // Copy the bytes into this session's private staging directory first, so
  // the port holds a private, complete set however the player's copy was
  // reached. Regular files only, bounded by SessionOptions::max_file_bytes.
  Stage,
  // Hand the Validator the path the player chose, unchanged. A port whose
  // selection is a directory, or a file whose siblings are part of the
  // install, needs those surroundings: copying the chosen file on its own
  // would lose them. Nothing is copied and no byte bound is applied, so the
  // consumer owns every bound on what it reads from that location.
  Adopt,
};

// Recognises one selected file by what it holds instead of by its name. Returns
// the key of the FileSpec it satisfies, or an empty string with the reason in
// plain words, which the screen shows to the player.
using Identifier =
    std::function<std::string(const std::filesystem::path &path, std::string &reason)>;

// The words of the screen's own list of folders and files (View::choose).
struct ChooserText {
  std::string open = "Open";
  std::string up = "Up";
  std::string use_folder = "Use this folder";
  std::string use_files = "Use these files";
  std::string cancel = "Cancel";
  std::string unreadable = "This folder cannot be read";
  std::string drives = "Drives"; // over the list of them, on Windows
};

struct Config {
  std::string title;   // screen heading and window title
  std::string message; // one line under the heading
  std::string hint;    // small print under the choose button; may hold several lines
  std::string footer;  // small print at the bottom
  std::vector<FileSpec> files;
  bool accepts_archive = false; // one bounded archive standing in for a named set
  // The endings an archive's name may have, in small letters. The validator is
  // handed the file and must tell the kinds apart by what they hold.
  std::vector<std::string> archive_extensions = {".zip"};
  Placement placement = Placement::Stage;
  // When set, decides which requirement of a named set each selected file
  // meets, whatever the file is called. Unset, the file name must equal
  // FileSpec::name exactly.
  Identifier identify = nullptr;
  // The button that asks the consumer's picker to open. A port needing one
  // selection says so ("Choose the game files"); the plural default suits a
  // named set.
  std::string browse_label = "Choose files";
  // The button that asks again once something has been chosen.
  std::string again_label = "Choose different files";
  // Shown when the validator accepts the set, just before the port starts.
  std::string accepted_message = "Files accepted.";
  // Where the port keeps the player's saves and settings, in words, shown under the panel with a
  // button to change it (data_place.h; View::take_data_place_request). Empty shows neither.
  std::string data_place;
  std::string data_place_label = "Keep them somewhere else";
  ChooserText chooser;
  // The heading while the reason of a refusal, the accepted set or a copy is on the screen. Empty
  // keeps `title`.
  std::string refused_title;
  std::string accepted_title;
  std::string copying_title;
  // Takes the place of `message` during a copy.
  std::string copying_message;
  // A second way to go on, beside the choose button (View::take_second_request). Empty shows none.
  std::string second_label;
  // A button that dismisses the screen, for a port that opens it again from its own menus. Empty
  // leaves that to Esc, a pad's east button and the window.
  std::string cancel_label;
  // The switch that shows `hint` beside a refusal, and its words while it is shown.
  std::string details_label = "Show file details";
  std::string details_hide_label = "Hide file details";
};

// One required row as the screen shows it.
struct Entry {
  FileSpec spec;
  bool provided = false;
  std::uintmax_t size = 0;
};

enum class Status : std::uint8_t {
  Collecting, // waiting for the player to provide files
  Ready,      // every requirement is present; worth validating
  Rejected,   // the validator refused the set; message() says why
  Accepted,   // the validator accepted the set; the consumer may start
};

// The consumer's policy over a complete selected set. Called on the same
// thread that drives the View. Returns an empty string to accept, or a
// human-readable reason to reject. Each `path` is readable: under
// Placement::Stage it is this session's private copy, and under
// Placement::Adopt it is the location the player chose, which may be a
// directory.
struct StagedFile {
  FileSpec spec;
  std::filesystem::path path;
  std::uintmax_t size = 0; // bytes; zero for an adopted directory
  bool is_archive = false;
};
using Validator = std::function<std::string(const std::vector<StagedFile> &)>;

// Where staged uploads live. The consumer supplies a private directory; the
// session creates and cleans one child per attempt. Both are unused under
// Placement::Adopt, which copies nothing.
struct SessionOptions {
  std::filesystem::path staging_root;
  std::size_t max_file_bytes = 64ULL * 1024ULL * 1024ULL;
};

// How a refusal of the port's own is told apart from the others.
struct Refusal {
  std::string title; // its heading, instead of Config::refused_title
  std::string mark;  // a class of the title's own on the document's #screen while it stands
  // What the details switch shows beside it, instead of Config::hint. May hold several lines.
  std::string details;
};

class Session {
public:
  Session(Config config, SessionOptions options, Validator validator);
  ~Session();
  Session(const Session &) = delete;
  Session &operator=(const Session &) = delete;

  // Adds every selected file that meets a requirement, by exact name or by the
  // config's identify, plus
  // one archive when the config allows it; a config whose single FileSpec has
  // an empty name instead takes whatever one path was selected. Copies the
  // bytes into staging unless the config adopts the chosen location.
  // A set the validator refused is discarded first. Returns the count added;
  // `error` names the first rejection, and while the set is incomplete
  // message() carries the same words to the screen.
  std::size_t add_selected(const std::vector<std::filesystem::path> &paths, std::string &error);

  // Shows a reason of the port's own as a refusal, such as a picker that would not open. What has
  // been provided stays; the next selection or reset() takes the reason away.
  void refuse(const std::string &reason, Refusal look = {});
  const Refusal &refusal() const;

  // Removes staged state so the player can choose again.
  void reset();

  // The words from now on, for a port that asks in more than one step. What it needs, and how a
  // selection is judged, stay as they were given first.
  void reword(Config words);

  // Runs the validator when every requirement is present (idempotent per set).
  void validate_if_ready();

  const Config &config() const;
  const std::vector<Entry> &entries() const;
  Status status() const;
  const std::string &message() const; // rejection, what is missing, or completion text
  // The last selection held a file that was refused and the set is not complete, or the port
  // refused it (refuse()).
  bool selection_refused() const;
  double progress() const; // 0..1 bytes staged for the current copy
  // Consumer copy progress (0..1), with words under the bar ("1.86 GB of 3.00 GB"). Above zero the
  // screen shows the copy and no button; a refusal or reset() ends it.
  void set_progress(double fraction, std::string text = {});
  const std::string &progress_text() const;
  const std::string &staging_directory() const;

  // Removes the staging directories an earlier session left behind. A session
  // removes its own directory when it is destroyed, but a process that is
  // killed with the screen open (Android force-stop, a crash) never runs that
  // destructor, and a half-copied directory is never reusable.
  static void discard_stale_staging(const std::filesystem::path &staging_root);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

enum class RequestKind : std::uint8_t {
  Browse, // the player asked to choose files
  Start,  // the player confirmed a validated set
  Cancel, // the player dismissed the screen
};

struct Request {
  RequestKind kind;
};

struct ViewOptions {
  std::string window_title = "Setup";
  int width = 960;
  int height = 540;
  bool resizable = true;
  // Font used by the screen: a file, or the name of one in `design.files`.
  // Empty selects the first usable system font.
  std::string font_path;
  // Its bold face, for headings and the main button. Empty uses the one above.
  std::string bold_font_path;
  // dp ratio. Zero follows the host display scale (the normal case); a value
  // pins it, which is how a phone-sized screen is reproduced on a desktop for
  // verification.
  float density_ratio = 0.0F;
  // The window's icon, owned by the consumer and kept alive while the view is
  // open. Null leaves the platform default.
  SDL_Surface *icon = nullptr;
  // Render to an offscreen surface instead of a window. Used for exact-size
  // verification (a phone viewport larger than the build host's display) and
  // for hosts that present elsewhere.
  bool offscreen = false;
  // Draw with the consumer's renderer in the window it belongs to, for a port
  // that already has one open. The view then creates and destroys neither,
  // ignores the window fields above, and reads no events of its own: the
  // consumer's event loop hands each one to View::handle_event.
  SDL_Renderer *host_renderer = nullptr;
  // The title's own look, or its own document (design.h).
  Design design;
  // Told what View::choose does, a line each, for the port's log and its input tests.
  std::function<void(const std::string &line)> log = nullptr;
};

// The setup screen: an SDL3 window rendering a Session through RmlUi. Files
// dropped on the window go to Session::add_selected, as picked ones do.
class View {
public:
  View(Session &session, ViewOptions options);
  ~View();
  View(const View &) = delete;
  View &operator=(const View &) = delete;

  // Creates the window, renderer, and document. Returns false with
  // last_error() set when the platform cannot present the screen.
  bool open();
  void close();
  bool running() const noexcept;

  // Player requests since the last call.
  std::vector<Request> poll();
  // Whether the player asked to change where the data is kept since the last call: the config's
  // button, Tab or a gamepad's north button. Apart from Request, so that a port without the choice
  // has no kind to handle.
  bool take_data_place_request();
  // Whether the player asked for the config's second way since the last call, by its button.
  bool take_second_request();
  // Lets the player choose a file or a folder: in the system's own window, or, where it has none,
  // in a list on this screen that a gamepad alone can work, under `heading`. The request's window
  // may stay null; without a start it opens where the last one ended. The port goes on with its
  // loop; nothing pressed meanwhile is a Request, and closing the window gives up the choice.
  // OwnList goes to that list at once, for a port that has tried the system's window itself.
  enum class Way : std::uint8_t { SystemFirst, OwnList };
  void choose(DialogRequest request, std::string heading, Way way = Way::SystemFirst);
  bool choosing() const;
  // Once, when the player is done: what they chose, or an empty list when they gave up.
  std::optional<std::vector<std::filesystem::path>> take_choice();
  // Renders one frame and processes input. Cheap enough to call every frame.
  void frame();
  // One event of the consumer's own loop, for a view on a host renderer. A
  // gamepad's south button or Start asks what Return does: it presses the
  // lit button, which its stick or cross and the arrow keys move. Its east
  // button dismisses the screen.
  void handle_event(const SDL_Event &event);

  // Ends the loop after the consumer finished starting from an accepted set.
  void finish();

  const std::string &last_error() const noexcept;

  // Test seam: renders the current document into an ARGB8888 buffer of the
  // view's size without a window. Requires SDL video to be available.
  bool capture(std::vector<std::uint32_t> &pixels, int &width, int &height);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace setup_ui
