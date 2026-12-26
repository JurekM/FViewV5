# Contributing to FView

Read [AGENTS.md](AGENTS.md) first: it describes how the code is put together and the rules
that keep the two platforms in step. If you use a coding agent, have it read that file
before planning a change. [BUILDING.md](BUILDING.md) has the build.

For a substantial change — a new formatter, a new dependency, a change to the settings
file or the command line — open an issue to discuss it before writing it. Keep pull
requests focused: one change, with its tests.

Coding agents may help. You remain responsible for understanding the change, reviewing
what the tool produced and explaining it in review. Say in the pull request if an agent did
a substantial part of the work, and which.

## What a pull request needs

- What was wrong or missing, and what it does now.
- The tests you ran, on which platforms and configurations — **Debug and Release**, since
  they read files in different chunk sizes (see BUILDING.md) — and anything you could not
  run. A change to either GUI says whether it was tried by hand, because the GUIs are not
  covered by the test suite.
- Anything that changes the settings file, the command line or a dependency.

Contributions are under the project's MIT license.

## Code style

The project follows the [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/)
rather than a company style guide. `.clang-tidy` enforces naming and much of the rest; run it
on what you change. There is no `.clang-format`: the layout rules below are kept by hand.

**Naming**

- Types `PascalCase`; functions and variables `camelCase`; private members `_camelCase`;
  constants `UPPER_CASE`, including `constexpr` locals.
- Namespaces `camelCase`. All of `common/` is in `namespace fview`; sub-namespaces
  (`fview::style`, `fview::optionNames`) are for a domain with its own vocabulary, not a bag
  of constants. Before naming one, check that no variable of that name would shadow it.
- `guiwin32/`, `guilinux/` and `fviewcli/` are executables, and their classes stay
  unnamespaced. An executable may add to `namespace fview` only the platform's half of
  something `common/` has: `convertToWide()` beside `FormattedBlockT`, `m2w()` beside
  `TextConvert.h`, the shell registration each platform provides. Free functions of its own
  go in a namespace of its own, such as `fviewqt`.

**Layout**

- Allman braces, two-space indent, braces on every `if`, `for` and `while`, even one line.
- Lines up to about 100 columns.

**Writing it**

- Initialise with braces: `Type value{expr};`, not `Type value = expr;`.
- **Every member has an initialiser**, class types included (`std::string _query{};`). Then
  a member without one is plainly a mistake, and easy to find.
- Prefer `<` and `<=` over `>` and `>=`: `0 < count`, not `count > 0`.
- Guard clauses at the top of a function are fine. Further in, nest instead of returning
  early, and use if-init (`if (auto x{f()}; x)`) to keep a variable's scope small. Past
  about three levels of nesting, extract a function.
- `const` wherever it applies, and `[[nodiscard]]` on functions whose result matters.
- Comments say why, not what. A comment that explains a reason others might "fix" away is
  the most useful kind.

## Rules that keep the code honest

- **Shared before platform.** Anything that is not drawing or windowing belongs in
  `common/`, with tests, and both GUIs call it. Two copies of one rule drift apart; that is
  how most cross-platform bugs here began.
- **Both GUIs.** A user-visible change is made on Windows and Linux in the same pull
  request, or the pull request says what the other platform still needs.
- **Text the user reads**, in the status bar or a message, is written in `common/`
  (`StatusBarText.h`), never in one GUI.
- **No message boxes** for outcomes: they go to the status line.
- **Tests for anything testable.** A test of reading or stitching checks that the byte
  ranges of the lines cover the file with no gap and no overlap — a count of lines does not
  notice a line cut short.
- **Logging** is meant to be read, so the level of a new line matters: `error` for a
  failure the user will notice, `warn` for a fallback to a default, `info` for one line per
  user action or outcome (never per chunk, paint or message), `debug` for per-request
  detail, and `trace` for anything per message or per paint, or with a costly argument.
  Release builds compile `trace` out; anything needed to diagnose a user's problem must be
  at `debug` or above.
- **Settings** are saved only on an explicit action, never on exit, and every save writes
  the whole settings object — so validate a value before it reaches the live settings.
