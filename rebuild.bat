@echo off
REM Quick rebuild script (assumes build directory already configured)

set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Professional"
call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

if not exist "build" (
    echo Build directory not found. Running full build...
    call build.bat
    exit /b
)

echo Rebuilding project...
cd build
cmake --build . --config Release -j
cd ..

if errorlevel 1 (
    echo Build failed!
    exit /b 1
)

echo.
echo Build successful! Run: build\Release\VRPassthrough.exe
