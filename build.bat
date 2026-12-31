@echo off
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Instale o Visual Studio Build Tools com C++. & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist build mkdir build
set "FLAGS=/nologo /std:c++17 /utf-8 /EHsc /O2 /MT /W3 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00"
rc /nologo /fobuild\app.res src\app.rc || exit /b 1
cl %FLAGS% src\main.cpp build\app.res /Fobuild\ /Fe:build\Ponte.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED || exit /b 1
rem o instalador leva o Ponte.exe dentro dele
rc /nologo /fobuild\setup.res setup\setup.rc || exit /b 1
cl %FLAGS% setup\setup.cpp build\setup.res /Fobuild\ /Fe:build\PonteSetup.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED || exit /b 1
