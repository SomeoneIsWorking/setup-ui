// file_list.h — what the setup screen's own chooser lists and what is picked in it: the folders of
// one place, then its files. Above the root of a drive it lists the drives. No window, no SDL.
#pragma once

#include "setup_ui/system_dialog.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace setup_ui {

class FileList {
public:
  struct Row {
    enum class Kind : std::uint8_t {
      Take, // takes the folder shown, or the files marked
      Parent,
      Folder,
      File,
      Plain, // a file where a folder is asked for: seen, never selected
    };
    Kind kind = Kind::Folder;
    // Empty for Take.
    std::filesystem::path path;
    bool marked = false;
  };

  using Drives = std::function<std::vector<std::filesystem::path>()>;

  // `drives` names the roots there are; without it, or where it names none, a root is the top.
  FileList(DialogRequest::Kind kind, std::vector<DialogFilter> filters, Drives drives = {});

  // Lists `folder`, or the drives for an empty one; one that cannot be read shows its parent alone.
  void enter(const std::filesystem::path &folder);
  // Empty while the drives are listed.
  const std::filesystem::path &folder() const;
  bool unreadable() const;
  const std::vector<Row> &rows() const;
  std::size_t folders() const;
  std::size_t files() const;

  std::size_t selected() const;
  // Past an end it goes on from the other one when `wrap`, else it stays at the end.
  void move(std::ptrdiff_t by, bool wrap);

  // What a press on the row does: opens a folder, marks or unmarks one of several files, or answers
  // with what is chosen.
  std::optional<std::vector<std::filesystem::path>> press(std::size_t row);
  // The folder shown, or the files marked; nothing where there is nothing to take.
  std::optional<std::vector<std::filesystem::path>> take() const;
  void parent();

  // The files' endings in use, and the ones the next filter() changes to; null without a choice.
  const DialogFilter *filter() const;
  const DialogFilter *next_filter() const;
  void change_filter();

  std::size_t marked() const;

private:
  // What lies above the folder shown: empty for the drives, nothing at the top.
  std::optional<std::filesystem::path> above() const;
  bool shown(const std::filesystem::path &file) const;
  std::size_t selectable() const;
  // The row that takes the files marked comes and goes with them.
  void keep_take_row();

  DialogRequest::Kind kind_;
  std::vector<DialogFilter> filters_;
  Drives drives_;
  std::size_t filter_ = 0;
  std::filesystem::path folder_;
  std::vector<Row> rows_;
  std::size_t folders_ = 0;
  std::size_t files_ = 0;
  std::size_t selected_ = 0;
  bool unreadable_ = false;
};

} // namespace setup_ui
