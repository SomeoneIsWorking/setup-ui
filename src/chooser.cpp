#include "chooser.h"

#include "drives.h"
#include "markup.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace setup_ui {
namespace {

using Kind = FileList::Row::Kind;

constexpr std::ptrdiff_t kPage = 10;
constexpr std::uint64_t kRepeatDelayMs = 400;
constexpr std::uint64_t kRepeatMs = 70;
constexpr int kStickHeld = 16000;
constexpr int kStickLetGo = 10000;
constexpr std::string_view kElided = "...";
// The rows' height, as setup.rcss has it.
constexpr float kRowDp = 34.0F;

std::string utf8(const std::filesystem::path &path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

std::filesystem::path opening_folder(const std::filesystem::path &start) {
  std::error_code status;
  if (!start.empty() && std::filesystem::is_directory(start, status)) {
    return start;
  }
  if (!start.empty() && std::filesystem::is_directory(start.parent_path(), status)) {
    return start.parent_path();
  }
  const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
  if (home == nullptr) {
    return std::filesystem::current_path(status).root_path();
  }
  const std::string_view name = home;
  // It ends in a separator, and would then be its own parent.
  const std::filesystem::path path =
      std::filesystem::path(std::u8string(name.begin(), name.end())).lexically_normal();
  return path.has_filename() ? path : path.parent_path();
}

// What the pad itself has printed on the button.
std::string pad_label(SDL_JoystickID which, SDL_GamepadButton button) {
  SDL_Gamepad *pad = SDL_GetGamepadFromID(which);
  const SDL_GamepadButtonLabel label =
      pad != nullptr ? SDL_GetGamepadButtonLabel(pad, button)
                     : SDL_GetGamepadButtonLabelForType(SDL_GAMEPAD_TYPE_XBOXONE, button);
  switch (label) {
  case SDL_GAMEPAD_BUTTON_LABEL_A:
    return "A";
  case SDL_GAMEPAD_BUTTON_LABEL_B:
    return "B";
  case SDL_GAMEPAD_BUTTON_LABEL_X:
    return "X";
  case SDL_GAMEPAD_BUTTON_LABEL_Y:
    return "Y";
  case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
    return "Cross";
  case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
    return "Circle";
  case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
    return "Square";
  case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
    return "Triangle";
  default:
    return "?";
  }
}

} // namespace

Chooser::Chooser(Rml::ElementDocument &document, const DialogRequest &request,
                 const std::string &heading, ChooserText text, Log log, bool pad)
    : document_(document), text_(std::move(text)), log_(std::move(log)),
      list_(request.kind, request.filters, system_drives),
      screen_(document.GetElementById("screen")), page_(document.GetElementById("picker")),
      path_(document.GetElementById("picker-path")), rows_(document.GetElementById("picker-rows")),
      buttons_(document.GetElementById("picker-buttons")),
      count_(document.GetElementById("picker-count")), pad_(pad) {
  document.GetElementById("picker-title")->SetInnerRML(escape(heading));
  screen_->SetClass("away", true);
  page_->SetClass("shown", true);
  rows_->AddEventListener(Rml::EventId::Click, this);
  buttons_->AddEventListener(Rml::EventId::Click, this);
  list_.enter(opening_folder(request.start));
  entered();
}

Chooser::~Chooser() {
  rows_->RemoveEventListener(Rml::EventId::Click, this);
  buttons_->RemoveEventListener(Rml::EventId::Click, this);
  rows_->SetInnerRML("");
  buttons_->SetInnerRML("");
  page_->SetClass("shown", false);
  screen_->SetClass("away", false);
}

const std::optional<std::vector<std::filesystem::path>> &Chooser::answer() const {
  return answer_;
}

const std::filesystem::path &Chooser::folder() const {
  return list_.folder();
}

void Chooser::finish(std::vector<std::filesystem::path> chosen) {
  if (done_) {
    return;
  }
  done_ = true;
  log_(chosen.empty() ? "closed" : "took " + utf8(chosen.front()));
  answer_ = std::move(chosen);
}

void Chooser::cancel() {
  finish({});
}

void Chooser::entered() {
  first_ = 0;
  log_("in " + place() + " (" + std::to_string(list_.folders()) + " folders, " +
       std::to_string(list_.files()) + " files)");
  selected();
}

void Chooser::selected() {
  changed_ = true;
  if (!list_.rows().empty()) {
    log_("row " + row_text(list_.rows()[list_.selected()]));
  }
}

void Chooser::move(std::ptrdiff_t by, bool wrap) {
  const std::size_t before = list_.selected();
  list_.move(by, wrap);
  // The selected row stays in sight.
  first_ = std::min(first_, list_.selected());
  if (room_ > 0 && list_.selected() >= first_ + room_) {
    first_ = list_.selected() + 1 - room_;
  }
  changed_ = true;
  if (list_.selected() != before) {
    selected();
  }
}

void Chooser::scroll(std::ptrdiff_t rows) {
  const std::size_t count = list_.rows().size();
  const auto last = static_cast<std::ptrdiff_t>(count > room_ ? count - room_ : 0);
  first_ = static_cast<std::size_t>(
      std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(first_) + rows, 0, last));
  changed_ = true;
}

void Chooser::hold(int way) {
  if (way == held_) {
    return;
  }
  held_ = way;
  if (way != 0) {
    again_at_ = SDL_GetTicks() + kRepeatDelayMs;
    move(way, true);
  }
}

void Chooser::act(Act act) {
  const std::filesystem::path before = list_.folder();
  std::optional<std::vector<std::filesystem::path>> chosen;
  switch (act) {
  case Act::None:
    return;
  case Act::Open:
    chosen = list_.press(list_.selected());
    break;
  case Act::Parent:
    list_.parent();
    break;
  case Act::Take:
    chosen = list_.take();
    break;
  case Act::Filter:
    if (list_.next_filter() == nullptr) {
      return;
    }
    list_.change_filter();
    entered();
    return;
  case Act::Cancel:
    cancel();
    return;
  }
  changed_ = true;
  if (chosen) {
    finish(std::move(*chosen));
  } else if (list_.folder() != before) {
    entered();
    // Going up may land far down.
    move(0, false);
  }
}

void Chooser::device(bool pad, SDL_JoystickID which) {
  if (pad_ != pad || (pad && which_ != which)) {
    pad_ = pad;
    which_ = which;
    changed_ = true;
  }
}

void Chooser::handle_event(const SDL_Event &event, int pixel_height) {
  if (done_) {
    return;
  }
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
    device(false, 0);
    key(event);
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    device(true, event.gbutton.which);
    pad_button(event);
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
    if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ||
        event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
      hold(0);
    }
    break;
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
      const int value = event.gaxis.value;
      if (std::abs(value) >= kStickHeld) {
        device(true, event.gaxis.which);
        hold(value > 0 ? 1 : -1);
      } else if (std::abs(value) <= kStickLetGo) {
        hold(0);
      }
    }
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    scroll(-3 * std::lround(event.wheel.y));
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    dragging_ = false;
    break;
  case SDL_EVENT_FINGER_DOWN:
  case SDL_EVENT_FINGER_MOTION:
    finger(event, pixel_height);
    break;
  default:
    break;
  }
}

void Chooser::key(const SDL_Event &event) {
  // Only moving goes on while a key is held.
  switch (event.key.key) {
  case SDLK_UP:
    move(-1, !event.key.repeat);
    return;
  case SDLK_DOWN:
    move(1, !event.key.repeat);
    return;
  case SDLK_PAGEUP:
    move(-kPage, false);
    return;
  case SDLK_PAGEDOWN:
    move(kPage, false);
    return;
  default:
    break;
  }
  if (event.key.repeat) {
    return;
  }
  switch (event.key.key) {
  case SDLK_RETURN:
  case SDLK_KP_ENTER:
    act(Act::Open);
    break;
  case SDLK_BACKSPACE:
    act(Act::Parent);
    break;
  case SDLK_SPACE:
    act(Act::Take);
    break;
  case SDLK_TAB:
    act(Act::Filter);
    break;
  case SDLK_ESCAPE:
    act(Act::Cancel);
    break;
  default:
    break;
  }
}

void Chooser::pad_button(const SDL_Event &event) {
  switch (event.gbutton.button) {
  case SDL_GAMEPAD_BUTTON_DPAD_UP:
    hold(-1);
    break;
  case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    hold(1);
    break;
  case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
    move(-kPage, false);
    break;
  case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
    move(kPage, false);
    break;
  case SDL_GAMEPAD_BUTTON_SOUTH:
    act(Act::Open);
    break;
  case SDL_GAMEPAD_BUTTON_EAST:
    act(Act::Parent);
    break;
  case SDL_GAMEPAD_BUTTON_WEST:
  case SDL_GAMEPAD_BUTTON_START:
    act(Act::Take);
    break;
  case SDL_GAMEPAD_BUTTON_NORTH:
    act(Act::Cancel);
    break;
  case SDL_GAMEPAD_BUTTON_BACK:
    act(Act::Filter);
    break;
  default:
    break;
  }
}

void Chooser::finger(const SDL_Event &event, int pixel_height) {
  if (event.type == SDL_EVENT_FINGER_DOWN) {
    dragging_ = false;
    dragged_ = 0.0F;
    return;
  }
  const float pitch = kRowDp * document_.GetContext()->GetDensityIndependentPixelRatio();
  dragged_ += event.tfinger.dy * static_cast<float>(pixel_height);
  // Half a row tells a drag from a press that slipped.
  dragging_ = dragging_ || std::abs(dragged_) > pitch / 2.0F;
  const float rows = std::trunc(dragged_ / pitch);
  if (rows != 0.0F) {
    dragged_ -= rows * pitch;
    scroll(-static_cast<std::ptrdiff_t>(rows));
  }
}

void Chooser::ProcessEvent(Rml::Event &event) {
  if (dragging_) {
    return;
  }
  Rml::Element *parent = event.GetCurrentElement();
  Rml::Element *pressed = event.GetTargetElement();
  while (pressed != nullptr && pressed->GetParentNode() != parent) {
    pressed = pressed->GetParentNode();
  }
  for (int child = 0; pressed != nullptr && child < parent->GetNumChildren(); ++child) {
    if (parent->GetChild(child) == pressed) {
      const auto index = static_cast<std::size_t>(child);
      if (parent == rows_) {
        clicked_row_ = first_ + index;
      } else if (index < acts_.size()) {
        clicked_ = acts_[index];
      }
    }
  }
}

bool Chooser::update() {
  if (done_) {
    return false;
  }
  if (const auto row = std::exchange(clicked_row_, std::nullopt)) {
    if (*row < list_.rows().size() && list_.rows()[*row].kind != Kind::Plain) {
      list_.move(static_cast<std::ptrdiff_t>(*row) - static_cast<std::ptrdiff_t>(list_.selected()),
                 false);
      act(Act::Open);
    }
  }
  act(std::exchange(clicked_, Act::None));
  if (held_ != 0 && SDL_GetTicks() >= again_at_) {
    again_at_ = SDL_GetTicks() + kRepeatMs;
    move(held_, false);
  }
  const float pitch = kRowDp * document_.GetContext()->GetDensityIndependentPixelRatio();
  const auto room = static_cast<std::size_t>(std::max(1.0F, rows_->GetClientHeight() / pitch));
  if (room != room_ || rows_->GetClientWidth() != width_) {
    room_ = room;
    width_ = rows_->GetClientWidth();
    move(0, false);
  }
  if (done_) {
    return true;
  }
  if (!std::exchange(changed_, false)) {
    return false;
  }
  build_rows();
  build_buttons();
  return true;
}

std::string Chooser::row_text(const FileList::Row &row) const {
  switch (row.kind) {
  case Kind::Take:
    return list_.marked() > 0 ? text_.use_files + " (" + std::to_string(list_.marked()) + ")"
                              : text_.use_folder;
  case Kind::Parent:
    return "..";
  default:
    // The root of a drive has no name of its own.
    return utf8(row.path.has_filename() ? row.path.filename() : row.path);
  }
}

std::string Chooser::place() const {
  return list_.folder().empty() ? text_.drives : utf8(list_.folder());
}

std::string Chooser::fitted(Rml::Element &element, const std::string &text, float width) const {
  const auto fits = [&](const std::string &shown) {
    return static_cast<float>(Rml::ElementUtilities::GetStringWidth(&element, shown)) <= width;
  };
  if (width <= 0.0F || fits(text)) {
    return text;
  }
  // Where each character starts, so that a cut never splits one.
  std::vector<std::size_t> starts;
  for (std::size_t at = 0; at < text.size(); ++at) {
    if ((static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80U) {
      starts.push_back(at);
    }
  }
  const auto cut = [&](std::size_t kept) {
    const std::size_t head = (kept + 1) / 2;
    const std::size_t tail = kept - head;
    return text.substr(0, starts[head]) + std::string(kElided) +
           (tail == 0 ? std::string() : text.substr(starts[starts.size() - tail]));
  };
  // The most characters kept that still fit.
  std::size_t low = 0;
  std::size_t high = starts.size() - 1;
  while (low < high) {
    const std::size_t middle = (low + high + 1) / 2;
    if (fits(cut(middle))) {
      low = middle;
    } else {
      high = middle - 1;
    }
  }
  return cut(low);
}

void Chooser::build_rows() {
  path_->SetInnerRML(escape(fitted(*path_, place(), path_->GetClientWidth())));
  rows_->SetInnerRML("");
  const std::vector<FileList::Row> &rows = list_.rows();
  const std::size_t end = std::min(rows.size(), first_ + room_);
  for (std::size_t at = first_; at < end; ++at) {
    const FileList::Row &row = rows[at];
    Rml::ElementPtr made = document_.CreateElement("div");
    made->SetClass("picker-row", true);
    made->SetClass("folder", row.kind == Kind::Folder || row.kind == Kind::Parent);
    made->SetClass("take", row.kind == Kind::Take);
    made->SetClass("plain", row.kind == Kind::Plain);
    made->SetClass("marked", row.marked);
    made->SetClass("selected", at == list_.selected());
    Rml::Element *element = rows_->AppendChild(std::move(made));
    // The mark and the row's own margins take their share.
    const float ratio = document_.GetContext()->GetDensityIndependentPixelRatio();
    constexpr float kBesideDp = 52.0F;
    element->SetInnerRML("<span class=\"picker-mark\"></span><span class=\"picker-name\">" +
                         escape(fitted(*rows_, row_text(row), width_ - kBesideDp * ratio)) +
                         "</span>");
  }
  if (list_.unreadable()) {
    count_->SetInnerRML(escape(text_.unreadable));
  } else if (rows.size() > room_) {
    count_->SetInnerRML(std::to_string(first_ + 1) + "-" + std::to_string(end) + " / " +
                        std::to_string(rows.size()));
  } else {
    count_->SetInnerRML("");
  }
}

void Chooser::add_button(Act act, const std::string &key, const std::string &words) {
  Rml::ElementPtr made = document_.CreateElement("button");
  made->SetInnerRML("<span class=\"key\">" + escape(key) + "</span> " + escape(words));
  buttons_->AppendChild(std::move(made));
  acts_.push_back(act);
}

void Chooser::build_buttons() {
  buttons_->SetInnerRML("");
  acts_.clear();
  const auto name = [&](SDL_GamepadButton button, const char *key) {
    return pad_ ? pad_label(which_, button) : std::string(key);
  };
  add_button(Act::Open, name(SDL_GAMEPAD_BUTTON_SOUTH, "Enter"), text_.open);
  add_button(Act::Parent, name(SDL_GAMEPAD_BUTTON_EAST, "Backspace"), text_.up);
  if (list_.take()) {
    add_button(Act::Take, name(SDL_GAMEPAD_BUTTON_WEST, "Space"),
               list_.marked() > 0 ? text_.use_files : text_.use_folder);
  }
  if (const DialogFilter *next = list_.next_filter()) {
    add_button(Act::Filter, pad_ ? "Select" : "Tab", next->name);
  }
  add_button(Act::Cancel, name(SDL_GAMEPAD_BUTTON_NORTH, "Esc"), text_.cancel);
}

} // namespace setup_ui
