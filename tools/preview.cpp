// preview.cpp — draws the setup screen in one of its states to a PNG, without a window.
//
//   setup_ui_preview OUT.png [state=collecting|partial|refused|details|accepted|copying|choosing]
//     [size=1280x800] [scale=1] [keys=1] [discs=3] [long=1] [data=1]
//     [accent=#rrggbb] [picture=FILE.png] [align="30% 100%"] [emblem=FILE.png]
//     [document=FILE.rml] [stylesheet=FILE.rcss] [file=FILE ...] [font=FILE.ttf] [bold=FILE.ttf]
#include "setup_ui/setup_ui.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {

std::string read(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

std::string add(setup_ui::Design &design, const std::string &path) {
  const std::string name = std::filesystem::path(path).filename().string();
  design.files.push_back({name, read(path)});
  return name;
}

setup_ui::Config words(bool lengthy, int discs) {
  setup_ui::Config config;
  config.title = "Add your game";
  config.message = "Choose the ZIP or the folder of your own copy.";
  config.hint = "You need the PC version from 2005.\nThe disc's own files work too.";
  config.footer = "Unofficial port. No game files are included.";
  config.browse_label = "Choose a file";
  config.second_label = "Use a folder";
  config.refused_title = "This version won't work";
  config.copying_title = "Copying your game";
  config.copying_message = "You can use other apps while this finishes.";
  if (lengthy) {
    config.title = "Fügen Sie Ihre Spieldateien hinzu";
    config.message =
        "Wählen Sie die ZIP-Datei oder den Ordner Ihrer eigenen, rechtmäßig erworbenen "
        "Kopie des Spiels aus. Spielstände und Einstellungen bleiben dabei erhalten.";
    config.hint = "Benötigt wird die Originalveröffentlichung für Windows aus dem Jahr 2005.\n"
                  "Unterstützte Programmdatei: /home/spielerin/Spiele/Sammlung/Originalfassung.exe";
    config.browse_label = "Installationsverzeichnis auswählen";
    config.second_label = "Vorhandenen Ordner weiterverwenden";
    config.refused_title = "Diese Version wird nicht unterstützt";
    config.details_label = "Ausführliche Dateiinformationen anzeigen";
  }
  if (discs < 2) {
    config.files = {{"game", "", "Your game"}};
  } else {
    for (int disc = 1; disc <= discs; ++disc) {
      const std::string number = std::to_string(disc);
      config.files.push_back({"disc" + number, "Disc." + number, "Game disc " + number});
    }
  }
  config.placement = setup_ui::Placement::Adopt;
  return config;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fputs("setup_ui_preview OUT.png [name=value ...]; see tools/preview.cpp\n", stderr);
    return 2;
  }
  std::map<std::string, std::string> given;
  setup_ui::ViewOptions options;
  for (int at = 2; at < argc; ++at) {
    const std::string text = argv[at];
    const std::size_t equals = text.find('=');
    const std::string name = text.substr(0, equals);
    const std::string value = equals == std::string::npos ? "" : text.substr(equals + 1);
    if (name == "file") {
      add(options.design, value);
    } else {
      given[name] = value;
    }
  }
  setup_ui::Design &design = options.design;
  if (given.count("picture") != 0) {
    design.picture = add(design, given["picture"]);
  }
  if (given.count("emblem") != 0) {
    design.emblem = add(design, given["emblem"]);
  }
  if (given.count("align") != 0) {
    design.picture_align = given["align"];
  }
  if (given.count("accent") != 0) {
    design.accent = given["accent"];
  }
  if (given.count("document") != 0) {
    design.document = read(given["document"]);
  }
  if (given.count("stylesheet") != 0) {
    design.stylesheet = read(given["stylesheet"]);
  }
  options.font_path = given["font"];
  options.bold_font_path = given["bold"];
  options.offscreen = true;
  options.width = 1280;
  options.height = 800;
  if (given.count("size") != 0) {
    const std::string &size = given["size"];
    options.width = std::stoi(size);
    options.height = std::stoi(size.substr(size.find('x') + 1));
  }
  options.density_ratio = given.count("scale") != 0 ? std::stof(given["scale"]) : 1.0F;

  const int discs = given.count("discs") != 0 ? std::stoi(given["discs"]) : 1;
  setup_ui::Config config = words(given.count("long") != 0, discs);
  if (given.count("data") != 0) {
    config.data_place = "Saves and settings: /home/player/.local/share/port";
  }
  setup_ui::Session session(config, {}, nullptr);
  const std::string state = given.count("state") != 0 ? given["state"] : "collecting";
  std::string error;
  const auto here = std::filesystem::temp_directory_path() / "setup-ui-preview";
  std::filesystem::create_directories(here);
  std::vector<std::filesystem::path> chosen;
  for (int disc = 1; disc <= discs; ++disc) {
    chosen.push_back(here / ("Disc." + std::to_string(disc)));
    std::ofstream(chosen.back()) << "x";
  }
  if (state == "partial") {
    session.add_selected({chosen.front()}, error);
  } else if (state == "refused" || state == "details") {
    session.refuse(given.count("long") != 0
                       ? "Die ausgewählte Programmdatei stammt aus einer anderen Veröffentlichung. "
                         "Diese Portierung benötigt die Originalfassung aus dem Jahr 2005."
                       : "Your copy is from a different release. The port needs the original one.");
  } else if (state == "accepted") {
    session.add_selected(chosen, error);
    session.validate_if_ready();
  } else if (state == "copying") {
    session.set_progress(0.62, "1.86 GB of 3.00 GB");
  }

  setup_ui::View view(session, options);
  if (!view.open()) {
    std::fprintf(stderr, "%s\n", view.last_error().c_str());
    return 1;
  }
  view.frame();
  const auto key = [&view](SDL_Keycode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.timestamp = SDL_GetTicksNS() + SDL_NS_PER_SECOND;
    event.key.key = code;
    view.handle_event(event);
    view.frame();
  };
  if (state == "details") {
    key(SDLK_DOWN);
    key(SDLK_DOWN);
    key(SDLK_RETURN);
  } else if (given.count("keys") != 0) {
    for (int press = std::stoi(given["keys"]); press > 0; --press) {
      key(SDLK_DOWN);
    }
  }
  if (state == "choosing") {
    SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none");
    view.choose({}, "Your game");
    view.frame();
    SDL_Delay(50);
    view.frame();
  }
  std::vector<std::uint32_t> pixels;
  int width = 0;
  int height = 0;
  if (!view.capture(pixels, width, height)) {
    return 1;
  }
  SDL_Surface *surface =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ARGB8888, pixels.data(), width * 4);
  const bool saved = SDL_SavePNG(surface, argv[1]);
  SDL_DestroySurface(surface);
  return saved ? 0 : 1;
}
