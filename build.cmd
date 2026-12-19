@echo off
rem ==========================================================================
rem  c6se Plugin Bridge / c6se 插件桥接 0.2.0
rem  Builds the plugin (a Civ6DllLoader GameCore plugin that hosts c6se plugins)
rem  and assembles the mod folder.
rem
rem    build.cmd <SDK folder of the Civ6DllLoader 1.5.5 release>
rem    (or set CIV6DLLLOADER_SDK instead of passing the argument)
rem
rem  Needs: Visual Studio 2022 (or Build Tools) with the C++ x64 toolset and the
rem  Civ6DllLoader 1.5.5 release from https://github.com/sociometry/Civ6DllLoader/releases
rem  (extract the zip; this script uses SDK\HookAPI.h and the two DLLs in
rem  Binaries\Win64 next to SDK).
rem  Output: out\Mods\C6SEBridge\ (copy it into the game's Mods folder).
rem ==========================================================================
setlocal EnableExtensions
set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
set "OUT=%ROOT%\out"
set "P=C6SEBridge"

set "SDK=%~1"
if not defined SDK set "SDK=%CIV6DLLLOADER_SDK%"
if not defined SDK (echo [build] usage: build.cmd ^<SDK folder of Civ6DllLoader 1.5.5^> & exit /b 1)
for %%I in ("%SDK%\.") do set "SDK=%%~fI"
for %%I in ("%SDK%\..\Binaries\Win64") do set "LOADERBIN=%%~fI"
if not exist "%SDK%\HookAPI.h" (echo [build] missing %SDK%\HookAPI.h & exit /b 1)
call :sha256 "%SDK%\HookAPI.h" e1c74f2e8800b07c107e499a3d6ce1c6ed8f7fd94d319995619b354b016ae8f5 || exit /b 1
call :sha256 "%LOADERBIN%\GameCore_XP2_Shell_FinalRelease.dll" 3a582c18352e37835cbf19ecfc7bb35fe85b8d611b3b8163d007b18e258d6391 || exit /b 1
call :sha256 "%LOADERBIN%\Civ6DllLoader.runtime.dll" 828591a4fe4a2b5a9443fdc66bc8f163caf30395973d80f59f2674692afc438d || exit /b 1

rem ---- the loader SQL must name this mod's id --------------------------------
set "MODID="
for /f tokens^=2^ delims^=^" %%i in ('findstr /c:"Mod id=" "%ROOT%\mod\%P%.modinfo"') do if not defined MODID set "MODID=%%i"
if not defined MODID (echo [build] no mod id in mod\%P%.modinfo & exit /b 1)
findstr /c:"PackageId = '%MODID%'" "%ROOT%\mod\Config\%P%_LoaderShell.sql" >nul || (echo [build] mod\Config\%P%_LoaderShell.sql does not use the mod id %MODID% & exit /b 1)

rem ---- MSVC environment -----------------------------------------------------
where cl >nul 2>nul && goto :have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo [build] Visual Studio C++ x64 tools not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
:have_cl
where cl >nul 2>nul || (echo [build] MSVC x64 toolset not found & exit /b 1)

if not exist "%OUT%\obj" mkdir "%OUT%\obj"
if not exist "%OUT%\bin" mkdir "%OUT%\bin"

echo [build] %P%: plugin
rc /nologo /fo"%OUT%\obj\version.res" "%ROOT%\src\version.rc" || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /MT /LD /utf-8 /DNDEBUG /DWIN32_LEAN_AND_MEAN /I"%SDK%" /Fo"%OUT%\obj\\" /Fe"%OUT%\bin\%P%.dll" "%ROOT%\src\%P%.cpp" "%OUT%\obj\version.res" /link /NOLOGO /OPT:REF /OPT:ICF /PDB:NONE || exit /b 1

echo [build] %P%: mod folder
set "MOD=%OUT%\Mods\%P%"
if exist "%MOD%" rmdir /s /q "%MOD%"
xcopy /e /i /q /y "%ROOT%\mod" "%MOD%" >nul || exit /b 1
if not exist "%MOD%\Binaries\Win64\Plugins\GameCore" mkdir "%MOD%\Binaries\Win64\Plugins\GameCore" || exit /b 1
copy /y "%LOADERBIN%\GameCore_XP2_Shell_FinalRelease.dll" "%MOD%\Binaries\Win64\" >nul || exit /b 1
copy /y "%LOADERBIN%\Civ6DllLoader.runtime.dll" "%MOD%\Binaries\Win64\" >nul || exit /b 1
copy /y "%OUT%\bin\%P%.dll" "%MOD%\Binaries\Win64\Plugins\GameCore\" >nul || exit /b 1

echo [build] done. Mod folder: %MOD%
exit /b 0

rem --------------------------------------------------------------------------
rem  :sha256 <file> <expected sha256>  - the files must be the official Civ6DllLoader 1.5.5 ones
:sha256
if not exist "%~1" (echo [build] missing %~1 & exit /b 1)
set "H="
for /f "skip=1 delims=" %%h in ('certutil -hashfile "%~1" SHA256') do if not defined H set "H=%%h"
set "H=%H: =%"
if /i not "%H%"=="%~2" (echo [build] %~1: sha256 %H%, expected %~2 [Civ6DllLoader 1.5.5] & exit /b 1)
exit /b 0
