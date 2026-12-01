@echo off
rem Builds the host ReXGlue SDK tools (default target: rexglue -> sdk\out\win-amd64\rexglue.exe).
rem Usage: tools\build_host.bat [target]
call "%~dp0pc_env.bat" || exit /b 1
set "ROOT=%~dp0.."
set "HOST_BUILD=%ROOT%\out\host"
if not exist "%HOST_BUILD%\build.ninja" (
  cmake -S "%ROOT%\sdk" -B "%HOST_BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
    %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_BUILD_TESTS=OFF ^
    -DREXGLUE_USE_D3D12=OFF -DREXGLUE_USE_VULKAN=ON || exit /b 1
)
set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=rexglue"
cmake --build "%HOST_BUILD%" --target %TARGET% -j 10
