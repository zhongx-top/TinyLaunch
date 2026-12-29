@echo off
setlocal
cd /d "%~dp0"
if not defined VSCMD_VER call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
rc /nologo /fo build\slideshow.res src\slideshow.rc
if errorlevel 1 exit /b 1
cl /nologo build\slideshow.res /std:c++20 /O1 /MT /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX tests\native-tests.cpp /Fobuild\tests.obj /Febuild\native-tests.exe /link /SUBSYSTEM:CONSOLE /MANIFEST:EMBED /MANIFESTINPUT:src\app.manifest user32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib gdi32.lib dwmapi.lib uxtheme.lib
if errorlevel 1 exit /b 1
build\native-tests.exe
exit /b %errorlevel%
