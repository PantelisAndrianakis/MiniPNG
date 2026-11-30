@echo off
rem Builds MiniPNG and Tests into the Bin folder.
rem Uses Visual Studio when installed, otherwise MinGW (g++ in PATH).
setlocal
cd /d "%~dp0"

if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" goto configure
where g++ >nul 2>nul || goto configure
set GENERATOR=-G "MinGW Makefiles"
where mingw32-make >nul 2>nul && goto configure
set GENERATOR=-G "MinGW Makefiles" -DCMAKE_MAKE_PROGRAM=make

:configure
cmake -S . -B Build %GENERATOR% -DCMAKE_BUILD_TYPE=Release || goto failed
cmake --build Build --config Release --parallel || goto failed
Bin\Tests.exe || goto failed

echo.
echo Build complete. Output: %~dp0Bin
exit /b 0

:failed
echo.
echo Build failed.
exit /b 1
