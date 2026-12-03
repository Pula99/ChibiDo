@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found. Please install Visual Studio 2022 or Build Tools.
    exit /b 1
)

for /f "usebackq tokens=*" %%i in (`call "!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VS_PATH=%%i"
)

if not defined VS_PATH (
    echo [ERROR] MSVC x64 C++ build tools not found.
    exit /b 1
)

call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo [ERROR] Failed to initialize vcvars64.bat.
    exit /b 1
)

if not exist "build" mkdir "build"
if exist "build\ShogunDone.exe" del /f /q "build\ShogunDone.exe"

echo [1/2] Compiling Win32 resources...
rc.exe /nologo /fo build\app.res src\app.rc
if errorlevel 1 exit /b 1

echo [2/2] Compiling ChibiDo.exe (C++20, /Os /GL /LTCG, strictly zero network libs)...
cl.exe /nologo /std:c++20 /utf-8 /Os /O1 /GL /EHsc /W4 /WX- /guard:cf /GS /DUNICODE /D_UNICODE /DNOMINMAX /DNDEBUG ^
    /I src ^
    /Fe:build\ChibiDo.exe ^
    /Fo:build\ ^
    src\main.cpp src\storage.cpp src\desktop_pin.cpp src\samurai_renderer.cpp src\widget_window.cpp ^
    build\app.res ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /GUARD:CF /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /LTCG /OPT:REF /OPT:ICF ^
    user32.lib gdi32.lib d2d1.lib dwrite.lib windowscodecs.lib ole32.lib shell32.lib advapi32.lib kernel32.lib

if errorlevel 1 exit /b 1

echo.
echo [OK] Built build\ChibiDo.exe
for %%F in (build\ChibiDo.exe) do echo Size: %%~zF bytes
