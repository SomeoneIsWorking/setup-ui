# Project state

## Comparison baseline

Each port implemented its own first-run setup: an Android `AlertDialog` plus a
SAF tree import, a desktop SDL message box plus a native file dialog, and in one
case a bespoke in-page picker. setup-ui replaces those with one in-app screen —
rendered with RmlUi inside the port's own window — driven by the platform's own
file picker.

## Current focus

Benefactor consumes setup-ui on Android and desktop; LF2 consumes the
one-selection shape for its Little Fighter 2 install.

## Capability inventory

| ID | Capability or outcome | State | Evidence or exact gap | Goals |
| --- | --- | --- | --- | --- |
| S001 | The screen renders a title-supplied config (heading, message, rows, hint, footer) from embedded RmlUi assets | verified | `tests/test_setup_ui.cpp` renders the embedded document offscreen and reads its geometry back | G001 |
| S002 | Density-independent layout: the same apparent size on a 1x desktop and a ~3x phone, with narrow- and short-viewport blocks | verified | `test_screen_is_responsive_on_a_phone_viewport` (2728x1264 px at density 3.0) plus desktop and portrait captures at 1x/2.25x | G001 |
| S012 | The whole screen fits a 19.5:9 handset held sideways (360 dp tall): Start is reachable and the footer is on screen | verified | LF2 captures at 2340x1080 density 3.0 before and after the `max-height: 440dp` block; the progress bar reserves no height there until a copy is running | G001 |
| S013 | Every user-facing string on the screen belongs to the consuming title, including the browse button | verified | `Config.browse_label`, `Config.again_label`, `Config.accepted_message`, title/message/hint/footer; LF2 shows "Choose your game files", Benefactor the plural default | G001 |
| S003 | Chosen files are copied into one private child directory per attempt and the consumer's validator runs on the driving thread | verified | `tests/test_setup_ui.cpp` stages files, observes validator ordering and byte counts | G001 |
| S004 | One bounded ZIP stands in for a whole named set | verified | Archive case in `tests/test_setup_ui.cpp`; end-to-end ZIP import verified on the shared API 35 emulator | G001 |
| S005 | A partial selection is reported with the still-missing names; a wrong file or rejected archive reports its own reason | verified | `test_partial_selection_names_what_is_missing`; rejection wording covered by the rejection case | G001 |
| S006 | The staging directory is removed when an attempt ends, and a directory left by a killed process is pruned | verified | `Session` destructor/reset removal plus `test_stale_staging_is_pruned` | G001 |
| S007 | Start is available only for an accepted set | verified | `src/view.cpp` enables Start from the session status; the shared API 35 emulator run shows Start disabled for an incomplete set and the accepted ZIP set transitioning straight into the game | G001 |
| S008 | A port with a picker of its own hands the files over; the screen opens one only when the port calls `View::choose` | verified | Benefactor's Android SAF and desktop SDL dialog integration | G001 |
| S009 | Captured screen output can be inspected on any host | verified | `ViewOptions.offscreen` + `tools/frame_png.py` captures used for the phone-sized and desktop-sized views | G001 |
| S010 | A port that needs one selection it judges itself (a ROM, an original installer, an archive, or an existing install tree) is served by a single unnamed `FileSpec` | verified | `test_one_selection_is_adopted_where_the_player_keeps_it` and `test_one_selection_accepts_a_directory_and_replaces` in `tests/test_setup_ui.cpp` | G001 |
| S011 | `Placement::Adopt` hands the validator the player's own location, including a directory, without copying or applying a byte bound | verified | Both one-selection cases assert no staging directory is created and a `max_file_bytes` smaller than the selection does not reject it | G001 |
| S015 | With no `font_path` (or the consumer's own font missing), the screen finds a system font on Windows, Linux, macOS and Android | partial | `default_font_path` tries Segoe UI, Arial and Tahoma in the Windows directory's `Fonts` (psx-spyro issue 2: the setup screen refused to open on Windows, psxport issue 0232). Gap: shown under Wine only, which also resolves the Linux paths, so no run on real Windows yet | G001 |
| S014 | A port with a window already open hosts the screen on its own renderer and event loop, and a gamepad alone answers it | partial | `ViewOptions::host_renderer` and `View::handle_event`; `test_gamepad_buttons_raise_requests`; z3d's first-run folder screens on its Vulkan SDL renderer (z3d-mods docs/plans/packed-app.md). Gap: no test opens a hosted view | G001 |
| S016 | The player chooses where a port keeps saves and settings, a portable folder included, and what is there moves along | partial | `tests/test_data_place.cpp` (every way between the places, a cut-off and a failed move, a missing drive, another file system); `test_where_the_data_is_kept`; z3d moved to a chosen folder in its window on Linux. Gap: not run on Windows | G001 |
| S017 | A port asks the system's own window for a file, several, or a folder, and learns when there is none to show | partial | `tests/test_system_dialog.cpp` through SDL's Linux path with a stand-in for `zenity`. Gap: not seen on Windows, macOS or the real portal yet | G001 |
| S018 | Where the system has no file window, a list on the screen lets the player choose a file, several, or a folder, with a gamepad alone, the keys, the mouse or a finger | partial | `tests/test_chooser.cpp`: each driven through `View::choose`, frames looked at from 960x540 to 2340x1080. The way from one drive to another ran as a Windows program under Wine. Gap: not seen on the page on Windows | G001 |
| S019 | A port shows a refusal in its own words without passing a selection | verified | `test_a_port_refuses_in_its_own_words` in `tests/test_setup_ui.cpp` | G001 |
| S020 | The title's own picture fills the screen with its emblem beside the state: one headline, one sentence, one filled button, at most one outlined one; one layout, each title giving picture, emblem and accent colour, and a title that gives none still looks finished | partial | `tests/test_design.cpp`; `setup_ui_preview` frames looked at from 640x480 to 2560x1080, upright and wide, with long German words. Drawing: xmen2 `docs/plans/0267-a-new-look-for-setup.md`. Gap: not yet seen in a port, and the user has not judged it | G001 |
| S021 | A title may bring its own document and stylesheet, with the states, requests, input and file window kept here | partial | `docs/design.md`, `test_a_title_brings_its_own_document`. Gap: no port uses one yet; AVPE is the first | G001 |
| S022 | A pad, the keys, the mouse or a finger reaches every button, and a screen longer than its window scrolls | verified | `test_a_pad_presses_the_lit_button`, `test_a_finger_taps_or_drags` | G001 |
| S023 | Without a graphics driver the screen looks the same as with one | verified | `test_the_painter_joins_triangles`; every preview frame is drawn that way | G001 |
| S024 | On a display whose compositor reports no scale (a handheld's or a television's Gamescope), the screen grows with the window instead of drawing tiny words | partial | `apply_display_scale` in `src/view.cpp`; a 3840x2160 preview at 1x looks like 1280x720's. Gap: not seen on a handheld | G001 |
| S025 | A program whose window is not SDL's draws an RmlUi context into a picture in memory, transparent where the document draws nothing | verified | `include/setup_ui/picture_renderer.h`, `tests/test_picture_renderer.cpp`; the view's own frames on SDL's software renderer come from it. First user: AVPE's report form | G001 |

## Not applicable here

- Persistence, publication, and file identity are consumer capabilities; the
  authoritative record lives in each consuming project's `docs/project-state.md`.
