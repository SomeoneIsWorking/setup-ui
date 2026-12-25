// design.h — how a title dresses the setup screen.
//
// Two ways, both optional. A title that keeps the built-in layout gives a picture, an emblem and an
// accent colour. A title with a design of its own gives its document and stylesheet, and the screen
// keeps the states, the requests, the input and the file window (docs/design.md has the element ids
// and classes a document is written against).
#pragma once

#include <string>
#include <vector>

namespace setup_ui {

// A file the markup or the built-in layout names: a PNG or a font face, by its plain name.
struct DesignFile {
  std::string name;
  std::string bytes;
};

struct Design {
  // RML and RCSS. The built-in pair where empty; the document links its sheet as "setup.rcss".
  std::string document;
  std::string stylesheet;
  std::vector<DesignFile> files;

  // The built-in layout's own. Names of PNG files in `files`; empty shows none.
  std::string picture; // fills the screen behind everything
  std::string emblem;  // beside the words, or above them on an upright screen
  // Which part of the picture stays in sight when the screen has another shape, as RCSS has it for
  // an image's alignment.
  std::string picture_align = "center center";
  std::string accent = "#5aa2ff"; // the filled button and the progress bar
};

} // namespace setup_ui
