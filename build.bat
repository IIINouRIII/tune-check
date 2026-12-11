@echo off
rem Build the native command line tool and the tests with the Clang compiler
rem that ships with Visual Studio.
setlocal
cd /d "%~dp0"

set CLANG=
where clang++ >nul 2>&1 && set CLANG=clang++
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VSPATH=%%i
if not defined VSPATH goto :novs
if "%CLANG%"=="" set CLANG=%VSPATH%\VC\Tools\Llvm\x64\bin\clang++.exe

if not exist "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" goto :novs
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul

if not exist build mkdir build
"%CLANG%" -std=c++17 -O2 -o build\tune.exe cli\main.cpp core\tune.cpp
if errorlevel 1 exit /b 1
"%CLANG%" -std=c++17 -O2 -o build\test_core.exe tests\test_core.cpp core\tune.cpp
if errorlevel 1 exit /b 1
echo Built build\tune.exe and build\test_core.exe
exit /b 0

:novs
echo Cannot find Visual Studio with the C++ workload.
echo Install the "Desktop development with C++" workload, then run this again.
exit /b 1
