@echo off
rem Builds and runs the pedal tests with the Visual Studio compiler only (no JUCE).
setlocal
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set "VSDIR=%%i"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
if not exist build-dsp mkdir build-dsp
if not exist demos mkdir demos
cl /nologo /std:c++17 /O2 /EHsc /W3 tests\dsp_tests.cpp /Fobuild-dsp\ /Febuild-dsp\dsp_tests.exe || exit /b 1
build-dsp\dsp_tests.exe demos
