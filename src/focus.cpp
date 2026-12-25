#include "focus.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace setup_ui {

void ButtonFocus::add(Rml::Element *button) {
  if (button != nullptr) {
    buttons_.push_back(button);
  }
}

void ButtonFocus::clear() {
  buttons_.clear();
  current_ = nullptr;
}

bool ButtonFocus::pressable(const Rml::Element *button) {
  return button != nullptr && button->IsVisible(true) && !button->IsClassSet("disabled");
}

void ButtonFocus::set(Rml::Element *button, bool shown) {
  if (current_ != nullptr) {
    current_->Blur();
  }
  current_ = button;
  if (current_ != nullptr) {
    current_->Focus(shown);
    if (shown) {
      current_->ScrollIntoView(
          Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest));
    }
  }
}

Rml::Element *ButtonFocus::current() const {
  return pressable(current_) ? current_ : nullptr;
}

void ButtonFocus::move(int by) {
  std::vector<Rml::Element *> ring;
  std::copy_if(buttons_.begin(), buttons_.end(), std::back_inserter(ring), pressable);
  if (ring.empty()) {
    return;
  }
  // As the player sees them, whatever the order in the document.
  std::stable_sort(ring.begin(), ring.end(), [](Rml::Element *a, Rml::Element *b) {
    const float top = a->GetAbsoluteTop() - b->GetAbsoluteTop();
    return top != 0.0F ? top < 0.0F : a->GetAbsoluteLeft() < b->GetAbsoluteLeft();
  });
  const auto count = static_cast<std::ptrdiff_t>(ring.size());
  const auto at = std::find(ring.begin(), ring.end(), current_) - ring.begin();
  const std::ptrdiff_t next = at == count ? (by > 0 ? 0 : count - 1) : (at + by + count) % count;
  set(ring[static_cast<std::size_t>(next)], true);
}

} // namespace setup_ui
