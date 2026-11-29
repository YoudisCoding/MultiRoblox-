@echo off
setlocal
set "ROOT=%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio Installer was not found.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT (
  echo Visual Studio C++ tools were not found.
  exit /b 1
)
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b %errorlevel%
if not exist "%ROOT%build" mkdir "%ROOT%build"
rc /nologo /fo "%ROOT%build\app.res" "%ROOT%src\app.rc"
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /EHsc /O2 /W4 /utf-8 /DUNICODE /D_UNICODE /Isrc "%ROOT%src\main.cpp" "%ROOT%build\app.res" /link /SUBSYSTEM:WINDOWS /OUT:"%ROOT%build\MultiRoblox.exe" gdiplus.lib user32.lib gdi32.lib
if errorlevel 1 exit /b %errorlevel%
copy /y "%ROOT%Youd.ico" "%ROOT%build\Youd.ico" >nul
if errorlevel 1 exit /b %errorlevel%
exit /b %errorlevel%
