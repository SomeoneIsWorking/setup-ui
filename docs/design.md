# A title's own look

`setup_ui/design.h` is what a title gives: `ViewOptions::design`. Nothing given is the built-in look
in the default accent.

## The built-in layout

`picture`, `emblem` and `accent`, with the PNG files in `files`. The picture fills the screen
(`picture_align` says which part stays in sight), the words stand on a darkened side of it, the
emblem beside them or, on an upright screen, above. `ViewOptions::font_path` and `bold_font_path`
may name a font in `files` too.

The picture is a background: dark, about half as colourful as the art it comes from, with nothing bright behind the
words. An emblem is for a picture with a calm place to hold it; over a busy or bright scene leave it out.

`Config` has the words of each state: `refused_title`, `accepted_title`, `copying_title`,
`copying_message`; `second_label` for a second way to go on (`View::take_second_request`),
`cancel_label` for a button that leaves, `details_label` for the switch beside a refusal.

## A document of its own

`document` (RML) and `stylesheet` (RCSS, linked as `setup.rcss`), with the images and fonts they name
in `files`, by plain name. The screen fills and works these elements by id; leave out what the design
does not show.

| id | what it gets |
|---|---|
| `screen` | the state classes below; hidden (`away`) while the built-in list is up |
| `title`, `message`, `hint`, `footer` | the config's words, `title` by state |
| `status` | the reason of a refusal, what is missing, or the accepted words; class `rejected` or `accepted` |
| `rows` | a `div.row` for each required file, `provided` once it is there, holding `.mark` and `.label`; class `single` when there is only one |
| `browse`, `start`, `again`, `second`, `cancel` | buttons, with the config's words except `start`; `start` has the class `disabled` until the set is complete |
| `details-toggle` | the switch for `hint` (or the refusal's own `Refusal::details`): puts `details` on `screen` and takes it off |
| `progress`, `progress-fill`, `progress-text`, `progress-share` | the bar (class `running`), its filled width, the consumer's words and the percentage |
| `data`, `data-place`, `data-change` | where saves are kept; `data` has the class `shown` when the port offers it |
| `emblem`, `backdrop` | the design's `emblem` and `picture`, if it gives them |
| `picker`, `picker-title`, `picker-path`, `picker-rows`, `picker-count`, `picker-buttons` | the list of folders and files where the system has no file window. All six are needed; copy their part of the built-in stylesheet, whose row height (34dp) the list counts on |

`#screen` always has exactly one of `collecting`, `refused`, `ready`, `accepted`. Beside it:
the class a refusal brought (`Session::refuse`'s `Refusal::mark`), `copying` while a copy runs, `choosing` while a file is being picked, `details` while the details
are open. An element with nothing to say has the class `empty`.

What the stylesheet has to do itself:

- hide by state: nothing is hidden for it (`.copying #actions { display: none; }`);
- mark the button a pad or the keys are on, `:focus-visible`. The arrows and the stick go over every
  button that is visible, top to bottom, and a confirm presses the lit one;
- give sizes in `dp`: a `px` is a pixel drawn, which may be half a pixel shown;
- let a column that can grow longer than a small phone scroll (`overflow: hidden auto`): a finger,
  the wheel and the focus move it;
- leave shadows and `linear-gradient` out: they need shaders SDL's 2D renderer has not.
  `horizontal-gradient`, `vertical-gradient`, `image(...)`, borders and round corners are drawn.

The window's safe area is the body's padding, so a full background belongs on an absolute element.

## Seeing it

`build/setup_ui_preview OUT.png state=refused size=1080x2340 scale=2.6 document=… stylesheet=… file=…`
draws one state without a window; `tools/preview.cpp` lists the options.
