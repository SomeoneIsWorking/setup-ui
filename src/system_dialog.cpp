#include "setup_ui/system_dialog.h"

#include <SDL3/SDL.h>

#include <mutex>
#include <string_view>

namespace setup_ui {
namespace {

std::string utf8(const std::filesystem::path &path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

} // namespace

struct SystemDialog::Shared {
  // What SDL reads until it has answered.
  std::vector<DialogFilter> names;
  std::vector<SDL_DialogFileFilter> filters;
  std::string start;

  std::mutex mutex;
  Answer answer;

  static void SDLCALL answered(void *data, const char *const *chosen, int /*filter*/) {
    // Held by the call to SDL since it was made, whatever became of the dialog.
    const std::unique_ptr<std::shared_ptr<Shared>> held(
        static_cast<std::shared_ptr<Shared> *>(data));
    Shared &shared = **held;
    Answer answer;
    if (chosen == nullptr) {
      answer.state = State::Failed;
      answer.error = SDL_GetError();
    } else {
      for (; *chosen != nullptr; ++chosen) {
        // UTF-8 on every system.
        const std::string_view name = *chosen;
        // SDL names one empty file when zenity is closed without a choice.
        if (!name.empty()) {
          answer.paths.emplace_back(std::u8string(name.begin(), name.end()));
        }
      }
      answer.state = answer.paths.empty() ? State::Dismissed : State::Chosen;
    }
    const std::scoped_lock lock(shared.mutex);
    shared.answer = std::move(answer);
  }
};

SystemDialog::SystemDialog(const DialogRequest &request) : shared_(std::make_shared<Shared>()) {
  shared_->names = request.filters;
  for (const DialogFilter &filter : shared_->names) {
    shared_->filters.push_back({filter.name.c_str(), filter.endings.c_str()});
  }
  shared_->start = utf8(request.start);
  const char *start = shared_->start.empty() ? nullptr : shared_->start.c_str();
  // answered() takes it back.
  void *data = std::make_unique<std::shared_ptr<Shared>>(shared_).release();
  const SDL_PropertiesID how = SDL_CreateProperties();
  SDL_SetPointerProperty(how, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, request.window);
  SDL_SetStringProperty(how, SDL_PROP_FILE_DIALOG_LOCATION_STRING, start);
  if (!request.title.empty()) {
    SDL_SetStringProperty(how, SDL_PROP_FILE_DIALOG_TITLE_STRING, request.title.c_str());
  }
  SDL_FileDialogType type = SDL_FILEDIALOG_OPENFOLDER;
  if (request.kind != DialogRequest::Kind::Folder) {
    type = SDL_FILEDIALOG_OPENFILE;
    SDL_SetBooleanProperty(how, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN,
                           request.kind == DialogRequest::Kind::Files);
    if (!shared_->filters.empty()) {
      SDL_SetPointerProperty(how, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, shared_->filters.data());
      SDL_SetNumberProperty(how, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER,
                            static_cast<Sint64>(shared_->filters.size()));
    }
  }
  SDL_ShowFileDialogWithProperties(type, &Shared::answered, data, how);
  SDL_DestroyProperties(how);
}

SystemDialog::Answer SystemDialog::answer() const {
  const std::scoped_lock lock(shared_->mutex);
  return shared_->answer;
}

} // namespace setup_ui
