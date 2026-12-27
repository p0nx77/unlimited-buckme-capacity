@echo off
setlocal
set "bm_project=%~dp0.."
set "bm_sdk=%bm_project%\third-party\vise"
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "bm_vs=%%I"
if not defined bm_vs exit /b 1
call "%bm_vs%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b %errorlevel%
cl.exe /nologo /std:c++20 /O2 /W4 /WX /MT /EHsc /I"%bm_sdk%" /Fo"%bm_project%\build\release-test.obj" /Fe"%bm_project%\build\release-test.exe" "%~dp0release-test.cpp"
if errorlevel 1 exit /b %errorlevel%
"%bm_project%\build\release-test.exe" "%~1" "%~2"
exit /b %errorlevel%
