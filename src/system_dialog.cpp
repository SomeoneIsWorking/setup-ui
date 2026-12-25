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
  if (request.kind == DialogRequest::Kind::Folder) {
    SDL_ShowOpenFolderDialog(&Shared::answered, data, request.window, start, false);
    return;
  }
  SDL_ShowOpenFileDialog(&Shared::answered, data, request.window,
                         shared_->filters.empty() ? nullptr : shared_->filters.data(),
                         static_cast<int>(shared_->filters.size()), start,
                         request.kind == DialogRequest::Kind::Files);
}

SystemDialog::Answer SystemDialog::answer() const {
  const std::scoped_lock lock(shared_->mutex);
  return shared_->answer;
}

} // namespace setup_ui
