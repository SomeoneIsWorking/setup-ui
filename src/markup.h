// markup.h — text of the port's and the player's, made safe for RmlUi's markup.
#pragma once

#include <string>

namespace setup_ui {

// Escapes text destined for SetInnerRML so that it cannot inject markup.
std::string escape(const std::string &text);

} // namespace setup_ui
