# Building FView

FView is C++20, built with CMake 3.21 or later. Each platform has a Debug and a Release
preset (`CMakePresets.json`); every build tree goes under `build/<preset>`.

## Windows

You need **Visual Studio 2026** (version 18). Either free edition will do:

- **Visual Studio Community 2026**, the full IDE, or
- **Build Tools for Visual Studio 2026**, the compiler and tools without the IDE.

Install the **Desktop development with C++** workload. It brings the MSVC compiler, the
Windows SDK, and — through its *C++ CMake tools for Windows* component, ticked by default;
keep it ticked — CMake and Ninja.

The dependencies (curl, nlohmann-json, spdlog, WIL, GoogleTest) are declared in
`vcpkg.json` and installed by vcpkg on the first configure, linked statically. Visual
Studio 2026 includes vcpkg, and its Developer PowerShell and Developer Command Prompt set
`VCPKG_ROOT` to it, so there is nothing more to install. To use a vcpkg of your own
instead, clone it and point `VCPKG_ROOT` at it:

```cmd
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
setx VCPKG_ROOT C:\vcpkg
```

From a **Developer PowerShell** or **Developer Command Prompt** for Visual Studio 2026:

```cmd
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
```

The executables are `build\windows-release\guiwin32\Release\fview.exe` and
`build\windows-release\fviewcli\fviewcli.exe`. Use `windows-debug` for a Debug build
(`guiwin32\Debug\fview.exe`).

In the Visual Studio IDE, open the folder (File > Open > Folder): it reads the presets and
offers the same configurations.

## Linux

You need **GCC 15** — check with `g++ --version` — plus CMake, Qt 6 and the libraries. It
is the only compiler FView is tested with on Linux. `build-essential` (Ubuntu, Debian) and
`gcc-c++` (Fedora, CentOS, RHEL) install the distribution's GCC; where that is older,
install GCC 15 from your distribution and configure with `CXX=g++-15` (or its path). On
CentOS Stream or RHEL a newer GCC comes as a toolset: `sudo dnf install gcc-toolset-16`,
then `source /opt/rh/gcc-toolset-16/enable` in the shell you build from.

On Ubuntu or Debian:

```bash
sudo apt install build-essential cmake qt6-base-dev libspdlog-dev nlohmann-json3-dev \
                 libcurl4-openssl-dev libgtest-dev
```

On Fedora, CentOS Stream or RHEL:

```bash
sudo dnf install gcc-c++ cmake qt6-qtbase-devel spdlog-devel json-devel \
                 libcurl-devel gtest-devel
```

Then:

```bash
cmake --preset linux-release
cmake --build --preset linux-release -j$(nproc)
ctest --preset linux-release
```

The executables are `build/linux-release/guilinux/fview` and
`build/linux-release/fviewcli/fviewcli`. `fview --register` adds it to the desktop's Open
With list (a `.desktop` file under `~/.local/share/applications`); `--unregister` removes
it.

FView is built and tested with Visual Studio 2026 on Windows and, on Linux, with GCC 16.2
on Ubuntu 26.10 and on CentOS Stream 10 (gcc-toolset-16). The continuous-integration build
uses GCC 15.2 on Ubuntu 25.10, so the GCC 15 minimum stays tested.

## Debug and Release differ on purpose

Files are read in chunks: 4 MB in Release, **4 KB in Debug**. The small Debug chunk is
deliberate. The places where reading goes wrong are the chunk boundaries — a line split
across two reads, a quota met exactly at one — and a 4 KB chunk crosses hundreds of them
where 4 MB crosses none. A defect that shows only in Debug is a Release defect that Release
is too coarse to reach; run both before calling a change done.

A Debug build also keeps its settings, bookmarks and colours in the working directory
(`debug-fview.json`, `debug-fview.txt`, `debug-colors.json`), so it never touches a real
installation's, and accepts `--fault-at=<offset>[,<offset>...]` to make reads covering
those offsets fail, for testing how failures are shown.

## Options

| CMake option | Default | |
|---|---|---|
| `BUILD_CLI` | ON | fviewcli |
| `BUILD_TESTS` | ON | the GoogleTest suite and fviewcli's end-to-end tests |
| `BUILD_GUI_WIN32` | ON on Windows | the Windows viewer |
| `BUILD_GUI_LINUX` | ON elsewhere | the Qt viewer |
| `FVIEW_OFFICIAL_BUILD` | OFF | a published release: `--version` reads just `5.0.0` |

Every other build reads `5.0.0 dev-<n> <commit> <time>`, a local build number and the commit
it came from (`-dirty` with uncommitted changes), so two local builds can be told apart. An
official build must come from a committed tree; with uncommitted changes it fails.

`ctest` runs everything: the unit suite (`fviewTests`) and fviewcli's end-to-end tests,
which run the real executable and check its exit code and the exact bytes it writes.
