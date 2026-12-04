@echo off
rem Starts A IV Network$ (German CD version) in DOSBox Staging.
rem   A4.cmd           play
rem   A4.cmd debug     same, with the DOSBox debugger build (Alt+Pause opens the debugger)
rem   A4.cmd dos       DOS prompt only (C: = drive_c, D: = CD image)
rem   A4.cmd test      DOS prompt with dosbox-test.conf (fixed cycles, no sound, raw screenshots; for comparison runs)
cd /d "%~dp0"
set "DOSBOX=%LOCALAPPDATA%\Programs\DOSBox Staging\dosbox.exe"
if /i "%1"=="debug" set "DOSBOX=%LOCALAPPDATA%\Programs\DOSBox Staging\dosbox_with_debugger.exe"
if not exist "%DOSBOX%" ( echo DOSBox Staging not found - run Install.ps1 & pause & exit /b 1 )
set MOUNTS=-c "mount c drive_c" -c "mount d image\AIV.cue -t cdrom" -c "c:"
if /i "%1"=="dos" (
  start "" "%DOSBOX%" --noprimaryconf -conf dosbox-a4.conf %MOUNTS%
) else if /i "%1"=="test" (
  start "" "%DOSBOX%" --noprimaryconf -conf dosbox-test.conf %MOUNTS%
) else (
  start "" "%DOSBOX%" --noprimaryconf -conf dosbox-a4.conf %MOUNTS% -c "cd \INFOGRAM\A4" -c "A4" -c "exit"
)
