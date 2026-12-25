// document.h — the markup, stylesheet and files the screen is made of: the built-in ones dressed in
// the title's colours, or the title's own.
#pragma once

#include "setup_ui/design.h"

#include <string>

namespace setup_ui {

class Document {
public:
  explicit Document(Design design);

  const std::string &markup() const {
    return markup_;
  }
  // The bytes of a file named in the markup or the stylesheet, or null when the design has none of
  // that name.
  const std::string *file(const std::string &name) const;
  const Design &design() const {
    return design_;
  }

private:
  Design design_;
  std::string markup_;
  std::string stylesheet_;
};

} // namespace setup_ui
