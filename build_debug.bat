@echo off
set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Professional"
call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

echo Building Debug configuration for memory leak detection...
cd build
msbuild VRPassthroughStandalone.sln /p:Configuration=Debug /m
cd ..

if errorlevel 1 (
    echo Build failed!
    exit /b 1
)

echo.
echo Debug build successful! Run: build\Debug\VRPassthrough.exe
