// view.cpp — the in-app setup screen: an SDL3 window rendering a Session
// through RmlUi.
//
// Ownership: this file owns the window, renderer, RmlUi context, input
// translation, and DOM updates. It creates no second graphics context and no
// browser; the same SDL_Renderer path the game presents through draws the
// screen. The document is the built-in setup.rml/setup.rcss pair or
// the title's own (document.h); wording and rows come from the Session's config.
#include "setup_ui/setup_ui.h"

#include "chooser.h"
#include "document.h"
#include "file_interface.h"
#include "focus.h"
#include "fonts.h"
#include "markup.h"
#include "rml_sdl_renderer.h"
#include "setup_ui/picture_renderer.h"

#include <RmlUi/Core.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace setup_ui {
namespace {

class SetupSystemInterface final : public Rml::SystemInterface {
public:
  double GetElapsedTime() override {
    return static_cast<double>(SDL_GetTicks()) / 1000.0;
  }

  void SetMouseCursor(const Rml::String &cursor_name) override {
    SDL_SystemCursor shape = SDL_SYSTEM_CURSOR_DEFAULT;
    if (cursor_name == "pointer") {
      shape = SDL_SYSTEM_CURSOR_POINTER;
    } else if (cursor_name == "text") {
      shape = SDL_SYSTEM_CURSOR_TEXT;
    } else if (cursor_name == "cross") {
      shape = SDL_SYSTEM_CURSOR_CROSSHAIR;
    }
    SDL_Cursor *cursor = SDL_CreateSystemCursor(shape);
    SDL_SetCursor(cursor);
  }

  void SetClipboardText(const Rml::String &text) override {
    SDL_SetClipboardText(text.c_str());
  }

  void GetClipboardText(Rml::String &text) override {
    char *clipboard = SDL_GetClipboardText();
    if (clipboard != nullptr) {
      text = clipboard;
      SDL_free(clipboard);
    }
  }
};

// Escaped text of several lines: markup folds a bare newline.
std::string lines(const std::string &text) {
  std::string shown;
  for (const char character : escape(text)) {
    if (character == '\n') {
      shown += "<br/>";
    } else {
      shown.push_back(character);
    }
  }
  return shown;
}

class ButtonListener final : public Rml::EventListener {
public:
  ButtonListener(std::vector<Request> &queue, RequestKind kind) : queue_(queue), kind_(kind) {
  }
  void ProcessEvent(Rml::Event &event) override {
    if (event.GetId() == Rml::EventId::Click) {
      queue_.push_back(Request{kind_});
    }
  }

private:
  std::vector<Request> &queue_;
  RequestKind kind_;
};

class FlagListener final : public Rml::EventListener {
public:
  explicit FlagListener(bool &flag) : flag_(flag) {
  }
  void ProcessEvent(Rml::Event &event) override {
    flag_ = flag_ || event.GetId() == Rml::EventId::Click;
  }

private:
  bool &flag_;
};

} // namespace

struct View::Impl {
  Session *session = nullptr;
  ViewOptions options;
  SDL_Window *window = nullptr;
  SDL_Surface *surface = nullptr;
  SDL_Renderer *renderer = nullptr;
  // SdlRmlRenderer, or `painter` where SDL has only its software renderer.
  std::unique_ptr<Rml::RenderInterface> render_interface;
  PictureRenderer *painter = nullptr;
  std::unique_ptr<SetupSystemInterface> system_interface;
  std::unique_ptr<SetupFileInterface> file_interface;
  Rml::Context *context = nullptr;
  Rml::ElementDocument *document = nullptr;
  // The stylesheet names the family itself so the screen does not depend on whatever family name a
  // font file happens to carry. The face is registered from bytes rather than from the path: naming
  // a family for a path is a newer RmlUi overload than some consumers pin, and every version a
  // consumer builds against has this one.
  bool load_font(const std::string &font, Rml::Style::FontWeight weight) {
    std::vector<Rml::byte> &data = font_data.emplace_back();
    if (const std::string *own = design->file(font)) {
      data.assign(own->begin(), own->end());
    } else if (!read_file_bytes(font, data)) {
      error = "the UI font could not be read: " + font;
      return false;
    }
    if (!Rml::LoadFontFace(Rml::Span<const Rml::byte>(data.data(), data.size()), "setup",
                           Rml::Style::FontStyle::Normal, weight,
                           weight == Rml::Style::FontWeight::Normal)) {
      error = "the UI font could not be loaded: " + font;
      return false;
    }
    return true;
  }

  // The document's parts, by their ids; a title's own document may leave any out.
  struct Parts {
    Rml::Element *screen = nullptr;
    Rml::Element *title = nullptr;
    Rml::Element *message = nullptr;
    Rml::Element *hint = nullptr;
    Rml::Element *footer = nullptr;
    Rml::Element *browse = nullptr;
    Rml::Element *second = nullptr;
    Rml::Element *details = nullptr;
    Rml::Element *cancel = nullptr;
    Rml::Element *rows = nullptr;
    Rml::Element *status = nullptr;
    Rml::Element *start = nullptr;
    Rml::Element *again = nullptr;
    Rml::Element *data = nullptr;
    Rml::Element *data_place = nullptr;
    Rml::Element *data_change = nullptr;
    Rml::Element *progress = nullptr;
    Rml::Element *progress_fill = nullptr;
    Rml::Element *progress_text = nullptr;
    Rml::Element *progress_share = nullptr;
  } parts;
  std::unique_ptr<Document> design;
  // What each part shows, so that a frame lays out only what changed.
  std::unordered_map<Rml::Element *, std::string> shown;
  ButtonFocus focus;
  // The state the lit button was chosen for; another one starts at its own main button.
  std::string state;
  // The refusal's own class on the screen now.
  std::string mark;
  bool details_open = false;
  bool refocus = true;
  // Whether a pad or the keys were used last, whose player has to see the lit button.
  bool keys_last = false;
  std::vector<Request> queue;
  // The face is registered from these bytes, which RmlUi may read for as long
  // as the face is loaded, so they outlive it here.
  std::list<std::vector<Rml::byte>> font_data;
  std::vector<std::unique_ptr<Rml::EventListener>> listeners;
  bool second_asked = false;
  bool details_pressed = false;
  bool data_asked = false;
  // A file or folder being chosen: in the system's window, or, where there is none, on this screen.
  DialogRequest choice;
  std::string choice_heading;
  // Where the last one ended, for a request that names no folder.
  std::filesystem::path choice_folder;
  std::optional<SystemDialog> system_dialog;
  std::unique_ptr<Chooser> own_chooser;
  std::optional<std::vector<std::filesystem::path>> chosen;
  // Whether a pad was used last, whose buttons the chooser then names.
  bool pad_last = false;
  std::string error;
  bool owns_sdl_video = false;
  // The window waits hidden for its first picture.
  bool show_when_drawn = false;
  bool owns_gamepads = false;
  // The screen is drawn at twice its size and halved where a pixel can be seen, which smooths every
  // slanted and round edge.
  int fineness = 1;
  float display_scale = 1.0F;
  SDL_Texture *fine = nullptr;
  // How far a finger has dragged since it went down, in context pixels.
  float drag_from = 0.0F;
  bool dragging = false;
  bool stick_held = false;
  // Gamepads this view opened; a hosted view reads the ones its consumer opened.
  std::vector<SDL_Gamepad *> gamepads;
  // The files of a drop still being delivered.
  std::vector<std::filesystem::path> dropped;
  // A key still held when the window gets the focus, such as the Return that closed the picker,
  // arrives as a new press right after it. It was not meant for this screen.
  static constexpr Uint64 FocusSettleNs = SDL_MS_TO_NS(200);
  Uint64 focused_at = 0;
  bool hosted = false;
  bool running = false;
  bool rml_initialised = false;

  void find_parts() {
    const auto find = [this](const char *id) {
      return document->GetElementById(id);
    };
    parts.screen = find("screen");
    parts.title = find("title");
    parts.message = find("message");
    parts.hint = find("hint");
    parts.footer = find("footer");
    parts.browse = find("browse");
    parts.second = find("second");
    parts.details = find("details-toggle");
    parts.cancel = find("cancel");
    parts.rows = find("rows");
    parts.status = find("status");
    parts.start = find("start");
    parts.again = find("again");
    parts.data = find("data");
    parts.data_place = find("data-place");
    parts.data_change = find("data-change");
    parts.progress = find("progress");
    parts.progress_fill = find("progress-fill");
    parts.progress_text = find("progress-text");
    parts.progress_share = find("progress-share");
  }

  void listen(Rml::Element *element, std::unique_ptr<Rml::EventListener> listener) {
    if (element != nullptr) {
      element->AddEventListener(Rml::EventId::Click, listener.get());
      listeners.push_back(std::move(listener));
      focus.add(element);
    }
  }

  void listen_to_buttons() {
    const auto asks = [this](RequestKind kind) {
      return std::make_unique<ButtonListener>(queue, kind);
    };
    listen(parts.browse, asks(RequestKind::Browse));
    listen(parts.start, asks(RequestKind::Start));
    listen(parts.again, asks(RequestKind::Browse));
    listen(parts.cancel, asks(RequestKind::Cancel));
    listen(parts.second, std::make_unique<FlagListener>(second_asked));
    listen(parts.details, std::make_unique<FlagListener>(details_pressed));
    listen(parts.data_change, std::make_unique<FlagListener>(data_asked));
  }

  // `markup` is shown as it is; an unchanged one is left alone.
  void show(Rml::Element *element, const std::string &markup) {
    if (element == nullptr) {
      return;
    }
    const auto [found, first] = shown.try_emplace(element);
    if (first || found->second != markup) {
      found->second = markup;
      element->SetInnerRML(markup);
      // A stylesheet gives an empty one no room.
      element->SetClass("empty", markup.empty());
    }
  }

  static void set_class(Rml::Element *element, const char *name, bool on) {
    if (element != nullptr) {
      element->SetClass(name, on);
    }
  }

  void show_pictures() {
    const Design &look = design->design();
    const auto picture = [this](const char *id, const std::string &name, const std::string &fit) {
      Rml::Element *element = document->GetElementById(id);
      if (element != nullptr && !name.empty()) {
        element->SetProperty("decorator", "image(\"" + name + "\" " + fit + ")");
      }
    };
    picture("backdrop", look.picture, "cover " + look.picture_align);
    picture("emblem", look.emblem, "contain center center");
    document->SetClass("pictured", !look.picture.empty());
    document->SetClass("emblem", !look.emblem.empty());
  }

  void show_constant_words() {
    const Config &config = session->config();
    show(parts.footer, escape(config.footer));
    show(parts.browse, escape(config.browse_label));
    show(parts.second, escape(config.second_label));
    show(parts.again, escape(config.again_label));
    show(parts.cancel, escape(config.cancel_label));
    show(parts.data_place, lines(config.data_place));
    show(parts.data_change, escape(config.data_place_label));
    set_class(parts.data, "shown", !config.data_place.empty());
  }

  void show_rows() {
    if (parts.rows == nullptr) {
      return;
    }
    std::string markup;
    for (const Entry &entry : session->entries()) {
      markup += entry.provided ? R"(<div class="row provided">)" : R"(<div class="row">)";
      markup += R"(<span class="mark"></span><span class="label">)" + escape(entry.spec.label) +
                "</span></div>";
    }
    show(parts.rows, markup);
    // One requirement needs no list: the button says it.
    parts.rows->SetClass("single", session->entries().size() < 2);
  }

  std::string refused_title() const {
    const std::string &own = session->refusal().title;
    return own.empty() ? session->config().refused_title : own;
  }

  // Which of the states a document can tell apart is on the screen.
  const char *current_state() const {
    if (session->status() == Status::Rejected || session->selection_refused()) {
      return "refused";
    }
    switch (session->status()) {
    case Status::Ready:
      return "ready";
    case Status::Accepted:
      return "accepted";
    default:
      return "collecting";
    }
  }

  void refresh() {
    const Config &config = session->config();
    show_constant_words();
    const std::string now = current_state();
    const bool copying = session->progress() > 0.0;
    if (std::exchange(details_pressed, false)) {
      details_open = !details_open;
    }
    const bool changed =
        now != state || (parts.screen != nullptr && copying != parts.screen->IsClassSet("copying"));
    if (now != state) {
      details_open = false;
    }
    state = now;
    for (const char *name : {"collecting", "refused", "ready", "accepted"}) {
      set_class(parts.screen, name, now == name);
    }
    set_class(parts.screen, "copying", copying);
    const std::string &named = session->refusal().mark;
    if (named != mark) {
      if (!mark.empty()) {
        set_class(parts.screen, mark.c_str(), false);
      }
      mark = named;
      if (!mark.empty()) {
        set_class(parts.screen, mark.c_str(), true);
      }
    }
    set_class(parts.screen, "choosing", choosing());
    set_class(parts.screen, "details", details_open);

    std::string title = copying             ? config.copying_title
                        : now == "refused"  ? refused_title()
                        : now == "accepted" ? config.accepted_title
                                            : std::string();
    show(parts.title, escape(title.empty() ? config.title : title));
    show(parts.message, lines(copying && !config.copying_message.empty() ? config.copying_message
                                                                         : config.message));
    show(parts.details, escape(details_open ? config.details_hide_label : config.details_label));
    const std::string &own_details = session->refusal().details;
    const std::string &hint = own_details.empty() ? config.hint : own_details;
    show(parts.hint, lines(hint));
    set_class(parts.details, "empty", hint.empty());
    set_class(parts.start, "disabled", now != "ready" && now != "accepted");
    set_class(parts.status, "rejected", now == "refused");
    set_class(parts.status, "accepted", now == "accepted");
    show(parts.status, lines(session->message()));

    const std::string share = std::to_string(static_cast<int>(session->progress() * 100.0)) + "%";
    if (parts.progress_fill != nullptr && copying) {
      parts.progress_fill->SetProperty("width", share);
    }
    set_class(parts.progress, "running", copying);
    show(parts.progress_text, lines(session->progress_text()));
    show(parts.progress_share, share);
    show_rows();
    if (changed) {
      refocus = true;
    }
  }

  // Once the document is laid out for a new state: its main button is the one a confirm presses.
  void settle_focus() {
    if (std::exchange(refocus, false) || focus.current() == nullptr) {
      focus.set(ButtonFocus::pressable(parts.start)    ? parts.start
                : ButtonFocus::pressable(parts.browse) ? parts.browse
                : ButtonFocus::pressable(parts.again)  ? parts.again
                                                       : nullptr,
                keys_last);
    }
  }

  // dp is one logical pixel on a 1x display; a phone reports a scale of 2-4,
  // so the stylesheet's dp sizes must follow it or the screen renders tiny.
  void apply_display_scale() {
    if (context == nullptr) {
      return;
    }
    float scale = options.density_ratio;
    if (scale <= 0.0F) {
      scale = window != nullptr ? SDL_GetWindowDisplayScale(window) : 1.0F;
    }
    // A handheld's or a television's compositor may report 1x whatever its pixels are: the layout
    // is made for a screen of 1280 by 800, and is never drawn smaller than its share of a larger
    // one.
    constexpr float kWidth = 1280.0F;
    constexpr float kHeight = 800.0F;
    const SDL_Point size = pixel_size();
    const float share =
        std::min(static_cast<float>(size.x) / kWidth, static_cast<float>(size.y) / kHeight);
    scale = std::max({scale, share, 1.0F});
    display_scale = scale;
    choose_fineness();
    context->SetDensityIndependentPixelRatio(scale * static_cast<float>(fineness));
  }

  SDL_Point pixel_size() const {
    SDL_Point size{0, 0};
    if (window != nullptr) {
      SDL_GetWindowSizeInPixels(window, &size.x, &size.y);
    } else if (surface != nullptr) {
      size = {surface->w, surface->h};
    }
    return size;
  }

  void drop_fine() {
    if (fine != nullptr) {
      SDL_DestroyTexture(fine);
      fine = nullptr;
    }
  }

  void choose_fineness() {
    constexpr float kSeenPixels = 1.75F;
    constexpr int kLargest = 8192;
    const SDL_Point size = pixel_size();
    fineness = display_scale < kSeenPixels && 2 * std::max(size.x, size.y) <= kLargest ? 2 : 1;
    // A window drawn by the CPU has every frame to pay for.
    if (painter != nullptr && window != nullptr) {
      fineness = 1;
    }
  }

  // RmlUi's context dimensions are the pixels drawn; it divides by the
  // density-independent ratio itself to obtain the dp viewport.
  void apply_dimensions() {
    if (context == nullptr) {
      return;
    }
    const SDL_Point size = pixel_size();
    context->SetDimensions(Rml::Vector2i{size.x * fineness, size.y * fineness});
    // Words and buttons keep clear of a notch and round corners; the picture does not.
    SDL_Rect safe{};
    SDL_Point whole{};
    if (document != nullptr && window != nullptr && SDL_GetWindowSafeArea(window, &safe) &&
        SDL_GetWindowSize(window, &whole.x, &whole.y)) {
      const float ratio = SDL_GetWindowPixelDensity(window) * static_cast<float>(fineness);
      const auto inset = [&](const char *side, int units) {
        document->SetProperty(side, std::to_string(static_cast<float>(units) * ratio) + "px");
      };
      inset("padding-left", safe.x);
      inset("padding-top", safe.y);
      inset("padding-right", whole.x - safe.x - safe.w);
      inset("padding-bottom", whole.y - safe.y - safe.h);
    }
  }

  void draw_soft(SDL_Point size) {
    const PictureRenderer::Picture picture = painter->draw(*context, fineness);
    // Premultiplied colours without their alpha are the document over opaque black.
    if (fine == nullptr) {
      fine = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBX32, SDL_TEXTUREACCESS_STREAMING,
                               size.x, size.y);
      SDL_SetTextureBlendMode(fine, SDL_BLENDMODE_NONE);
    }
    SDL_UpdateTexture(fine, nullptr, picture.pixels, picture.width * 4);
    SDL_RenderTexture(renderer, fine, nullptr, nullptr);
  }

  void draw() {
    const SDL_Point size = pixel_size();
    if (painter != nullptr) {
      draw_soft(size);
      return;
    }
    SDL_Texture *before = SDL_GetRenderTarget(renderer);
    if (fineness > 1 && fine == nullptr) {
      fine = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                               size.x * fineness, size.y * fineness);
      if (fine == nullptr) {
        log(std::string("drawn at its own size: ") + SDL_GetError());
        fineness = 1;
        context->SetDensityIndependentPixelRatio(display_scale);
        apply_dimensions();
        context->Update();
      } else {
        SDL_SetTextureBlendMode(fine, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(fine, SDL_SCALEMODE_LINEAR);
      }
    }
    if (fine != nullptr) {
      SDL_SetRenderTarget(renderer, fine);
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    context->Render();
    if (fine != nullptr) {
      SDL_SetRenderTarget(renderer, before);
      SDL_RenderTexture(renderer, fine, nullptr, nullptr);
    }
  }

  // SDL reports the mouse in window units; the context is in pixels.
  void mouse_move(float x, float y) {
    const float density = (window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0F) *
                          static_cast<float>(fineness);
    context->ProcessMouseMove(static_cast<int>(x * density), static_cast<int>(y * density), 0);
  }

  // What Return, Space and a gamepad's confirm button ask for: the lit button. A document whose
  // buttons are not laid out yet answers by the state.
  void confirm() {
    if (session->progress() > 0.0) {
      return;
    }
    if (Rml::Element *button = focus.current()) {
      button->Click();
    } else if (session->status() == Status::Ready || session->status() == Status::Accepted) {
      queue.push_back(Request{RequestKind::Start});
    } else {
      queue.push_back(Request{RequestKind::Browse});
    }
  }

  void move_focus(int by) {
    context->Update();
    focus.move(by);
  }

  // Which device the player is on; its lit button shows only on a pad or the keys.
  void used(bool keys) {
    if (keys_last != keys) {
      keys_last = keys;
      focus.set(focus.current(), keys);
    }
  }

  void scroll(float pixels) {
    Rml::Element *under = context->GetHoverElement();
    Rml::Element *scrolled = under != nullptr ? under->GetClosestScrollableContainer() : nullptr;
    if (scrolled == nullptr && parts.title != nullptr) {
      scrolled = parts.title->GetClosestScrollableContainer();
    }
    if (scrolled != nullptr) {
      scrolled->SetScrollTop(scrolled->GetScrollTop() + pixels);
    }
  }

  void ask_data_place() {
    data_asked = data_asked || !session->config().data_place.empty();
  }

  // A finger presses, or drags a screen longer than its window.
  void finger(const SDL_Event &event) {
    const Rml::Vector2i size = context->GetDimensions();
    const float x = event.tfinger.x * static_cast<float>(size.x);
    const float y = event.tfinger.y * static_cast<float>(size.y);
    constexpr float kSlipDp = 14.0F;
    if (event.type == SDL_EVENT_FINGER_DOWN) {
      used(false);
      drag_from = y;
      dragging = false;
    } else if (event.type == SDL_EVENT_FINGER_MOTION && !own_chooser) {
      dragging = dragging ||
                 std::abs(y - drag_from) > kSlipDp * context->GetDensityIndependentPixelRatio();
      if (dragging) {
        scroll(drag_from - y);
        drag_from = y;
        return;
      }
    }
    context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
    if (event.type == SDL_EVENT_FINGER_DOWN) {
      context->ProcessMouseButtonDown(SDL_BUTTON_LEFT - 1, 0);
    } else if (event.type == SDL_EVENT_FINGER_UP) {
      if (std::exchange(dragging, false)) {
        // Off every button, so that letting go presses none.
        context->ProcessMouseLeave();
      }
      context->ProcessMouseButtonUp(SDL_BUTTON_LEFT - 1, 0);
    }
  }

  // Files dropped on the window are a choice like the picker's: the session
  // takes them, and says on this screen why it refused one.
  void take_dropped() {
    std::vector<std::filesystem::path> chosen;
    chosen.swap(dropped);
    if (chosen.empty() || session->status() == Status::Accepted) {
      return;
    }
    std::string refusal;
    session->add_selected(chosen, refusal);
  }

  bool choosing() const {
    return system_dialog || own_chooser;
  }

  void log(const std::string &line) const {
    if (options.log) {
      options.log(line);
    }
  }

  void choose(DialogRequest request, std::string heading, View::Way way) {
    system_dialog.reset();
    own_chooser.reset();
    chosen.reset();
    choice = std::move(request);
    choice_heading = std::move(heading);
    if (choice.start.empty()) {
      choice.start = choice_folder;
    }
    if (choice.window == nullptr) {
      choice.window = window;
    }
    if (way == View::Way::OwnList) {
      open_list();
      return;
    }
    log("the system's window");
    system_dialog.emplace(choice);
  }

  void open_list() {
    own_chooser = std::make_unique<Chooser>(
        *document, choice, choice_heading, session->config().chooser,
        [this](const std::string &line) {
          log(line);
        },
        pad_last);
  }

  void end_choice(std::vector<std::filesystem::path> paths) {
    if (own_chooser) {
      choice_folder = own_chooser->folder();
    } else if (!paths.empty()) {
      choice_folder =
          choice.kind == DialogRequest::Kind::Folder ? paths.front() : paths.front().parent_path();
    }
    system_dialog.reset();
    own_chooser.reset();
    chosen = std::move(paths);
  }

  void follow_choice() {
    if (system_dialog) {
      SystemDialog::Answer answer = system_dialog->answer();
      switch (answer.state) {
      case SystemDialog::State::Open:
        break;
      case SystemDialog::State::Chosen:
      case SystemDialog::State::Dismissed:
        log(answer.paths.empty() ? "the system's window was closed"
                                 : "the system's window answered");
        end_choice(std::move(answer.paths));
        break;
      case SystemDialog::State::Failed:
        log("no window of the system's: " + answer.error);
        system_dialog.reset();
        open_list();
        break;
      }
    }
    if (own_chooser && own_chooser->answer()) {
      end_choice(*own_chooser->answer());
    }
  }

  // The document as it stands now, ready to be drawn.
  void lay_out() {
    follow_choice();
    context->Update();
    settle_focus();
    context->Update();
    if (own_chooser && own_chooser->update()) {
      // A click may have ended it, and the screen under it is back.
      follow_choice();
      context->Update();
    }
  }

  // While a file or folder is being chosen no press is for the screen under it. True when the event
  // was only for the choice.
  bool choice_takes(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      pad_last = true;
      break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_FINGER_DOWN:
      pad_last = false;
      break;
    default:
      break;
    }
    if (!choosing()) {
      return false;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
      if (event.key.timestamp < focused_at + FocusSettleNs) {
        return true;
      }
      break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_COMPLETE:
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
      if (own_chooser) {
        own_chooser->handle_event(event, context->GetDimensions().y);
        // The rows and buttons are pressed through the document.
        return false;
      }
      return true;
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      end_choice({});
      return false;
    default:
      return false;
    }
    if (own_chooser) {
      own_chooser->handle_event(event, context->GetDimensions().y);
    }
    return true;
  }

  void handle_event(const SDL_Event &event) {
    if (choice_takes(event)) {
      return;
    }
    switch (event.type) {
    case SDL_EVENT_RENDER_DEVICE_RESET:
      drop_fine();
      // SDL's renderer lost what its textures held, as when an Android app comes back.
      Rml::ReleaseTextures(render_interface.get());
      break;
    case SDL_EVENT_DROP_BEGIN:
      dropped.clear();
      break;
    case SDL_EVENT_DROP_FILE:
      if (event.drop.data != nullptr) {
        // SDL names files in UTF-8 on every platform.
        const std::string_view name = event.drop.data;
        dropped.emplace_back(std::u8string(name.begin(), name.end()));
      }
      break;
    case SDL_EVENT_DROP_COMPLETE:
      take_dropped();
      break;
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      queue.push_back(Request{RequestKind::Cancel});
      break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      focused_at = event.window.timestamp;
      break;
    case SDL_EVENT_KEY_DOWN:
      if (event.key.repeat || event.key.timestamp < focused_at + FocusSettleNs) {
        break;
      }
      used(true);
      if (event.key.key == SDLK_UP || event.key.key == SDLK_LEFT) {
        move_focus(-1);
      } else if (event.key.key == SDLK_DOWN || event.key.key == SDLK_RIGHT) {
        move_focus(1);
      } else if (event.key.key == SDLK_ESCAPE) {
        queue.push_back(Request{RequestKind::Cancel});
      } else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER ||
                 event.key.key == SDLK_SPACE) {
        confirm();
      } else if (event.key.key == SDLK_TAB) {
        ask_data_place();
      }
      break;
    case SDL_EVENT_GAMEPAD_ADDED:
      if (owns_gamepads) {
        if (SDL_Gamepad *gamepad = SDL_OpenGamepad(event.gdevice.which)) {
          gamepads.push_back(gamepad);
        }
      }
      break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
      constexpr int kHeld = 16000;
      constexpr int kLetGo = 10000;
      if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
        const int value = event.gaxis.value;
        if (std::abs(value) >= kHeld && !stick_held) {
          stick_held = true;
          used(true);
          move_focus(value > 0 ? 1 : -1);
        } else if (std::abs(value) <= kLetGo) {
          stick_held = false;
        }
      }
      break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      used(true);
      if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) {
        move_focus(-1);
      } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
        move_focus(1);
      } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH ||
                 event.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
        confirm();
      } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
        queue.push_back(Request{RequestKind::Cancel});
      } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH) {
        ask_data_place();
      }
      break;
    case SDL_EVENT_MOUSE_MOTION:
      if (context != nullptr) {
        mouse_move(event.motion.x, event.motion.y);
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (context != nullptr) {
        used(false);
        mouse_move(event.button.x, event.button.y);
        context->ProcessMouseButtonDown(SDL_BUTTON_LEFT - 1, 0);
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      if (context != nullptr) {
        context->ProcessMouseButtonUp(SDL_BUTTON_LEFT - 1, 0);
      }
      break;
    case SDL_EVENT_MOUSE_WHEEL: {
      constexpr float kWheelDp = 60.0F;
      scroll(-event.wheel.y * kWheelDp * context->GetDensityIndependentPixelRatio());
      break;
    }
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP: {
      if (context == nullptr) {
        break;
      }
      finger(event);
      break;
    }
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: {
      drop_fine();
      apply_display_scale();
      apply_dimensions();
      break;
    }
    default:
      break;
    }
  }
};

namespace {
// Windows shows a new window white until something is drawn in it. Wayland maps
// a window with its first picture by itself.
#ifdef SDL_PLATFORM_WINDOWS
constexpr SDL_WindowFlags kFirstShown = SDL_WINDOW_HIDDEN;
#else
constexpr SDL_WindowFlags kFirstShown = 0;
#endif
} // namespace

View::View(Session &session, ViewOptions options) : impl_(std::make_unique<Impl>()) {
  impl_->session = &session;
  impl_->options = std::move(options);
}

View::~View() {
  close();
}

bool View::open() {
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    impl_->error = std::string{"SDL video is unavailable: "} + SDL_GetError();
    return false;
  }
  impl_->owns_sdl_video = true;

  const int width = std::max(320, impl_->options.width);
  const int height = std::max(240, impl_->options.height);
  impl_->hosted = impl_->options.host_renderer != nullptr;
  if (impl_->hosted) {
    impl_->renderer = impl_->options.host_renderer;
    impl_->window = SDL_GetRenderWindow(impl_->renderer);
    if (impl_->window == nullptr) {
      impl_->error = std::string{"the host renderer has no window: "} + SDL_GetError();
      close();
      return false;
    }
  } else if (impl_->options.offscreen) {
    // An offscreen target: same renderer interface, arbitrary size, and no
    // dependency on a display large enough to hold it.
    impl_->surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
    if (impl_->surface == nullptr) {
      impl_->error =
          std::string{"the offscreen setup surface could not be created: "} + SDL_GetError();
      close();
      return false;
    }
    impl_->renderer = SDL_CreateSoftwareRenderer(impl_->surface);
    if (impl_->renderer == nullptr) {
      impl_->error =
          std::string{"the offscreen setup renderer could not be created: "} + SDL_GetError();
      close();
      return false;
    }
  } else {
    // Full pixel density: without it a 2.5x desktop gets a 960x540-pixel
    // buffer, a 384x216 dp layout, stretched by the compositor.
    // Never larger than the display: an 800x600 screen otherwise clips the
    // screen's left edge off where no window manager moves it back.
    int window_width = width;
    int window_height = height;
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
      window_width = std::min(window_width, usable.w);
      window_height = std::min(window_height, usable.h);
    }
    impl_->window =
        SDL_CreateWindow(impl_->options.window_title.c_str(), window_width, window_height,
                         SDL_WINDOW_HIGH_PIXEL_DENSITY | kFirstShown |
                             (impl_->options.resizable ? SDL_WINDOW_RESIZABLE : 0));
    if (impl_->window == nullptr) {
      impl_->error = std::string{"the setup window could not be created: "} + SDL_GetError();
      close();
      return false;
    }
    impl_->show_when_drawn = kFirstShown != 0;
    if (impl_->options.icon != nullptr && !SDL_SetWindowIcon(impl_->window, impl_->options.icon)) {
      SDL_Log("setup_ui: the window icon was not applied: %s", SDL_GetError());
    }
    impl_->renderer = SDL_CreateRenderer(impl_->window, nullptr);
    if (impl_->renderer == nullptr) {
      impl_->renderer = SDL_CreateRenderer(impl_->window, "software");
    }
    if (impl_->renderer == nullptr) {
      impl_->error = std::string{"the setup surface could not be created: "} + SDL_GetError();
      close();
      return false;
    }
  }
  if (!impl_->hosted) {
    SDL_SetDefaultTextureScaleMode(impl_->renderer, SDL_SCALEMODE_NEAREST);
    // A pad is enough to answer the screen on a handheld. One that cannot be
    // read leaves the keyboard and the pointer; an offscreen view asks nobody.
    impl_->owns_gamepads = !impl_->options.offscreen && SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  }

  impl_->design = std::make_unique<Document>(impl_->options.design);
  const char *driver = SDL_GetRendererName(impl_->renderer);
  if (driver != nullptr && std::string_view(driver) == SDL_SOFTWARE_RENDERER) {
    auto software = std::make_unique<PictureRenderer>();
    impl_->painter = software.get();
    impl_->render_interface = std::move(software);
  } else {
    impl_->render_interface = std::make_unique<SdlRmlRenderer>(impl_->renderer);
  }
  impl_->system_interface = std::make_unique<SetupSystemInterface>();
  impl_->file_interface = std::make_unique<SetupFileInterface>(*impl_->design);
  Rml::SetRenderInterface(impl_->render_interface.get());
  Rml::SetSystemInterface(impl_->system_interface.get());
  Rml::SetFileInterface(impl_->file_interface.get());
  if (!Rml::Initialise()) {
    impl_->error = "RmlUi could not be initialised";
    close();
    return false;
  }
  impl_->rml_initialised = true;

  const std::string font =
      impl_->options.font_path.empty() ? default_font_path() : impl_->options.font_path;
  if (font.empty()) {
    impl_->error = "no usable UI font was found; name one in ViewOptions::font_path";
    close();
    return false;
  }
  if (!impl_->load_font(font, Rml::Style::FontWeight::Normal) ||
      (!impl_->options.bold_font_path.empty() &&
       !impl_->load_font(impl_->options.bold_font_path, Rml::Style::FontWeight::Bold))) {
    close();
    return false;
  }

  impl_->context = Rml::CreateContext("setup", Rml::Vector2i{width, height});
  if (impl_->context == nullptr) {
    impl_->error = "the setup context could not be created";
    close();
    return false;
  }
  impl_->apply_display_scale();
  impl_->apply_dimensions();
  impl_->document = impl_->context->LoadDocumentFromMemory(impl_->design->markup(), "setup.rml");
  if (impl_->document == nullptr) {
    impl_->error = "the setup document could not be loaded";
    close();
    return false;
  }
  impl_->document->Show();
  impl_->apply_dimensions();
  impl_->find_parts();
  impl_->show_pictures();
  impl_->listen_to_buttons();
  impl_->running = true;
  impl_->refresh();
  return true;
}

void View::close() {
  impl_->own_chooser.reset();
  impl_->system_dialog.reset();
  impl_->focus.clear();
  impl_->shown.clear();
  impl_->parts = {};
  impl_->state.clear();
  impl_->mark.clear();
  if (impl_->document != nullptr) {
    impl_->document->Close();
    impl_->document = nullptr;
  }
  if (impl_->context != nullptr) {
    Rml::RemoveContext("setup");
    impl_->context = nullptr;
  }
  if (impl_->rml_initialised) {
    Rml::Shutdown();
    impl_->rml_initialised = false;
  }
  impl_->listeners.clear();
  impl_->font_data.clear();
  impl_->drop_fine();
  impl_->painter = nullptr;
  impl_->render_interface.reset();
  impl_->system_interface.reset();
  impl_->file_interface.reset();
  for (SDL_Gamepad *gamepad : impl_->gamepads) {
    SDL_CloseGamepad(gamepad);
  }
  impl_->gamepads.clear();
  if (impl_->owns_gamepads) {
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    impl_->owns_gamepads = false;
  }
  if (impl_->hosted) {
    impl_->renderer = nullptr;
    impl_->window = nullptr;
  }
  if (impl_->renderer != nullptr) {
    SDL_DestroyRenderer(impl_->renderer);
    impl_->renderer = nullptr;
  }
  if (impl_->window != nullptr) {
    SDL_DestroyWindow(impl_->window);
    impl_->window = nullptr;
  }
  if (impl_->surface != nullptr) {
    SDL_DestroySurface(impl_->surface);
    impl_->surface = nullptr;
  }
  if (impl_->owns_sdl_video) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    impl_->owns_sdl_video = false;
  }
  impl_->running = false;
}

bool View::running() const noexcept {
  return impl_->running;
}

std::vector<Request> View::poll() {
  std::vector<Request> requests;
  requests.swap(impl_->queue);
  return requests;
}

bool View::take_second_request() {
  return std::exchange(impl_->second_asked, false);
}

bool View::take_data_place_request() {
  return std::exchange(impl_->data_asked, false);
}

void View::choose(DialogRequest request, std::string heading, Way way) {
  if (impl_->running) {
    impl_->choose(std::move(request), std::move(heading), way);
  }
}

bool View::choosing() const {
  return impl_->choosing();
}

std::optional<std::vector<std::filesystem::path>> View::take_choice() {
  return std::exchange(impl_->chosen, std::nullopt);
}

void View::frame() {
  if (!impl_->running) {
    return;
  }
  if (!impl_->hosted) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      // A game that asks while it runs has a window of its own.
      SDL_Window *const window = SDL_GetWindowFromEvent(&event);
      if (window == nullptr || window == impl_->window) {
        impl_->handle_event(event);
      }
    }
  }
  impl_->refresh();
  impl_->lay_out();
  impl_->draw();
  SDL_RenderPresent(impl_->renderer);
  if (impl_->show_when_drawn) {
    impl_->show_when_drawn = false;
    SDL_ShowWindow(impl_->window);
  }
  impl_->session->validate_if_ready();
}

void View::handle_event(const SDL_Event &event) {
  if (impl_->running) {
    impl_->handle_event(event);
  }
}

void View::finish() {
  impl_->running = false;
}

const std::string &View::last_error() const noexcept {
  return impl_->error;
}

bool View::capture(std::vector<std::uint32_t> &pixels, int &width, int &height) {
  pixels.clear();
  width = 0;
  height = 0;
  if (impl_->renderer == nullptr) {
    return false;
  }
  // Draw into the frame that is about to be read: the swap chain's contents
  // after a present are undefined, so a capture that reads the presented
  // buffer would report an empty frame for a screen that rendered fine.
  impl_->lay_out();
  impl_->draw();
  SDL_Surface *surface = SDL_RenderReadPixels(impl_->renderer, nullptr);
  if (surface == nullptr) {
    return false;
  }
  SDL_Surface *converted = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_ARGB8888);
  SDL_DestroySurface(surface);
  if (converted == nullptr) {
    return false;
  }
  width = converted->w;
  height = converted->h;
  pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  const auto *source = static_cast<const std::uint8_t *>(converted->pixels);
  for (int row = 0; row < height; ++row) {
    const auto *line = source + static_cast<std::size_t>(row) * converted->pitch;
    for (int column = 0; column < width; ++column) {
      std::uint32_t value = 0;
      std::memcpy(&value, line + static_cast<std::size_t>(column) * 4, sizeof value);
      pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(width) +
             static_cast<std::size_t>(column)] = value;
    }
  }
  SDL_DestroySurface(converted);
  return true;
}

} // namespace setup_ui
