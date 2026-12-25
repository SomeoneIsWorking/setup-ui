#include "setup_ui/data_place.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

// Which folder holds a port's data, and moving it: every way between the three places, a folder
// from before taken as it is, a move cut off half way, and one that fails.
namespace {

namespace fs = std::filesystem;

int g_failures = 0;

#define CHECK(condition)                                                                           \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);                    \
      ++g_failures;                                                                                \
    }                                                                                              \
  } while (0)

void write_file(const fs::path &path, const std::string &contents) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << contents;
}

std::string read_file(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A port in a folder of its own, played once: its data in the usual folder.
struct Port {
  fs::path root;
  setup_ui::DataPlaces places;

  explicit Port(const fs::path &where) : root(where) {
    fs::create_directories(root / "program");
    places.program = root / "program";
    places.usual = root / "system" / "port";
    places.folder_name = "Port data";
    places.marker = "settings.json";
    fill(places.usual, "mine");
  }

  static void fill(const fs::path &folder, const std::string &save) {
    write_file(folder / "settings.json", "{}");
    write_file(folder / "saves" / "slot \xC5\x81" / "one.sav", save);
  }

  setup_ui::DataPlace place() const {
    return setup_ui::DataPlace(places);
  }

  // Chooses and starts again; the place in use afterwards must be `expected`, with the save there.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void moves(const fs::path &chosen, const fs::path &expected) const {
    const fs::path from = place().current();
    CHECK(place().choose(chosen).empty());
    CHECK(place().chosen());
    CHECK(place().current() == from);
    CHECK(place().settle().empty());
    CHECK(!place().chosen());
    CHECK(place().current() == expected);
    CHECK(save(expected) == "mine");
    CHECK(!fs::exists(from / "saves"));
    CHECK(!fs::exists(expected / "data-moves-to.txt"));
    CHECK(!fs::exists(expected / "data-arriving.txt"));
  }

  static std::string save(const fs::path &folder) {
    return read_file(folder / "saves" / "slot \xC5\x81" / "one.sav");
  }
};

void test_every_way_between_the_places(const fs::path &root) {
  const Port port(root);
  CHECK(port.place().current() == port.places.usual);
  CHECK(port.place().settle().empty());
  const fs::path beside = port.places.program / "user";
  const fs::path empty = root / "an empty \xC4\xB1 folder";
  fs::create_directories(empty);
  write_file(root / "games" / "other.iso", "x");
  port.moves(port.places.program, beside);
  CHECK(port.place().portable());
  port.moves(empty, empty);
  CHECK(!fs::exists(beside));
  port.moves(root / "games", root / "games" / "Port data");
  CHECK(read_file(root / "games" / "other.iso") == "x");
  port.moves(port.places.usual, port.places.usual);
  port.moves(root / "games", root / "games" / "Port data");
  port.moves(port.places.program, beside);
}

void test_a_folder_beside_the_program_counts_by_being_there(const fs::path &root) {
  const Port port(root);
  fs::create_directories(port.places.program / "user");
  CHECK(port.place().current() == port.places.program / "user");
  setup_ui::DataPlaces fixed = port.places;
  fixed.program.clear();
  CHECK(setup_ui::DataPlace(fixed).current() == port.places.usual);
}

void test_data_from_before_is_used_as_it_is(const fs::path &root) {
  const Port port(root);
  Port::fill(root / "old", "old");
  CHECK(port.place().choose(root / "old").empty());
  CHECK(port.place().settle().empty());
  CHECK(port.place().current() == root / "old");
  CHECK(Port::save(root / "old") == "old");
  CHECK(Port::save(port.places.usual) == "mine");
}

void test_what_cannot_be_chosen(const fs::path &root) {
  const Port port(root);
  write_file(root / "games" / "Port data" / "other", "x");
  CHECK(!port.place().choose(root / "games").empty());
  CHECK(!port.place().choose(port.places.usual / "saves").empty());
  write_file(root / "a file", "x");
  CHECK(!port.place().choose(root / "a file" / "below").empty());
  CHECK(!port.place().chosen());
  CHECK(port.place().choose(port.places.usual).empty());
  CHECK(!port.place().chosen());
  // The last choice counts.
  CHECK(port.place().choose(port.places.program).empty());
  CHECK(port.place().choose(port.places.usual).empty());
  CHECK(!port.place().chosen());
}

void test_a_move_cut_off_is_finished(const fs::path &root) {
  const Port port(root);
  CHECK(port.place().choose(port.places.program).empty());
  // As far as one file into the portable folder, half written.
  const fs::path beside = port.places.program / "user";
  write_file(beside / "data-arriving.txt", "");
  write_file(beside / "saves" / "slot \xC5\x81" / "one.sav", "mi");
  CHECK(port.place().settle().empty());
  CHECK(port.place().current() == beside);
  CHECK(Port::save(beside) == "mine");
  CHECK(!fs::exists(port.places.usual / "saves"));
}

void test_a_failed_move_leaves_the_data(const fs::path &root) {
  const Port port(root);
  CHECK(port.place().choose(root / "gone").empty());
  // Taken by a file since.
  write_file(root / "gone", "x");
  CHECK(!port.place().settle().empty());
  CHECK(!port.place().chosen());
  CHECK(port.place().current() == port.places.usual);
  CHECK(Port::save(port.places.usual) == "mine");
}

void test_a_folder_that_is_gone_is_told(const fs::path &root) {
  const Port port(root);
  CHECK(!port.place().missing());
  CHECK(port.place().choose(root / "drive").empty());
  CHECK(port.place().settle().empty());
  CHECK(!port.place().missing());
  fs::rename(root / "drive", root / "unplugged");
  CHECK(port.place().missing());
  port.place().forget();
  CHECK(!port.place().missing());
  CHECK(port.place().current() == port.places.usual);
}

// A folder on another drive, where a rename cannot go: /dev/shm beside the disk or /tmp.
void test_to_another_drive(const fs::path &root) {
  const Port port(root);
  const fs::path drive = fs::path("/dev/shm") / ("setup-ui-place-" + std::to_string(::getpid()));
  std::error_code status;
  if (!fs::is_directory("/dev/shm", status)) {
    return;
  }
  port.moves(drive, drive);
  port.moves(port.places.usual, port.places.usual);
  CHECK(!fs::exists(drive));
  fs::remove_all(drive, status);
}

} // namespace

int main(int argc, char **argv) {
  const fs::path root = (argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path()) /
                        ("setup-ui-place-tests-" + std::to_string(::getpid()));
  test_every_way_between_the_places(root / "ways");
  test_a_folder_beside_the_program_counts_by_being_there(root / "beside");
  test_data_from_before_is_used_as_it_is(root / "before");
  test_what_cannot_be_chosen(root / "refused");
  test_a_move_cut_off_is_finished(root / "cut");
  test_a_failed_move_leaves_the_data(root / "failed");
  test_a_folder_that_is_gone_is_told(root / "gone");
  test_to_another_drive(root / "drive");
  std::error_code status;
  fs::remove_all(root, status);
  if (g_failures == 0) {
    std::fputs("all data place tests passed\n", stdout);
    return 0;
  }
  std::fprintf(stderr, "%d failure(s)\n", g_failures);
  return 1;
}
