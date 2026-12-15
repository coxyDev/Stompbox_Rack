@echo off
rem Builds the VST3 and standalone app, then runs the plugin check.
setlocal
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -property installationPath`) do set "VSDIR=%%i"
set "CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
cd /d "%~dp0"
"%CMAKE%" -S . -B build -G "Visual Studio 17 2022" -A x64 || exit /b 1
"%CMAKE%" --build build --config Release --parallel -- /v:minimal /nologo || exit /b 1
for /r build %%f in (PluginCheck.exe) do if exist "%%f" set "CHECK=%%f"
"%CHECK%" build\check third_party\NeuralAmpModelerCore\example_models || exit /b 1
for /r build %%f in (HostCheck.exe) do if exist "%%f" set "HOST=%%f"
"%HOST%" "%~dp0build\StompboxRack_artefacts\Release\VST3\Stompbox Rack.vst3"
