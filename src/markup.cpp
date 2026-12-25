#include "markup.h"

namespace setup_ui {

std::string escape(const std::string &text) {
  std::string escaped;
  escaped.reserve(text.size());
  for (const char character : text) {
    switch (character) {
    case '&':
      escaped += "&amp;";
      break;
    case '<':
      escaped += "&lt;";
      break;
    case '>':
      escaped += "&gt;";
      break;
    case '"':
      escaped += "&quot;";
      break;
    default:
      escaped.push_back(character);
      break;
    }
  }
  return escaped;
}

} // namespace setup_ui
