#include "file_list.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <system_error>
#include <utility>

namespace setup_ui {
namespace {

using Kind = FileList::Row::Kind;

std::string utf8(const std::filesystem::path &path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

// Capitals A to Z made small, which is all that endings and the order need.
std::string small(std::string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char letter) {
    return static_cast<char>(std::tolower(letter));
  });
  return text;
}

void sort_by_name(std::vector<std::filesystem::path> &paths) {
  std::ranges::sort(paths, {}, [](const std::filesystem::path &path) {
    std::string name = utf8(path.filename());
    return std::pair(small(name), name);
  });
}

} // namespace

FileList::FileList(DialogRequest::Kind kind, std::vector<DialogFilter> filters)
    : kind_(kind), filters_(std::move(filters)) {
}

void FileList::enter(const std::filesystem::path &folder) {
  const std::filesystem::path from = std::exchange(folder_, folder);
  rows_.clear();
  std::vector<std::filesystem::path> folders;
  std::vector<std::filesystem::path> files;
  std::error_code error;
  std::filesystem::directory_iterator entries(folder_, error);
  unreadable_ = static_cast<bool>(error);
  for (; !error && entries != std::filesystem::directory_iterator(); entries.increment(error)) {
    if (utf8(entries->path().filename()).starts_with('.')) {
      continue;
    }
    std::error_code status;
    if (entries->is_directory(status)) {
      folders.push_back(entries->path());
    } else if (shown(entries->path())) {
      files.push_back(entries->path());
    }
  }
  sort_by_name(folders);
  sort_by_name(files);
  folders_ = folders.size();
  files_ = files.size();
  if (kind_ == DialogRequest::Kind::Folder) {
    rows_.push_back({.kind = Kind::Take, .path = {}});
  }
  if (folder_.has_relative_path()) {
    rows_.push_back({.kind = Kind::Parent, .path = folder_.parent_path()});
  }
  for (std::filesystem::path &path : folders) {
    rows_.push_back({.kind = Kind::Folder, .path = std::move(path)});
  }
  const Kind file = kind_ == DialogRequest::Kind::Folder ? Kind::Plain : Kind::File;
  for (std::filesystem::path &path : files) {
    rows_.push_back({.kind = file, .path = std::move(path)});
  }
  // Going up lands on the folder just left.
  const auto back = std::ranges::find_if(rows_, [&](const Row &row) {
    return row.kind == Kind::Folder && row.path == from;
  });
  selected_ = back == rows_.end() ? 0 : static_cast<std::size_t>(back - rows_.begin());
}

const std::filesystem::path &FileList::folder() const {
  return folder_;
}

bool FileList::unreadable() const {
  return unreadable_;
}

const std::vector<FileList::Row> &FileList::rows() const {
  return rows_;
}

std::size_t FileList::folders() const {
  return folders_;
}

std::size_t FileList::files() const {
  return files_;
}

std::size_t FileList::selected() const {
  return selected_;
}

std::size_t FileList::selectable() const {
  return rows_.size() - (kind_ == DialogRequest::Kind::Folder ? files_ : 0);
}

void FileList::move(std::ptrdiff_t by, bool wrap) {
  const auto count = static_cast<std::ptrdiff_t>(selectable());
  if (count == 0) {
    return;
  }
  const std::ptrdiff_t to = static_cast<std::ptrdiff_t>(selected_) + by;
  selected_ = static_cast<std::size_t>(wrap ? ((to % count) + count) % count
                                            : std::clamp<std::ptrdiff_t>(to, 0, count - 1));
}

std::optional<std::vector<std::filesystem::path>> FileList::press(std::size_t row) {
  if (row >= selectable()) {
    return std::nullopt;
  }
  selected_ = row;
  switch (rows_[row].kind) {
  case Kind::Take:
    return take();
  case Kind::Parent:
  case Kind::Folder:
    enter(std::filesystem::path(rows_[row].path));
    break;
  case Kind::File:
    if (kind_ == DialogRequest::Kind::File) {
      return std::vector{rows_[row].path};
    }
    rows_[row].marked = !rows_[row].marked;
    keep_take_row();
    break;
  case Kind::Plain:
    break;
  }
  return std::nullopt;
}

void FileList::keep_take_row() {
  const bool there = !rows_.empty() && rows_.front().kind == Kind::Take;
  const bool wanted = marked() > 0;
  if (wanted && !there) {
    rows_.insert(rows_.begin(), Row{.kind = Kind::Take, .path = {}});
    ++selected_;
  } else if (!wanted && there) {
    rows_.erase(rows_.begin());
    --selected_;
  }
}

std::optional<std::vector<std::filesystem::path>> FileList::take() const {
  if (kind_ == DialogRequest::Kind::Folder) {
    return std::vector{folder_};
  }
  if (kind_ == DialogRequest::Kind::File || marked() == 0) {
    return std::nullopt;
  }
  std::vector<std::filesystem::path> chosen;
  for (const Row &row : rows_) {
    if (row.marked) {
      chosen.push_back(row.path);
    }
  }
  return chosen;
}

void FileList::parent() {
  if (folder_.has_relative_path()) {
    enter(folder_.parent_path());
  }
}

const DialogFilter *FileList::filter() const {
  return filters_.empty() ? nullptr : &filters_[filter_];
}

const DialogFilter *FileList::next_filter() const {
  return filters_.size() < 2 ? nullptr : &filters_[(filter_ + 1) % filters_.size()];
}

void FileList::change_filter() {
  if (filters_.size() < 2) {
    return;
  }
  filter_ = (filter_ + 1) % filters_.size();
  enter(std::filesystem::path(folder_));
}

std::size_t FileList::marked() const {
  return static_cast<std::size_t>(std::ranges::count(rows_, true, &Row::marked));
}

bool FileList::shown(const std::filesystem::path &file) const {
  if (kind_ == DialogRequest::Kind::Folder || filters_.empty()) {
    return true;
  }
  const std::string name = small(utf8(file.filename()));
  const std::string endings = small(filters_[filter_].endings);
  for (std::size_t start = 0; start <= endings.size();) {
    const std::size_t end = std::min(endings.find(';', start), endings.size());
    const std::string ending = endings.substr(start, end - start);
    if (ending == "*" || (!ending.empty() && name.ends_with("." + ending))) {
      return true;
    }
    start = end + 1;
  }
  return false;
}

} // namespace setup_ui
