@echo off
setlocal
if "%~4"=="" (
    echo Usage: Build-ViseAsi.cmd source.cpp output.asi object-directory vise-include-directory [version-resource.rc]
    exit /b 2
)

for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vise_vs=%%I"
if not defined vise_vs (
    echo Visual Studio 2022 Build Tools with the x64 C++ tools is required.
    exit /b 1
)
call "%vise_vs%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b %errorlevel%

if not exist "%~3" mkdir "%~3"
set "vise_resource="
if not "%~5"=="" (
    rc.exe /nologo /fo "%~3\version.res" "%~5"
    if errorlevel 1 exit /b 1
    set vise_resource="%~3\version.res"
)
cl.exe /nologo /std:c++20 /O2 /W4 /WX /MT /EHsc /LD /I"%~4" /Fo"%~3\plugin.obj" /Fe"%~2" "%~1" %vise_resource% /link /NOLOGO /INCREMENTAL:NO /IMPLIB:"%~3\plugin.lib"
exit /b %errorlevel%
