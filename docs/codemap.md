# Codemap

setup-ui is one cohesive subsystem: an in-app first-run setup screen for
native game ports, rendered with RmlUi inside the consumer's own SDL3 window.
Ownership is single-level; consumers supply everything title-specific.

| Responsibility | Where | Notes |
|---|---|---|
| Required-file, staged-state, and validation policy | `include/setup_ui/setup_ui.h`, `src/session.cpp` | Owns `Config`/`FileSpec`/`Entry`, staging-directory lifetime, partial-set wording, archive replacement, and the call into the consumer's `Validator`. Never judges file content. |
| Screen presentation and player requests | `src/view.cpp` | Owns the SDL3 window (or draws with a consumer's renderer in its window), RmlUi context, the document's parts by id, the state classes, display-scale mapping, pointer/key/gamepad input, and the `Browse`/`Start`/`Cancel` event queue. |
| A title's look or own document | `include/setup_ui/design.h`, `src/document.{h,cpp}`, `src/file_interface.h`, `src/fonts.{h,cpp}`, `tests/test_design.cpp`, [design.md](design.md) | The markup, sheet, pictures and fonts RmlUi reads; the built-in sheet's colours follow from the accent. |
| The button a pad or the keys are on | `src/focus.{h,cpp}` | Moves over the visible buttons as they stand on the screen. |
| RmlUi render backend over SDL3 | `src/rml_sdl_renderer.{h,cpp}`, `src/png_file.{h,cpp}` | `SDL_RenderGeometry`-based draw with integer handle tables; PNG pictures. Colours stay premultiplied. |
| A context drawn by the CPU into a picture | `include/setup_ui/picture_renderer.h`, `src/picture_renderer.cpp`, `src/soft_canvas.{h,cpp}`, `tests/test_picture_renderer.cpp` | For a program whose window is not SDL's, and for the view on SDL's software renderer. |
| Markup, styling, and embedding | `assets/setup.rml`, `assets/setup.rcss`, `tools/embed_assets.py` | The built-in layout, wide, upright and short; embedded into the library at build time. |
| Where the player's data is kept, and moving it | `include/setup_ui/data_place.h`, `src/data_place.cpp`, `tests/test_data_place.cpp` | Beside the program, a chosen folder or the usual one; a choice is recorded and carried out by the next start. No window. |
| A file or a folder chosen in the system's own window | `include/setup_ui/system_dialog.h`, `src/system_dialog.cpp`, `tests/test_system_dialog.cpp` | Optional; the port keeps its event loop. `View::choose` uses it, and shows the list below on `Failed`. |
| The screen's own list of folders and files | `src/file_list.{h,cpp}` (what is listed and picked, no SDL), `src/drives.{h,cpp}` (the drives above a root on Windows), `src/chooser.{h,cpp}` (the page, its presses), `tests/test_chooser.cpp` | Opened by `View::choose` alone, where the system has no file window. |
| Markup escaping | `src/markup.{h,cpp}` | |
| Tests (shipping screen and session) | `tests/test_setup_ui.cpp` | Staging/validation, archive replacement, partial-selection wording, stale-staging pruning, geometry capture, phone-viewport density. |
| Verification helpers | `tools/preview.cpp` (one state to a PNG), `tools/frame_png.py`, `tools/verify.py` | Offscreen capture to PNG; ruff, CMake, clang-tidy, CTest. |
