@echo off
setlocal
cd /d "%~dp0"
"%~dp0opensynd.exe" --ini "%~dp0." --user "%~dp0user"
set "game_exit=%errorlevel%"
if not "%game_exit%"=="0" (
    echo.
    echo OpenSynd could not start. See readme.txt for setup instructions.
    echo Set data_dir in freesynd.ini to your Syndicate SYNDICAT\DATA folder.
    echo Install the latest Microsoft Visual C++ x64 Redistributable if needed.
    pause
)
exit /b %game_exit%
