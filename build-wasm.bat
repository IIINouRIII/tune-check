@echo off
rem Build the page core: C++ -> wasm32, no emscripten and no libc.
setlocal
cd /d "%~dp0"

set CLANG=
where clang++ >nul 2>&1 && set CLANG=clang++
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VSPATH=%%i
if not defined VSPATH (
  echo Cannot find Visual Studio with the C++ workload.
  exit /b 1
)
if "%CLANG%"=="" set CLANG=%VSPATH%\VC\Tools\Llvm\x64\bin\clang++.exe

if not exist docs mkdir docs
"%CLANG%" --target=wasm32 -std=c++17 -O2 -ffreestanding -fno-exceptions -fno-rtti -nostdlib ^
  -Wl,--no-entry -Wl,--export-all -Wl,--export-memory -Wl,--allow-undefined ^
  -o docs\tune.wasm core\tune.cpp
if errorlevel 1 exit /b 1
echo Built docs\tune.wasm
