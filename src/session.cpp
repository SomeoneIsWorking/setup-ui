// session.cpp — staged setup state shared by every consumer.
//
// The session owns: which requirements are present, where the chosen bytes are
// staged, when the consumer's validator runs, and the wording the screen
// shows. It never decides whether a file is the right one — that is the
// consumer's Validator — and it never opens a picker.
#include "setup_ui/setup_ui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <random>
#include <string_view>
#include <system_error>

namespace setup_ui {
namespace {

std::string random_suffix() {
  static constexpr char kAlphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
  std::random_device device;
  std::seed_seq sequence{device(), device(), device(), device()};
  std::mt19937 engine(sequence);
  std::uniform_int_distribution<std::size_t> pick(0, sizeof kAlphabet - 2);
  std::string suffix;
  for (int index = 0; index < 8; ++index) {
    suffix.push_back(kAlphabet[pick(engine)]);
  }
  return suffix;
}

// Whether `name` ends in one of `extensions`, whatever its capitals.
bool has_extension(const std::string &name, const std::vector<std::string> &extensions) {
  return std::any_of(extensions.begin(), extensions.end(), [&](const std::string &extension) {
    return name.size() > extension.size() &&
           std::equal(extension.rbegin(), extension.rend(), name.rbegin(),
                      [](char expected, char actual) {
                        return expected == std::tolower(static_cast<unsigned char>(actual));
                      });
  });
}

} // namespace

struct Session::Impl {
  Config config;
  SessionOptions options;
  Validator validator;
  std::vector<Entry> entries;
  std::vector<StagedFile> staged;
  Status status = Status::Collecting;
  std::string message;
  std::string staging;
  double progress = 0.0;
  std::string progress_text;
  Refusal refusal;
  bool validated = false;
  bool selection_refused = false;

  const FileSpec *spec_for_name(const std::string &name) const {
    for (const FileSpec &spec : config.files) {
      if (spec.name == name) {
        return &spec;
      }
    }
    return nullptr;
  }

  // The requirement a selected file meets, or null with the reason.
  const FileSpec *spec_for_file(const std::filesystem::path &path, std::string &reason) const {
    if (!config.identify) {
      const std::string name = path.filename().string();
      const FileSpec *spec = spec_for_name(name);
      if (spec == nullptr) {
        reason = "the selection contains a file that is not part of the set: " + name;
      }
      return spec;
    }
    const std::string key = config.identify(path, reason);
    const auto found =
        std::find_if(config.files.begin(), config.files.end(), [&](const FileSpec &spec) {
          return spec.key == key;
        });
    return found == config.files.end() ? nullptr : &*found;
  }

  // The single unnamed requirement, when the port asks for one selection it
  // judges itself rather than a set of exactly-named files.
  const FileSpec *catch_all_spec() const {
    if (config.files.size() != 1 || !config.files.front().name.empty()) {
      return nullptr;
    }
    return &config.files.front();
  }

  bool ensure_staging() {
    // Nothing is copied when the player's own location is adopted, so no
    // private directory is created for it either.
    if (config.placement == Placement::Adopt || !staging.empty()) {
      return true;
    }
    std::error_code status_code;
    std::filesystem::create_directories(options.staging_root, status_code);
    if (status_code) {
      message = "The setup area could not be created: " + status_code.message();
      return false;
    }
    const std::filesystem::path candidate = options.staging_root / ("setup-" + random_suffix());
    std::filesystem::create_directories(candidate, status_code);
    if (status_code) {
      message = "The setup area could not be created: " + status_code.message();
      return false;
    }
    staging = candidate.string();
    return true;
  }

  // Makes one chosen path available to the validator, by the config's
  // placement: a private copy, or the player's own location as it stands.
  bool place_file(const FileSpec &spec, const std::filesystem::path &source, bool is_archive,
                  std::string &error) {
    if (config.placement == Placement::Adopt) {
      return adopt_file(spec, source, is_archive, error);
    }
    return copy_into_staging(spec, source, is_archive, error);
  }

  // Takes the player's location as it stands. A directory is the normal case
  // for a port whose game files are an existing install, so it is accepted
  // here and its size reported as zero; what the location must contain is the
  // consumer's Validator to judge.
  bool adopt_file(const FileSpec &spec, const std::filesystem::path &source, bool is_archive,
                  std::string &error) {
    std::error_code status_code;
    const bool directory = std::filesystem::is_directory(source, status_code);
    if (!directory && !std::filesystem::is_regular_file(source, status_code)) {
      error = "the selected location could not be read";
      return false;
    }
    std::uintmax_t size = 0;
    if (!directory) {
      const auto measured = std::filesystem::file_size(source, status_code);
      size = status_code ? 0 : measured;
    }
    staged.push_back(StagedFile{spec, source, size, is_archive});
    return true;
  }

  // Copies one chosen file into the private staging directory.
  bool copy_into_staging(const FileSpec &spec, const std::filesystem::path &source, bool is_archive,
                         std::string &error) {
    std::error_code status_code;
    const auto size = std::filesystem::file_size(source, status_code);
    if (status_code || !std::filesystem::is_regular_file(source, status_code)) {
      error = "the selected file could not be read";
      return false;
    }
    if (size > options.max_file_bytes) {
      error = "the selected file is larger than this setup accepts";
      return false;
    }
    const std::string leaf = is_archive ? ("archive-" + random_suffix() + ".zip") : spec.name;
    const std::filesystem::path target = std::filesystem::path(staging) / leaf;
    std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing,
                               status_code);
    if (status_code) {
      error = "the selected file could not be copied: " + status_code.message();
      return false;
    }
    staged.push_back(StagedFile{spec, target, size, is_archive});
    return true;
  }

  void refresh_ready() {
    const std::size_t required = config.files.size();
    std::size_t provided = 0;
    // An archive stands in for the complete set.
    if (std::any_of(staged.begin(), staged.end(), [](const StagedFile &file) {
          return file.is_archive;
        })) {
      provided = required;
    } else {
      for (const Entry &entry : entries) {
        provided += entry.provided ? 1U : 0U;
      }
    }
    if (provided >= required && required != 0) {
      status = status == Status::Accepted ? Status::Accepted : Status::Ready;
      message.clear();
      return;
    }
    // A partial selection is not a failure: the player still has rows to fill,
    // so the screen says which ones instead of leaving them to notice.
    if (provided != 0) {
      std::string missing;
      for (const Entry &entry : entries) {
        if (entry.provided) {
          continue;
        }
        missing += (missing.empty() ? "" : ", ") + entry.spec.name;
      }
      message = missing.empty() ? std::string{} : "Still needed: " + missing;
    } else {
      message.clear();
    }
  }

  void apply_staged_to_entries() {
    for (Entry &entry : entries) {
      entry.provided = false;
      entry.size = 0;
    }
    for (const StagedFile &file : staged) {
      if (file.is_archive) {
        continue;
      }
      for (Entry &entry : entries) {
        if (entry.spec.key == file.spec.key) {
          entry.provided = true;
          entry.size = file.size;
        }
      }
    }
  }
};

Session::Session(Config config, SessionOptions options, Validator validator)
    : impl_(std::make_unique<Impl>()) {
  impl_->config = std::move(config);
  impl_->options = std::move(options);
  impl_->validator = std::move(validator);
  for (const FileSpec &spec : impl_->config.files) {
    impl_->entries.push_back(Entry{spec, false, 0});
  }
}

Session::~Session() {
  if (!impl_->staging.empty()) {
    std::error_code status_code;
    std::filesystem::remove_all(impl_->staging, status_code);
  }
}

std::size_t Session::add_selected(const std::vector<std::filesystem::path> &paths,
                                  std::string &error) {
  error.clear();
  impl_->selection_refused = false;
  impl_->refusal = {};
  if (paths.empty()) {
    error = "no files were selected";
    return 0;
  }
  if (impl_->status == Status::Rejected) {
    reset();
  }
  if (!impl_->ensure_staging()) {
    error = impl_->message;
    return 0;
  }
  // A port that asks for one selection it judges itself takes whatever was
  // chosen, and each new choice replaces the last.
  if (const FileSpec *any = impl_->catch_all_spec(); any != nullptr) {
    if (paths.size() != 1) {
      error = "choose a single file or folder";
      return 0;
    }
    const FileSpec spec = *any;
    reset();
    if (!impl_->ensure_staging()) {
      error = impl_->message;
      return 0;
    }
    if (!impl_->place_file(spec, paths.front(), false, error)) {
      return 0;
    }
    impl_->apply_staged_to_entries();
    impl_->refresh_ready();
    return 1;
  }
  // One archive replaces the whole set; otherwise every selection must meet a
  // requirement.
  if (impl_->config.accepts_archive && paths.size() == 1) {
    const std::string name = paths.front().filename().string();
    if (has_extension(name, impl_->config.archive_extensions)) {
      reset();
      if (!impl_->ensure_staging()) {
        error = impl_->message;
        return 0;
      }
      FileSpec archive_spec{"archive", name, name};
      if (!impl_->place_file(archive_spec, paths.front(), true, error)) {
        return 0;
      }
      impl_->status = Status::Ready;
      impl_->message.clear();
      return 1;
    }
  }
  std::size_t added = 0;
  for (const std::filesystem::path &path : paths) {
    std::string reason;
    const FileSpec *spec = impl_->spec_for_file(path, reason);
    if (spec == nullptr) {
      if (error.empty()) {
        error = std::move(reason);
      }
      continue;
    }
    const bool duplicate =
        std::any_of(impl_->staged.begin(), impl_->staged.end(), [&](const StagedFile &file) {
          return !file.is_archive && file.spec.key == spec->key;
        });
    if (duplicate) {
      continue;
    }
    std::string copy_error;
    if (!impl_->place_file(*spec, path, false, copy_error)) {
      if (error.empty()) {
        error = copy_error;
      }
      continue;
    }
    ++added;
  }
  impl_->apply_staged_to_entries();
  impl_->refresh_ready();
  if (impl_->status == Status::Collecting) {
    // The screen says why a file was refused and what is still missing.
    if (!error.empty()) {
      impl_->selection_refused = true;
      set_progress(0.0);
      impl_->message = impl_->message.empty() ? error : error + "\n" + impl_->message;
    }
    error = impl_->message;
  }
  return added;
}

void Session::refuse(const std::string &reason, Refusal look) {
  impl_->refusal = std::move(look);
  if (reason.empty() || impl_->status == Status::Accepted) {
    return;
  }
  if (impl_->status == Status::Collecting) {
    impl_->refresh_ready();
  }
  impl_->selection_refused = true;
  const bool missing = impl_->status == Status::Collecting && !impl_->message.empty();
  impl_->message = missing ? reason + "\n" + impl_->message : reason;
}

void Session::discard_stale_staging(const std::filesystem::path &staging_root) {
  std::error_code status_code;
  std::filesystem::directory_iterator entries(staging_root, status_code);
  if (status_code) {
    return;
  }
  for (const std::filesystem::directory_entry &entry : entries) {
    const std::string name = entry.path().filename().string();
    if (name.rfind("setup-", 0) == 0) {
      std::error_code remove_code;
      std::filesystem::remove_all(entry.path(), remove_code);
    }
  }
}

void Session::reset() {
  if (!impl_->staging.empty()) {
    std::error_code status_code;
    std::filesystem::remove_all(impl_->staging, status_code);
  }
  impl_->staging.clear();
  impl_->staged.clear();
  impl_->validated = false;
  impl_->selection_refused = false;
  impl_->refusal = {};
  impl_->status = Status::Collecting;
  impl_->message.clear();
  set_progress(0.0);
  impl_->apply_staged_to_entries();
}

void Session::validate_if_ready() {
  if (impl_->status != Status::Ready || impl_->validated) {
    return;
  }
  if (impl_->config.files.empty() && impl_->staged.empty()) {
    return;
  }
  impl_->validated = true;
  if (!impl_->validator) {
    impl_->status = Status::Accepted;
    return;
  }
  std::string verdict = impl_->validator(impl_->staged);
  if (verdict.empty()) {
    impl_->status = Status::Accepted;
    impl_->message = impl_->config.accepted_message;
    return;
  }
  // A rejected set stays staged so its rows remain visible; the player can
  // choose again, which discards it.
  impl_->status = Status::Rejected;
  impl_->message = std::move(verdict);
  impl_->validated = false;
}

void Session::reword(Config words) {
  Config &config = impl_->config;
  words.files = std::move(config.files);
  words.accepts_archive = config.accepts_archive;
  words.archive_extensions = std::move(config.archive_extensions);
  words.placement = config.placement;
  words.identify = std::move(config.identify);
  config = std::move(words);
}

const Config &Session::config() const {
  return impl_->config;
}

const std::vector<Entry> &Session::entries() const {
  return impl_->entries;
}

Status Session::status() const {
  return impl_->status;
}

const std::string &Session::message() const {
  return impl_->message;
}

const Refusal &Session::refusal() const {
  return impl_->refusal;
}

bool Session::selection_refused() const {
  return impl_->selection_refused;
}

double Session::progress() const {
  return impl_->progress;
}

void Session::set_progress(double fraction, std::string text) {
  impl_->progress = std::clamp(fraction, 0.0, 1.0);
  impl_->progress_text = std::move(text);
}

const std::string &Session::progress_text() const {
  return impl_->progress_text;
}

const std::string &Session::staging_directory() const {
  return impl_->staging;
}

} // namespace setup_ui
