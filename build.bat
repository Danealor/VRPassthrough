@echo off
REM VR Passthrough Standalone Build Script
REM This script sets up the Visual Studio environment and builds the project

echo ========================================
echo VR Passthrough Standalone Build Script
echo ========================================
echo.

REM Find Visual Studio 2022 installation
set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Professional"
if not exist "%VS_PATH%" (
    echo ERROR: Visual Studio 2022 Professional not found at: %VS_PATH%
    echo Please install Visual Studio 2022 with C++ Desktop Development workload
    exit /b 1
)

REM Set up Visual Studio environment
echo Setting up Visual Studio 2022 environment...
call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat"

if errorlevel 1 (
    echo ERROR: Failed to set up Visual Studio environment
    exit /b 1
)

echo.
echo Visual Studio environment configured successfully
echo.

REM Check for CMake
where cmake >nul 2>&1
if errorlevel 1 (
    echo ERROR: CMake not found in PATH
    echo Please install CMake or run from Visual Studio Developer Command Prompt
    exit /b 1
)

REM Create build directory if it doesn't exist
if not exist "build" (
    echo Creating build directory...
    mkdir build
)

cd build

REM Configure with CMake
echo.
echo ========================================
echo Configuring project with CMake...
echo ========================================
cmake .. -G "Visual Studio 17 2022" -A x64

if errorlevel 1 (
    echo.
    echo ERROR: CMake configuration failed
    cd ..
    exit /b 1
)

echo.
echo ========================================
echo Configuration successful!
echo ========================================
echo.

REM Ask user which configuration to build
set /p BUILD_TYPE="Build type? (Debug/Release) [Release]: "
if "%BUILD_TYPE%"=="" set BUILD_TYPE=Release

echo.
echo ========================================
echo Building %BUILD_TYPE% configuration...
echo ========================================
cmake --build . --config %BUILD_TYPE% -j

if errorlevel 1 (
    echo.
    echo ERROR: Build failed
    cd ..
    exit /b 1
)

echo.
echo ========================================
echo Build completed successfully!
echo ========================================
echo.
echo Executable location: build\%BUILD_TYPE%\VRPassthrough.exe
echo Config file: build\%BUILD_TYPE%\config.ini
echo.
echo To run the application:
echo   cd build\%BUILD_TYPE%
echo   VRPassthrough.exe
echo.

cd ..
