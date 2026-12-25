// focus.h — which of the screen's buttons a pad's or a keyboard's confirm presses.
#pragma once

#include <RmlUi/Core/Element.h>

#include <vector>

namespace setup_ui {

class ButtonFocus {
public:
  void add(Rml::Element *button);
  void clear();

  // Focuses `button` and scrolls it into sight; null focuses nothing. `shown` is for a player on a
  // pad or the keys, who has to see it (:focus-visible); the pointer needs no mark.
  void set(Rml::Element *button, bool shown);
  // Shows the next button down (1) or up (-1) the screen that can be pressed, around its ends.
  void move(int by);
  // The lit one, or null when it cannot be pressed any more.
  Rml::Element *current() const;

  static bool pressable(const Rml::Element *button);

private:
  std::vector<Rml::Element *> buttons_;
  Rml::Element *current_ = nullptr;
};

} // namespace setup_ui
