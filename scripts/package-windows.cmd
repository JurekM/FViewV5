@echo off
rem package-windows.cmd -- package a signed official Windows build as a release zip.
rem
rem   scripts\package-windows.cmd [build-folder] [/unsigned]
rem
rem Run from anywhere; the build folder defaults to build\windows-release under the repository.
rem It packages fview.exe and fviewcli.exe from an official build (FVIEW_OFFICIAL_BUILD=ON) that
rem has already been signed. It does not sign: signing is the publisher's own step.
rem
rem   1. fviewcli --version must read "fviewcli <version>" and nothing more: an official build.
rem   2. Both executables must be signed and timestamped (signtool verify /pa /tw).
rem   3. Writes build\package\fview-<version>-windows-x64.zip -- the two executables, README.md,
rem      LICENSE, THIRD-PARTY-NOTICES.txt and licenses\ -- and its .sha256 beside it.
rem
rem /unsigned skips step 2, to check the packaging itself; such a zip is not for release.
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0.."

set "BUILD=build\windows-release"
set "UNSIGNED="
:args
if "%~1"=="" goto argsDone
if /i "%~1"=="/unsigned" (set "UNSIGNED=1") else (set "BUILD=%~1")
shift
goto args
:argsDone

set "GUI=%BUILD%\guiwin32\Release\fview.exe"
set "CLI=%BUILD%\fviewcli\fviewcli.exe"
for %%F in ("%GUI%" "%CLI%") do if not exist "%%~F" (
  echo package: %%~F is missing; build the windows-release preset first.
  exit /b 1
)

rem 1. An official build says its version and nothing else.
set "REPORTED="
for /f "usebackq delims=" %%L in (`""%CLI%" --version"`) do set "REPORTED=%%L"
set "NAME=" & set "VERSION=" & set "EXTRA="
for /f "tokens=1,2,*" %%A in ("!REPORTED!") do (set "NAME=%%A" & set "VERSION=%%B" & set "EXTRA=%%C")
if not "!NAME!"=="fviewcli" goto notOfficial
if not defined VERSION goto notOfficial
if defined EXTRA goto notOfficial
echo package: fviewcli --version reads "!REPORTED!"

rem 2. Signed and timestamped. Exit code 0 only: /tw turns a missing timestamp into 2.
if defined UNSIGNED (
  echo package: NOT checking signatures -- this zip is for checking the packaging only.
) else (
  call :findSigntool
  if not defined SIGNTOOL (echo package: signtool.exe not found; install the Windows SDK. & exit /b 1)
  "!SIGNTOOL!" verify /pa /tw "%GUI%" "%CLI%"
  if not "!errorlevel!"=="0" (
    echo package: both executables must be signed and timestamped before packaging.
    exit /b 1
  )
)

rem 3. Stage, zip, checksum.
set "NAMEVER=fview-!VERSION!-windows-x64"
set "OUT=build\package"
if exist "%OUT%" rd /s /q "%OUT%"
mkdir "%OUT%\!NAMEVER!\licenses" || exit /b 1
copy /y "%GUI%" "%OUT%\!NAMEVER!\" >nul || exit /b 1
copy /y "%CLI%" "%OUT%\!NAMEVER!\" >nul || exit /b 1
for %%F in (README.md LICENSE THIRD-PARTY-NOTICES.txt) do copy /y "%%F" "%OUT%\!NAMEVER!\" >nul || exit /b 1
copy /y "licenses\*" "%OUT%\!NAMEVER!\licenses\" >nul || exit /b 1

rem Windows' own tar writes a zip (-a, from the extension) with '/' in its entry names.
tar -a -c -f "%OUT%\!NAMEVER!.zip" -C "%OUT%" "!NAMEVER!" || exit /b 1

set "HASH="
for /f "skip=1 delims=" %%H in ('certutil -hashfile "%OUT%\!NAMEVER!.zip" SHA256') do (
  if not defined HASH set "HASH=%%H"
)
set "HASH=!HASH: =!"
if not defined HASH (echo package: certutil gave no hash. & exit /b 1)
> "%OUT%\!NAMEVER!.zip.sha256" echo !HASH!  !NAMEVER!.zip

echo package: wrote %OUT%\!NAMEVER!.zip
echo package: SHA-256 !HASH!
exit /b 0

:notOfficial
echo package: fviewcli --version reads "!REPORTED!", not "fviewcli ^<version^>":
echo          configure with -DFVIEW_OFFICIAL_BUILD=ON and build from a committed tree.
exit /b 1

:findSigntool
set "SIGNTOOL="
for /f "delims=" %%S in ('where signtool.exe 2^>nul') do if not defined SIGNTOOL set "SIGNTOOL=%%S"
if defined SIGNTOOL exit /b 0
for /f "delims=" %%S in ('dir /b /s "%ProgramFiles(x86)%\Windows Kits\10\bin\signtool.exe" 2^>nul ^| findstr /i "\\x64\\" ^| sort /r') do (
  if not defined SIGNTOOL set "SIGNTOOL=%%S"
)
exit /b 0
