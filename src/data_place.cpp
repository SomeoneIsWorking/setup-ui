// data_place.cpp — which folder holds the player's data, and its move to another.
//
// A move within one drive renames; to another it copies first and removes the old files last. The
// recorded choice leaves the old folder only once the new one is in use, so a move cut off half way
// is taken up again by the next settle().
#include "setup_ui/data_place.h"

#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

namespace setup_ui {
namespace {

namespace fs = std::filesystem;

// In the usual folder: the folder the player chose. In the folder in use: where its data goes next.
constexpr const char *kNamedFile = "data-folder.txt";
constexpr const char *kChoiceFile = "data-moves-to.txt";
// In the folder it goes to, while it is on its way there.
constexpr const char *kArrivingFile = "data-arriving.txt";

std::string utf8(const fs::path &path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

// The folder a file of ours names, or an empty path.
fs::path read_folder(const fs::path &file) {
  std::ifstream stream(file, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  const fs::path folder{std::u8string(text.begin(), text.end())};
  return folder.is_absolute() ? folder : fs::path{};
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the file, then what it says.
void write_folder(const fs::path &file, const fs::path &folder) {
  fs::create_directories(file.parent_path());
  const fs::path part = fs::path(file).concat(".part");
  {
    std::ofstream stream(part, std::ios::binary | std::ios::trunc);
    stream << utf8(folder) << '\n';
    stream.close();
    if (!stream) {
      throw fs::filesystem_error("cannot write", part, std::make_error_code(std::errc::io_error));
    }
  }
  fs::rename(part, file);
}

bool is_ours(const fs::path &entry) {
  const fs::path name = entry.filename();
  return name == kNamedFile || name == kChoiceFile || name == kArrivingFile;
}

// What a data folder holds, without the files that say where it is.
std::vector<fs::path> contents(const fs::path &folder) {
  std::vector<fs::path> entries;
  std::error_code status;
  for (const fs::directory_entry &entry : fs::directory_iterator(folder, status)) {
    if (!is_ours(entry.path())) {
      entries.push_back(entry.path());
    }
  }
  return entries;
}

bool same_folder(const fs::path &one, const fs::path &other) {
  std::error_code status;
  return fs::equivalent(one, other, status) || one.lexically_normal() == other.lexically_normal();
}

// Whether `inner` is in `outer`, at any depth.
bool inside(const fs::path &inner, const fs::path &outer) {
  std::error_code status;
  const fs::path base = fs::weakly_canonical(outer, status);
  for (fs::path at = fs::weakly_canonical(inner, status); at != at.parent_path();
       at = at.parent_path()) {
    if (at == base) {
      return true;
    }
  }
  return false;
}

// Whether every entry could be renamed into the folder; those that were are put back when not.
bool renamed(const std::vector<fs::path> &entries, const fs::path &folder) {
  for (std::size_t done = 0; done < entries.size(); ++done) {
    std::error_code status;
    fs::rename(entries[done], folder / entries[done].filename(), status);
    if (status) {
      while (done-- > 0) {
        fs::rename(folder / entries[done].filename(), entries[done]);
      }
      return false;
    }
  }
  return true;
}

void copied(const std::vector<fs::path> &entries, const fs::path &folder) {
  for (const fs::path &entry : entries) {
    fs::copy(entry, folder / entry.filename(),
             fs::copy_options::recursive | fs::copy_options::overwrite_existing |
                 fs::copy_options::copy_symlinks);
  }
}

} // namespace

DataPlace::DataPlace(DataPlaces places) : places_(std::move(places)) {
}

fs::path DataPlace::beside() const {
  return places_.program.empty() ? fs::path{} : places_.program / places_.portable_name;
}

fs::path DataPlace::named() const {
  return read_folder(places_.usual / kNamedFile);
}

bool DataPlace::portable() const {
  std::error_code status;
  return !places_.program.empty() && fs::is_directory(beside(), status);
}

fs::path DataPlace::current() const {
  if (portable()) {
    return beside();
  }
  const fs::path folder = named();
  return folder.empty() ? places_.usual : folder;
}

bool DataPlace::missing() const {
  std::error_code status;
  return !portable() && !named().empty() && !fs::is_directory(named(), status);
}

void DataPlace::forget() const {
  std::error_code status;
  fs::remove(places_.usual / kNamedFile, status);
}

std::optional<fs::path> DataPlace::waiting() const {
  // A move to beside the program that was cut off has made that folder already, so all are looked
  // at.
  for (const fs::path &folder : {beside(), named(), places_.usual}) {
    std::error_code status;
    if (!folder.empty() && fs::exists(folder / kChoiceFile, status)) {
      return folder;
    }
  }
  return std::nullopt;
}

bool DataPlace::chosen() const {
  return waiting().has_value();
}

fs::path DataPlace::target(const fs::path &folder) const {
  if (!places_.program.empty() && same_folder(folder, places_.program)) {
    return beside();
  }
  std::error_code status;
  const bool of_the_port = !places_.marker.empty() && fs::exists(folder / places_.marker, status);
  if (of_the_port || same_folder(folder, places_.usual) || same_folder(folder, current()) ||
      contents(folder).empty()) {
    return folder;
  }
  return folder / places_.folder_name;
}

std::string DataPlace::choose(const fs::path &folder) const {
  const fs::path from = current();
  try {
    if (const auto before = waiting()) {
      fs::remove(*before / kChoiceFile);
    }
    const fs::path to = target(fs::absolute(folder));
    if (same_folder(to, from)) {
      return {};
    }
    if (inside(to, from)) {
      return "That folder is inside the one in use now. Choose another.";
    }
    const bool used = !contents(to).empty();
    const bool of_the_port = !places_.marker.empty() && fs::exists(to / places_.marker);
    if (used && !of_the_port) {
      return "There is something else in " + utf8(to) + " already. Choose another folder.";
    }
    if (used && portable()) {
      return "Saves are there already, and this copy of the program keeps its own beside it.";
    }
    // Whether it can be written to is found out now, not after the restart.
    const bool made = !fs::exists(to);
    write_folder(to / kArrivingFile, to);
    fs::remove(to / kArrivingFile);
    if (made) {
      fs::remove(to);
    }
    write_folder(from / kChoiceFile, to);
    return {};
  } catch (const fs::filesystem_error &) {
    return "Nothing can be written to that folder. Choose another.";
  }
}

void DataPlace::use(const fs::path &folder) const {
  if (same_folder(folder, beside()) || same_folder(folder, places_.usual)) {
    fs::remove(places_.usual / kNamedFile);
  } else {
    write_folder(places_.usual / kNamedFile, folder);
  }
}

std::string DataPlace::settle() const {
  const std::optional<fs::path> from = waiting();
  if (!from) {
    return {};
  }
  const fs::path to = read_folder(*from / kChoiceFile);
  if (to.empty() || same_folder(to, *from)) {
    std::error_code status;
    fs::remove(*from / kChoiceFile, status);
    return "The folder chosen for the saves could not be read. They stay in " + utf8(*from) + ".";
  }
  const std::vector<fs::path> entries = contents(*from);
  // A folder of the port's own from before is used as it is, unless a copy of ours was cut off.
  const bool cut_off = fs::exists(to / kArrivingFile);
  const bool adopted = !cut_off && !contents(to).empty();
  const bool made = !fs::exists(to);
  try {
    if (!adopted) {
      write_folder(to / kArrivingFile, to);
      if (!renamed(entries, to)) {
        copied(entries, to);
      }
      fs::remove(to / kArrivingFile);
    }
    use(to);
  } catch (const fs::filesystem_error &error) {
    std::error_code status;
    if (!adopted) {
      for (const fs::path &entry : entries) {
        // Only what is still in the old folder too: a copy.
        if (fs::exists(entry, status)) {
          fs::remove_all(to / entry.filename(), status);
        }
      }
      fs::remove(to / kArrivingFile, status);
      if (made) {
        fs::remove(to, status);
      }
    }
    fs::remove(*from / kChoiceFile, status);
    return "The saves could not be moved to " + utf8(to) + " (" + error.code().message() +
           "). They stay in " + utf8(*from) + ".";
  }
  std::error_code status;
  if (!adopted) {
    for (const fs::path &entry : entries) {
      fs::remove_all(entry, status);
    }
  }
  fs::remove(*from / kChoiceFile, status);
  // Left empty it goes. The portable one must: it counts by being there.
  fs::remove(*from, status);
  if (same_folder(*from, beside()) && fs::exists(*from)) {
    // A file another program holds open could not go.
    fs::rename(*from, fs::path(*from).concat("-old"), status);
  }
  return {};
}

} // namespace setup_ui
