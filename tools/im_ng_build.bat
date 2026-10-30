@echo off
rem ============================================================================
rem  IntegratedMagic - release build
rem  Toolchain: MSVC 14.44.35207 + Windows SDK 10.0.26100.0 + Ninja + CMake + vcpkg
rem
rem  Run by double-click or "cmd /c". All paths resolve relative to this script
rem  (project root = parent of tools\), so the project can be moved freely.
rem
rem  Logs   : ..\build-logs\im_ng_cfg.log   (configure)
rem           ..\build-logs\im_ng_build.log (build; last line "BUILD EXIT: 0" = success)
rem  Output : ..\build\release\IntegratedMagic.dll
rem  Preset : "release" (CMakePresets.json -> build/release, Ninja, x64-windows-static-md)
rem ============================================================================
setlocal

set "ProgramFiles=C:\Program Files"
set "ProgramFiles(x86)=C:\Program Files (x86)"
set "VCPKG_ROOT=D:\vcpkg"
set "PATH=C:\Users\ZY\.workbuddy\binaries\PortableGit\versions\1.2.0\cmd;C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64;C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64;C:\Users\ZY\tools\ninja;C:\Program Files\CMake\bin;%PATH%"
set "INCLUDE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\include;C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\ucrt;C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\um;C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\shared;C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\winrt"
set "LIB=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\lib\x64;C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0\ucrt\x64;C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0\um\x64"

rem --- project root = parent of this script's folder ---
set "PROJ=%~dp0.."
set "LOGDIR=%PROJ%\build-logs"
if not exist "%LOGDIR%" mkdir "%LOGDIR%"

cd /d "%PROJ%"
if errorlevel 1 goto :nocd

echo [1/2] configure ... (log: build-logs\im_ng_cfg.log)
cmake --preset release > "%LOGDIR%\im_ng_cfg.log" 2>&1
if not errorlevel 1 goto :build
echo CONFIGURE FAILED: %errorlevel%
echo CONFIGURE FAILED: %errorlevel% >> "%LOGDIR%\im_ng_cfg.log"
goto :done

:build
echo [2/2] build ...     (log: build-logs\im_ng_build.log)
cmake --build build\release > "%LOGDIR%\im_ng_build.log" 2>&1
echo BUILD EXIT: %errorlevel% >> "%LOGDIR%\im_ng_build.log"
echo BUILD EXIT: %errorlevel%
goto :done

:nocd
echo CANNOT CD TO PROJECT ROOT: %PROJ%

:done
endlocal
