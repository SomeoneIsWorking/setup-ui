// chooser.h — the page of the setup screen that lists folders and files, for a system without a
// file window. A pad alone works it, as do the keys, the mouse and a finger.
#pragma once

#include "file_list.h"
#include "setup_ui/setup_ui.h"

#include <RmlUi/Core/EventListener.h>
#include <SDL3/SDL_events.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Rml {
class Element;
class ElementDocument;
} // namespace Rml

namespace setup_ui {

class Chooser final : public Rml::EventListener {
public:
  using Log = std::function<void(const std::string &)>;

  // Shows the page in place of the setup screen's until it is destroyed.
  Chooser(Rml::ElementDocument &document, const DialogRequest &request, const std::string &heading,
          ChooserText text, Log log, bool pad);
  ~Chooser() override;
  Chooser(const Chooser &) = delete;
  Chooser &operator=(const Chooser &) = delete;

  // A press, a stick, the wheel or a finger; clicks come from the document.
  void handle_event(const SDL_Event &event, int pixel_height);
  void cancel();
  // Acts on what was pressed and lays the rows out again where that changed them. True when the
  // document has to be updated once more before it is drawn.
  bool update();
  // Once the player is done: what they chose, or nothing at all when they gave up.
  const std::optional<std::vector<std::filesystem::path>> &answer() const;
  // The folder on the page.
  const std::filesystem::path &folder() const;

  void ProcessEvent(Rml::Event &event) override;

private:
  enum class Act : std::uint8_t { None, Open, Parent, Take, Filter, Cancel };

  void key(const SDL_Event &event);
  void pad_button(const SDL_Event &event);
  void finger(const SDL_Event &event, int pixel_height);
  void hold(int way);
  void move(std::ptrdiff_t by, bool wrap);
  void scroll(std::ptrdiff_t rows);
  void act(Act act);
  void finish(std::vector<std::filesystem::path> chosen);
  void entered();
  void selected();
  // Which of the pad's or the keyboard's names the buttons show.
  void device(bool pad, SDL_JoystickID which);
  void build_rows();
  void build_buttons();
  void add_button(Act act, const std::string &key, const std::string &words);
  std::string row_text(const FileList::Row &row) const;
  // Where the list is, in words.
  std::string place() const;
  // `text` as it fits in `width` pixels of the element, its middle left out.
  std::string fitted(Rml::Element &element, const std::string &text, float width) const;

  Rml::ElementDocument &document_;
  ChooserText text_;
  Log log_;
  FileList list_;
  Rml::Element *screen_ = nullptr;
  Rml::Element *page_ = nullptr;
  Rml::Element *path_ = nullptr;
  Rml::Element *rows_ = nullptr;
  Rml::Element *buttons_ = nullptr;
  Rml::Element *count_ = nullptr;

  std::vector<Act> acts_;
  // The first row on the page, and how many there is room for.
  std::size_t first_ = 0;
  std::size_t room_ = 0;
  float width_ = 0.0F;
  bool changed_ = true;
  // A click seen while the document handed it out, acted on afterwards.
  std::optional<std::size_t> clicked_row_;
  Act clicked_ = Act::None;

  bool pad_ = false;
  SDL_JoystickID which_ = 0;
  // The way a pad's stick or cross is held, and when it steps again.
  int held_ = 0;
  std::uint64_t again_at_ = 0;
  // How far a finger has moved the rows since it last moved them by one, in pixels.
  float dragged_ = 0.0F;
  bool dragging_ = false;

  bool done_ = false;
  std::optional<std::vector<std::filesystem::path>> answer_;
};

} // namespace setup_ui
