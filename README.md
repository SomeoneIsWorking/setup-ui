# setup-ui

An in-app first-run setup screen for native game ports. A port that needs
player-supplied files (disc images, ROMs, disk sets) shows this screen inside
its own SDL3 window — no browser, no system message box, no LAN transfer. The
screen renders through RmlUi (HTML/CSS-like markup) and asks for files in the
system's own window, or through the consumer's own picker.

- **`Session`** owns what the title requires, what the player has provided,
  where the chosen bytes are staged, and when the consumer's validator runs. It
  never decides whether a file is the right one.
- **`View`** owns the SDL3 window/renderer, the RmlUi context, embedded markup
  and styling, input, and the requests the player makes (choose, start, cancel).
- **Consumers own** a picker of their own where they need one, file identity and validation,
  persistence, and the decision to start.

The screen scales with the display: RmlUi's dp unit is mapped from
`SDL_GetWindowDisplayScale`, so a phone (≈3x) and a desktop (1x) render the
same layout at the same apparent size, and `assets/setup.rcss` has the layout for wide, upright and
short screens.

A title gives the screen its picture, emblem and accent colour, or a document and
stylesheet of its own: [docs/design.md](docs/design.md).

## Consuming

CMake target `setup_ui::setup_ui` (C++20). Resolved like the ports resolve
their shared checkouts:

- RmlUi: `SETUP_UI_RMLUI_DIR` or a sibling `../RmlUi` / `../../RmlUi` checkout
  (the port builds it static with the debugger off).
- SDL3: `find_package(SDL3)` from the consumer's own toolchain.
- Freetype: RmlUi's font engine, from the first source that provides it — a
  `Freetype::Freetype` the consumer already declared (Android takes it from the
  shared Android prefix), a Freetype CMake package on the host, or a Freetype
  checkout at `SETUP_UI_FREETYPE_DIR` / `../freetype` built here as a static
  library. A packaged product links the static build so it ships no font-engine
  runtime it would have to bundle; the browser toolchain's Freetype port is used
  through the same target.
- Fonts: resolved from the host at runtime (a system sans on desktop: Segoe UI,
  Arial or Tahoma from the Windows directory's `Fonts` on Windows,
  `/system/fonts/Roboto-Regular.ttf` on Android); no font asset is bundled.

```cpp
setup_ui::Session session(config, session_options, validator);
setup_ui::View view(session, view_options);
if (!view.open())
  return view.last_error();
while (view.running()) {
  for (const setup_ui::Request &request : view.poll()) {
    if (request.kind == setup_ui::RequestKind::Browse)
      view.choose({.kind = setup_ui::DialogRequest::Kind::Files}, "The game's files");
    else if (request.kind == setup_ui::RequestKind::Start)
      session.validate_if_ready();
  }
  if (const auto chosen = view.take_choice(); chosen && !chosen->empty()) {
    std::string error;
    session.add_selected(*chosen, error);
  }
  view.frame();
}
```

A config comes in one of two shapes.

**A named set.** `Config.files` lists the exact file names the port needs, and
`Config.accepts_archive` lets one bounded archive stand in for the whole set: a
`.zip`, or whatever `Config.archive_extensions` names for the validator to read. A
partial selection is not a failure: the session reports
`Still needed: <names>` so the screen tells the player what is missing.
Benefactor's three disk images are this shape.

**One selection the port judges itself.** `Config.files` holds a single
`FileSpec` with an empty `name`, and whatever one path the player chooses
satisfies it — a ROM, a disc image, an original installer, an archive, or an
existing install directory. The session never guesses from the name; the
Validator decides. Choosing again replaces the previous choice. LF2's single
Little Fighter 2 install is this shape.

`Config.placement` says what the Validator is handed. `Placement::Stage` (the
default) copies the chosen bytes into a private directory, so the port holds
its own complete set. `Placement::Adopt` hands over the player's own location
unchanged, which is what a port needs when the selection is a directory or a
file whose siblings are part of the install — copying that file alone would
lose them. Nothing is copied under `Adopt`, so `SessionOptions` and its byte
bound do not apply and the consumer owns every bound on what it reads.

`Session::discard_stale_staging` prunes the staging directory a killed process
left behind (Android force-stop, a crash), which its destructor never removed.

A port that already has a window open sets `ViewOptions::host_renderer`: the
screen is drawn with that renderer in its window, the view creates and destroys
neither, and the port's own event loop hands each event to
`View::handle_event`. Either way a gamepad answers the screen: its south button
or Start does what Return does (browse, or start once the set is ready) and its
east button dismisses. A view with its own window opens the pads itself; a
hosted one reads the pads its port opened.

`ViewOptions` also carries `density_ratio` (0 = auto from the display scale) and
`offscreen` (render into an exactly sized software surface), so a
phone-sized viewport can be captured for verification on another host.

## Where the player's data is kept

A port that wants the player to choose uses `setup_ui/data_place.h` (no window, no SDL) and shows the choice
on the screen:

- `DataPlace` answers which folder is in use: the portable one beside the program (`user/`, which counts by
  being there), the folder the player chose, or the system's usual one.
- `Config::data_place` is the line the screen shows, `Config::data_place_label` its button;
  `View::take_data_place_request()` says the player asked (the button, Tab, a pad's north button). Empty, the
  screen shows nothing of it, so a port without the choice needs no change.
- The port opens its folder picker, hands the folder to `DataPlace::choose()` (a reason comes back when it will
  not do), closes, and starts itself again. First thing on every start it calls `settle()`, which moves the
  data, then `current()`; `missing()` says that the chosen folder's drive is not there.

z3d is the first consumer (`app/src/players_data.cpp`, `folder_setup.cpp`, `restart.cpp`).

## Choosing a file or a folder

Choosing is the system's job, with a pad in use too. A port on this screen makes one call when the player asks to
browse, and goes on with its loop:

```cpp
if (request.kind == setup_ui::RequestKind::Browse)
  view.choose({.kind = setup_ui::DialogRequest::Kind::File,
               .filters = {{"Disc image", "chd;cue;bin"}, {"All files", "*"}}},
              "The game's disc");
// each time round:
if (const auto chosen = view.take_choice(); chosen && !chosen->empty())
  session.add_selected(*chosen, error);
```

`choose` opens the system's window. Where the system has none, it shows a list on the screen instead, which a
gamepad alone can work: up and down, the shoulders for ten rows, south opens or picks, east goes up, west or Start
takes the folder or the files marked, Select shows the other kind of files, north gives up. `Config::chooser` holds
its words and `ViewOptions::log` hears what it does. `Kind::Files` and `Kind::Folder` choose several files or a folder. A request
without a `start` opens in the folder the last one ended in, so a refused file is no walk from the home folder.

A port without this screen uses `setup_ui/system_dialog.h` directly: `SystemDialog` opens the window and `answer()`
says Open, Chosen, Dismissed or Failed (no such window there).

A test run sets `SDL_FILE_DIALOG_DRIVER=none` in the environment, so that no window opens on somebody's desktop; it
walks the list. An Android port keeps its own picker, since an app may not list the player's folders there.

`Session::refuse(reason)` shows a reason of the port's own as a refusal, with nothing counted as provided.

## A context without a window

`setup_ui/picture_renderer.h`: `PictureRenderer` is an RmlUi render interface that draws a context into a picture in
memory (premultiplied RGBA), for a program whose window is not SDL's. The program shows the picture its own way and
gives keys and the mouse to the `Rml::Context` itself.

## Adopting this in a port

A port that makes a player find a ROM, disc image, or install on their own —
through a terminal argument, an environment variable, or a system message box —
replaces that with this screen. Two ports have done it and are worth reading
before a third: **Benefactor** (`src/platform/setup_flow.cpp`, three named disk
images, staged) and **LF2** (`runtime/ui/setup_screen{,_policy}.cpp`, one
judged location, adopted). A single-ROM emulator port is LF2's shape.

Decide two things before writing anything:

1. **Named set or one judged selection.** If the port needs specific files it
   can name, list them and let a ZIP stand in. If a player may point at any one
   of several differently named things that all mean "the game" — a `.gb`, a
   `.zip` of it, an installer, a folder — use the single unnamed `FileSpec` and
   put the knowing in your Validator. Do not try to recognise a ROM by
   extension in the config; extensions are not identity.
2. **Stage or Adopt.** Stage when the port wants its own private copy and the
   selection is a self-contained file. Adopt when the selection is a directory,
   or a file whose neighbours are part of the install. Adopt also suits a port
   whose own resolver already copies or extracts into user data, since staging
   would be a second copy of the same bytes.

What stays yours, not this module's: the platform picker, the title's identity
and validation, where an accepted selection is persisted (the OS user-data
directory — never the checkout or the mount), and the Android commit of a
staged tree. What belongs here instead of in your port: anything about how the
screen looks, lays out, or reads.

Three things that have bitten a consumer:

- **Reuse the RmlUi target you already have.** A title that links RmlUi for its
  own UI must `add_subdirectory` this module *after* RmlUi and SDL3; the build
  reuses an existing `RmlUi::RmlUi` rather than configuring a second copy.
- **RmlUi version skew is this module's problem, not yours.** If something here
  fails to compile against the RmlUi your port pins, fix it here to use API
  every pinned version has. Bumping a consumer's RmlUi to adopt a setup screen
  is the wrong way round.
- **Verify at a landscape handset, not just a desktop window.** 2340x1080 at
  density 3.0 is 780x360 dp and is the shortest viewport this screen meets.
  Capture it with `ViewOptions::offscreen` plus `tools/frame_png.py` and look
  at whether Start and the footer are on screen.

## Verifier

`uv run --frozen python tools/verify.py` runs Python lint, the CMake build,
clang-tidy against the real compile database, and the CTest suite (staging and
validation, archive replacement, partial-selection wording, stale staging,
embedded-asset identity, and the phone-viewport density check). No game files
are build inputs.

Built with AI assistance (Claude and other LLMs).
