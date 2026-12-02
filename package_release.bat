@echo off
setlocal enabledelayedexpansion

set "VERSION=1.0.1"

echo === [1/4] Building ChibiDo.exe ===
cd /d "%~dp0"
REM SKIP_BUILD=1 reuses an existing (e.g. already CI-signed) build\ChibiDo.exe
if "%SKIP_BUILD%"=="1" (
    if not exist "build\ChibiDo.exe" (
        echo [ERROR] SKIP_BUILD=1 but build\ChibiDo.exe is missing.
        exit /b 1
    )
    echo Skipping build - using existing build\ChibiDo.exe
) else (
    call "%~dp0build.bat"
    if errorlevel 1 exit /b 1
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`call "!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VS_PATH=%%i"
)
call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul

if not exist "dist" mkdir "dist"
if exist "dist\ShogunDone-*" del /f /q "dist\ShogunDone-*"

REM --- Code signing configuration (optional) ---------------------------------
REM   Option A (certificate in Windows store / USB EV token):
REM       set SIGN_CERT_THUMBPRINT=<certificate SHA1 thumbprint>
REM   Option B (Azure Trusted Signing or any custom signtool arguments):
REM       set SIGN_ARGS=/dlib "C:\path\Azure.CodeSigning.Dlib.dll" /dmdf "C:\path\metadata.json"
REM   Set REQUIRE_SIGNING=1 to make the build fail if signing is not configured.
set "TIMESTAMP_URL=http://timestamp.digicert.com"
set "SIGNTOOL="
for /f "delims=" %%s in ('dir /b /s "%ProgramFiles(x86)%\Windows Kits\10\bin\*signtool.exe" 2^>nul ^| findstr /i "\\x64\\signtool.exe"') do set "SIGNTOOL=%%s"
set "SIGNING=0"
if defined SIGN_CERT_THUMBPRINT set "SIGNING=1"
if defined SIGN_ARGS set "SIGNING=1"
if "%SIGNING%"=="1" if not defined SIGNTOOL (
    echo [ERROR] signtool.exe not found. Install the Windows 10/11 SDK.
    exit /b 1
)
if "%SIGNING%"=="0" (
    if "%REQUIRE_SIGNING%"=="1" (
        echo [ERROR] REQUIRE_SIGNING=1 but no SIGN_CERT_THUMBPRINT or SIGN_ARGS is set.
        exit /b 1
    )
    echo [WARN] Code signing NOT configured - release files will be UNSIGNED.
)

REM Sign ChibiDo.exe BEFORE it is embedded into the installer and the ZIP
call :SignFile "build\ChibiDo.exe" || exit /b 1

echo.
echo === [2/4] Building ChibiDo-Setup-v%VERSION%-win64.exe ===
rc.exe /nologo /fo build\setup.res installer\setup.rc
if errorlevel 1 exit /b 1

if exist "dist\ChibiDo-Setup-v%VERSION%-win64.exe.manifest" del /f /q "dist\ChibiDo-Setup-v%VERSION%-win64.exe.manifest"
cl.exe /nologo /std:c++20 /utf-8 /Os /O1 /GL /EHsc /W4 /WX- /guard:cf /GS /DUNICODE /D_UNICODE /DNOMINMAX /DNDEBUG ^
    /I installer ^
    /Fe:dist\ChibiDo-Setup-v%VERSION%-win64.exe ^
    /Fo:build\ ^
    installer\setup.cpp ^
    build\setup.res ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTUAC:"level='asInvoker' uiAccess='false'" /DEPENDENTLOADFLAG:0x800 /GUARD:CF /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /LTCG /OPT:REF /OPT:ICF ^
    user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib comctl32.lib kernel32.lib
if errorlevel 1 exit /b 1
call :SignFile "dist\ChibiDo-Setup-v%VERSION%-win64.exe" || exit /b 1

echo.
echo === [3/4] Creating Portable ZIP Package ===
set "STAGE=build\portable_stage"
if exist "%STAGE%" rmdir /s /q "%STAGE%"
mkdir "%STAGE%"
copy /y "build\ChibiDo.exe" "%STAGE%\" >nul
copy /y "README.md" "%STAGE%\" >nul
copy /y "LICENSE" "%STAGE%\" >nul
copy /y "RELEASE_NOTES.md" "%STAGE%\" >nul
copy /y "scripts\block_network.ps1" "%STAGE%\" >nul

set "ZIP_PATH=dist\ChibiDo-v%VERSION%-win64-portable.zip"
if exist "%ZIP_PATH%" del /f /q "%ZIP_PATH%"
powershell -NoProfile -Command "Compress-Archive -Path '%STAGE%\*' -DestinationPath '%ZIP_PATH%' -CompressionLevel Optimal"
if errorlevel 1 exit /b 1
rmdir /s /q "%STAGE%"

echo.
echo === [4/4] Generating SHA256SUMS.txt ===
powershell -NoProfile -ExecutionPolicy Bypass -File "scripts\write_checksums.ps1" -Dist "dist"
if errorlevel 1 exit /b 1

echo.
echo [OK] Release packages ready in dist\:
dir /b dist
if "%SIGNING%"=="0" echo [WARN] Files are UNSIGNED. Configure signing before publishing.
exit /b 0

REM ---------------------------------------------------------------------------
:SignFile
if "%SIGNING%"=="0" exit /b 0
echo Signing %~1 ...
if defined SIGN_ARGS (
    "%SIGNTOOL%" sign /v /fd SHA256 /tr %TIMESTAMP_URL% /td SHA256 %SIGN_ARGS% "%~1"
) else (
    "%SIGNTOOL%" sign /v /fd SHA256 /tr %TIMESTAMP_URL% /td SHA256 /sha1 %SIGN_CERT_THUMBPRINT% "%~1"
)
if errorlevel 1 (
    echo [ERROR] Signing failed for %~1
    exit /b 1
)
"%SIGNTOOL%" verify /pa /q "%~1"
if errorlevel 1 (
    echo [ERROR] Signature verification failed for %~1
    exit /b 1
)
exit /b 0
