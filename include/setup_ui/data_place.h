// data_place.h — where a port keeps the player's saves and settings, and moving them.
//
// Three places, the first that applies: a folder beside the program (portable: it counts by being
// there), the folder the player chose, which a small file in the usual one names, and the usual
// one, the system's folder for this port.
//
// A port asks for current() before it opens anything. While it runs, its files there are open, so
// choose() only records a new place; the port starts itself again and settle(), called before
// current(), carries the files over. No window and no SDL here.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace setup_ui {

struct DataPlaces {
  // The folder the program is in; empty where nothing can be kept beside it (an AppImage, a macOS
  // app, an installed package).
  std::filesystem::path program;
  // The portable folder's name, in it.
  std::string portable_name = "user";
  // The system's folder for this port, made or not.
  std::filesystem::path usual;
  // The folder made for the data in one that holds other things.
  std::string folder_name;
  // A file or folder that is always there once the port has run, relative to its data: a chosen
  // folder with it is the port's own from before and is used as it is.
  std::filesystem::path marker;
};

class DataPlace {
public:
  explicit DataPlace(DataPlaces places);

  // The folder in use, made or not.
  std::filesystem::path current() const;
  // Whether that is the folder beside the program.
  bool portable() const;
  // The folder the player chose is not there: its drive is not connected. The port says so rather
  // than start with nothing in a new one.
  bool missing() const;
  // Leaves the chosen folder: the usual one is in use from now on.
  void forget() const;

  // Records that the data goes to the folder the player chose, from the next settle() on. The
  // program's folder itself means the portable folder in it; a folder with other things in it gets
  // one of ours. Returns why it cannot, in plain words, or an empty string.
  std::string choose(const std::filesystem::path &folder) const;
  // Whether a choice waits for settle().
  bool chosen() const;

  // Carries the data to the place chosen last, if any. On a failure everything stays where it was,
  // the choice is dropped, and the reason is returned.
  std::string settle() const;

private:
  std::filesystem::path beside() const;
  std::filesystem::path named() const;
  // The folder that holds a recorded choice.
  std::optional<std::filesystem::path> waiting() const;
  std::filesystem::path target(const std::filesystem::path &folder) const;
  void use(const std::filesystem::path &folder) const;

  DataPlaces places_;
};

} // namespace setup_ui
