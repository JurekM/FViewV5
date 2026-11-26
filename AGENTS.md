# Guidance for coding agents

Read this before changing FView, then follow [CONTRIBUTING.md](CONTRIBUTING.md) for the
code style and the rules a change must keep, and [BUILDING.md](BUILDING.md) for the build.

## What FView is

A viewer for files of any size. A platform-neutral engine (`common/`, `namespace fview`)
reads and formats; two GUIs draw: `guiwin32/` (Win32, Direct2D/DirectWrite, UTF-16) and
`guilinux/` (Qt 6 Widgets, UTF-8). `fviewcli/` runs the same formatters on the command line.
`tests/` is one GoogleTest suite, and everything in it runs on both platforms except a few
Windows-only suites.

## How the engine works

- **Positions are byte offsets**, never line numbers. Scrolling, bookmarks, Go To and search
  results are all offsets, so any place in any file is reachable directly.
- **Files are read in chunks** — 4 MB in Release, 4 KB in Debug (`Manager.h`) — on a worker
  thread, and formatted into blocks of lines (`FormattedData.h`). The small Debug chunk is a
  bug-surfacing device: chunk boundaries are where reading goes wrong, so a Debug-only defect
  is a real defect, never a minor one.
- **`Manager`** runs one read: start, restart at an offset in a direction (forward,
  backward, or back-then-forward for a jump), and `getNext()`, which drains every chunk the
  request needs. Formatters (`PlainTextFormatter`, `HexDumpFormatter`, `StringsFormatter`)
  turn a chunk into lines; a line cut by a chunk boundary is marked incomplete and read
  again whole by the next chunk.
- **`LineCacheT`** holds the blocks the screen needs, stitches neighbouring reads together,
  and evicts by position in the file, never by counting. Add a read's blocks with
  `addBlocks()`, never one `addBlock()` at a time.
- **`ScrollModelT`** is the scroll state machine both GUIs share; **`DataProviderT`** owns
  the worker thread that feeds the cache; **`ContentSearchControllerT`** and
  **`SearchWorker`** run Find and Mark All off the GUI thread.
- **Walks over the whole file** — print, export, search — go one chunk window at a time
  (`ChunkWindowWalk.h`), so memory stays one chunk at any file size.
- **A failed read** becomes one error line standing for exactly the bytes that read asked
  for, placed among the other lines. Walks count failures and carry on to the end.
- **How a line looks** is decided in one place: `compose()` (`StyleComposer.h`) turns the
  line's state — bookmarked, current, matched, selected, an error — into styled runs, and
  both renderers paint what it returns. A renderer that blends or tints on its own is a
  second implementation, and it will drift.
- **Settings** (`Settings.h`) are split by medium and by kind: how the screen and the page
  look (`appearance`), how they are arranged (`layout`), and the printer. Colours live in
  their own file, `colors.json` (`ColorSchemes.h`).

## How the GUIs work

- Each GUI is a thin layer over the shared core: a window, a renderer, menus, dialogs. The
  Windows GUI instantiates the shared templates for `wchar_t`, the Qt GUI for `char`.
- Workers never touch windows. They post through `WorkerNotifier`; Windows turns that into
  `WM_USER_*` messages (`guiwin32/messages.h`), Qt into a queued signal.
- On Windows, the content window never takes keyboard focus; the main window forwards keys
  to it. Act on a scroll bar's release, never on its drag.
- Both GUIs have the same menus, item for item, with `guiwin32/resource.rc` as the
  reference tree.

## Before you finish

- Build and run the tests in **Debug and Release**, on every platform you can.
- Neither GUI is covered by the tests. A change to one is not done until it has been run,
  and the pull request should say what was tried by hand.
- A change visible to users is made in both GUIs, or says what the other still needs.
