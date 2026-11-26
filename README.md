# FView

A file viewer for Windows and Linux that opens files of any size at once — a 10 GB log
the moment you open it — and lets you move anywhere in them without reading the whole
file. It shows text, a hex dump, or the readable strings in a binary file, and it can
search, bookmark, print and export what it shows.

FView reads only what is on screen, a few megabytes at a time, so memory use stays small
whatever the file size. Positions are byte offsets, so jumping to the end of a huge file,
or to any offset in it, is immediate. A file that is still growing, such as a live log,
can be refreshed to show what has been added.

There are two programs:

- **`fview`**, the viewer: a native Windows application (Direct2D) and a Qt 6 application
  on Linux, sharing one engine.
- **`fviewcli`**, the same formatters on the command line: write a file, or part of one,
  formatted as the viewer shows it, to standard output or a file.

This is FView V5: the fifth generation of a viewer that began long ago, and the first one
published. Its versions are 5.x.

## Download

Windows builds are on the [Releases](https://github.com/JurekM/FViewV5/releases) page: a
zip holding `fview.exe` and `fviewcli.exe`, signed by Maze Solutions LLC, with a SHA-256
checksum beside it. Unzip anywhere and run; nothing is installed.

On Linux, build from source: see [BUILDING.md](BUILDING.md).

## The viewer

Open a file with File > Open, by naming it on the command line (`fview app.log`), or,
after `fview --register`, from the file manager's Open With menu (on Windows, the
"Open with FView" context menu entry).

| Keys | |
|---|---|
| Ctrl+O, Ctrl+F4 | Open, close |
| Ctrl+Home, Ctrl+End, Page Up/Down, arrows | Move through the file |
| Ctrl+G | Go to a byte offset (`9G`, `0x1F40`, `-4K` from the end) |
| Ctrl+F, F3, Shift+F3 | Find, find next, find previous |
| Ctrl+F2, F2, Shift+F2, Ctrl+Shift+F2 | Toggle, next, previous, clear bookmarks |
| Ctrl+Shift+T, Ctrl+Shift+H, Ctrl+Shift+S | Text, hex dump, strings |
| Ctrl+W | Wrap long lines to the window |
| Ctrl++, Ctrl+-, Ctrl+0 | Zoom in, out, reset; also Ctrl+mouse wheel |
| F5 | Refresh: read the file again, including what a growing file added |
| Ctrl+C, Ctrl+A | Copy the selection, select all |
| Ctrl+P, Ctrl+E | Print, export |
| Ctrl+, | Settings |
| Alt+1 … Alt+9 | Recent files |

Other things worth knowing:

- **Mark All**, in the Find bar, bookmarks every line that matches. Bookmarks can be saved
  per file (Bookmarks > Save Bookmarks).
- **Titles**: select a few lines — column headings, say — and View > Save Selection as
  Titles pins them above the view and repeats them on every printed page.
- **Export** writes the whole file, from the current position, the selection, or only the
  bookmarked lines, formatted as on screen.
- **A part of the file that cannot be read** (a failing disk, a dropped network share) is
  shown as one error line in its place, and everything around it stays readable. Edit >
  Next Error moves between the error lines on screen.
- **Colours** come as schemes: FView (the default) and Winter are built in, and the
  Settings dialog's Display tab loads any `<name>.colors` file kept beside the settings.

The viewer accepts the same start options as `fviewcli`, so `fview app.log --find
Exception --before 5` opens at the first Exception with five lines of lead-up above it.
`fview --help` lists them.

## fviewcli

```
fviewcli [options] <file>
```

It writes the input, formatted as the viewer shows it, to standard output (or to a file
with `-o`). A start, a filter and a limit choose what is written:

```
fviewcli --line -20 app.log                       the last 20 lines
fviewcli --position 9G --before 10 --count 50 app.log
fviewcli --find Exception --before 5 --count 20 app.log
fviewcli --matching ERROR --count 10 app.log      the first 10 lines containing ERROR
fviewcli -f hex --count 32 image.png              a hex dump of the first 32 rows
```

On Windows, where no `head`, `tail`, `grep` or `xxd` ship, this covers much of what they
do. Elsewhere it filters what the viewer shows rather than raw lines: with wrap on, a
match is a piece of a long line, cut to the wrap width.

Exit codes: 0 written, 1 nothing found, 2 error, 3 written with read errors.
`fviewcli --help` has the full guide, and `--help=text`, `--help=hex` and `--help=strings`
list each formatter's options.

## Where FView keeps things

| | Windows | Linux |
|---|---|---|
| Settings | `%APPDATA%\FView\settings.json` | `~/.config/fview/settings.json` |
| Colours | `colors.json` in the same folder | the same |
| Saved bookmarks | `bookmarks.txt` in the same folder | the same |
| Logs | `%TEMP%\fview_*.log` | `$TMPDIR` or `/tmp`, `fview_*.log` |

On Linux the folder follows `$XDG_CONFIG_HOME` when it is set. Settings are written only
when something changes them: OK in the Settings dialog, Page Setup, View > Show Gutter,
and opening a file (the recent-files list). One log is written per session and kept for a day; Help > Detailed Logging adds
detail for the rest of the session, and Help > Open Log Folder shows where they are.

## Building and contributing

[BUILDING.md](BUILDING.md) has the build, for both platforms. [CONTRIBUTING.md](CONTRIBUTING.md)
has the code style and the rules a change is expected to follow.

## License

MIT; see [LICENSE](LICENSE). The libraries FView uses are listed, with their licenses, in
[THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
