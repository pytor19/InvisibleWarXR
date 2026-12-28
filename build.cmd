@echo off
rem Builds out\d3d8.dll. Needs Visual Studio 2022 (or its Build Tools) with the C++ desktop tools, and fetch-deps.ps1 run once.
setlocal
cd /d "%~dp0"
if not exist external\openxr-headers\files\include\openxr\openxr.h echo Run fetch-deps.ps1 first.& exit /b 1
set "VS="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS echo Visual Studio with the C++ tools was not found.& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
if not exist out\d3d8to9 mkdir out\d3d8to9
if not exist out\d3d8to9.lib (
  cl /nologo /c /std:c++17 /O2 /W3 /MT /MP /EHsc /DD3D8TO9NOLOG /DNDEBUG /Foout\d3d8to9\ src\d3d8to9\*.cpp || exit /b 1
  lib /nologo /out:out\d3d8to9.lib out\d3d8to9\*.obj || exit /b 1
)
cl /nologo /std:c++17 /O2 /W3 /MT /LD /EHsc /Iexternal\openxr-headers\files\include /Foout\ src\d3d8proxy.cpp /Feout\d3d8.dll /link /DEF:src\d3d8proxy.def out\d3d8to9.lib d3d9.lib d3d11.lib dxgi.lib user32.lib gdi32.lib shell32.lib advapi32.lib || exit /b 1
echo Built out\d3d8.dll
