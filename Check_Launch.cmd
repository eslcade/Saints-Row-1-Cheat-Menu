@echo off
setlocal EnableExtensions DisableDelayedExpansion
title SR1 Story Menu v2 - Launch check
echo SR1 Story Menu v2
echo.
if not exist "%~dp0SR1_StoryMenu_v2.exe" goto missing
echo Starting the menu. This window will wait until the menu closes.
echo If the game is closed, the menu should say WAITING.
echo.
set "ERRORLEVEL="
start "" /wait "%~dp0SR1_StoryMenu_v2.exe"
set "result=%ERRORLEVEL%"
echo.
echo Exit code %result%
if "%result%"=="0" echo The menu reported a normal exit.
if "%result%"=="-1073741819" echo Windows reported a memory access error.
if "%result%"=="-1073741515" echo Windows could not find a required library.
if "%result%"=="-1073741701" echo Windows rejected the program format.
echo If it closed by itself, share the exit code and any message you saw.
goto done
:missing
echo SR1_StoryMenu_v2.exe is missing from this folder.
echo Use Extract All on the ZIP first, then open the extracted folder.
echo If Windows blocked the file, share the warning. Keep protections on.
:done
echo.
pause
endlocal
