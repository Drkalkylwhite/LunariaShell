@echo off
setlocal
cd /d "%~dp0"

for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT exit /b 1
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 || exit /b 1
if not defined QTDIR set "QTDIR=%CD%\.tools\Qt\6.8.3\msvc2022_64"
set "PATH=%QTDIR%\bin;%PATH%"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%QTDIR%" || exit /b 1
cmake --build build || exit /b 1
if /i not "%1"=="deploy" exit /b 0
set "OUT=dist"
if not "%~2"=="" set "OUT=%~2"
if not exist "%OUT%" mkdir "%OUT%"
copy /y "build\CaelestiaWin.exe" "%OUT%\" || exit /b 1
copy /y "build\CaelestiaOnly.exe" "%OUT%\" || exit /b 1
copy /y "packaging\RestoreTaskbar.cmd" "%OUT%\" || exit /b 1
copy /y LICENSE "%OUT%\"
copy /y assets\*.txt "%OUT%\"
copy /y README.md "%OUT%\"
windeployqt --release --qmldir qml --no-translations --no-compiler-runtime "%OUT%\CaelestiaWin.exe"
