@echo off
rem Full rebuild, then opens the editor. Close the editor first.
rem If Unreal is not in the usual place, set UE_ROOT first, for example:  set "UE_ROOT=D:\Epic Games\UE_5.9"
title Legon Ops full build
cd /d "%~dp0"
if not defined UE_ROOT set "UE_ROOT=C:\Program Files\Epic Games\UE_5.9"
if not exist "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" (
  echo Unreal Engine 5.9 was not found in "%UE_ROOT%". Set UE_ROOT to its folder and run this again.
  pause
  exit /b 1
)
if not exist "Saved\Logs" mkdir "Saved\Logs"
call "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" LegonOpsEditor Win64 Development -Project="%~dp0LegonOps.uproject" -WaitMutex -NoHotReload > "Saved\Logs\FullBuild.log" 2>&1
if errorlevel 1 (
  echo BUILD FAILED>> "Saved\Logs\FullBuild.log"
  echo The build failed. See Saved\Logs\FullBuild.log
  pause
  exit /b 1
)
echo BUILD OK>> "Saved\Logs\FullBuild.log"
start "" "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0LegonOps.uproject"
