@echo off
setlocal
rem Builds the Switch NRO: app\out\switch\renut.nro
rem Usage: tools\build_switch.bat [extra cmake --build args]
rem   NVK_SDK (env) overrides the Mesa/NVK SDK folder (only needed when -DREXGLUE_SWITCH_NVK=ON).
rem   BUILD_DIR (env) another build folder; CMAKE_EXTRA (env) more configure options for a new folder
rem   (e.g. -DBANJO_PGO=generate, or -DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON).
rem   GUARD_FORMS (env) ON / OFF: localized copies' guard forms (SASRT_HOT_GUARD_FORMS).
rem   IN_PLACE (env) ON / OFF: localized copies in place (SASRT_HOT_IN_PLACE).
rem Uses VS-bundled CMake/Ninja (auto-detected) and devkitA64 GCC via the toolchain file.

set "VSROOT="
if not defined VSROOT if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "VSROOT=C:\Program Files\Microsoft Visual Studio\2022\Community"
if not defined VSROOT if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "VSROOT=C:\Program Files\Microsoft Visual Studio\2022\Professional"
if not defined VSROOT if exist "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "VSROOT=C:\Program Files\Microsoft Visual Studio\2022\Enterprise"
if not defined VSROOT if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "VSROOT=C:\Program Files\Microsoft Visual Studio\2022\BuildTools"
if not defined VSROOT if exist "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"

set "PYEXE="
if not defined PYEXE if exist "%LOCALAPPDATA%\Programs\Python\Python314\python.exe" set "PYEXE=%LOCALAPPDATA%\Programs\Python\Python314\python.exe"
if not defined PYEXE if exist "C:\Python314\python.exe" set "PYEXE=C:\Python314\python.exe"
if not defined PYEXE (
  for /f "delims=" %%P in ('where python 2^>nul') do if not defined PYEXE set "PYEXE=%%P"
)
if not defined PYEXE (
  echo build_switch.bat: Python 3 not found
  exit /b 1
)
for %%F in ("%PYEXE%") do set "PYDIR=%%~dpF"
set "PYEXE_CMAKE=%PYEXE:\=/%"

set "PATH=%PYDIR%;%PATH%"
set "NINJA_ARG="
if defined VSROOT set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
if defined VSROOT if exist "%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" set "NINJA_EXE=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if defined NINJA_EXE set NINJA_ARG="-DCMAKE_MAKE_PROGRAM=%NINJA_EXE:\=/%"

if not exist "%DEVKITPRO%\libnx\switch.specs" set "DEVKITPRO=C:/devkitPro"
set "ROOT=%~dp0.."
if "%BUILD_DIR%"=="" set "BUILD_DIR=%ROOT%\app\out\switch"
if "%JOBS%"=="" set "JOBS=10"

set "NVK_ARG="
if not "%NVK_SDK%"=="" set "NVK_ARG=-DREXGLUE_SWITCH_NVK_SDK=%NVK_SDK%"

if not exist "%BUILD_DIR%\CMakeCache.txt" (
  cmake -S "%ROOT%\app" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_TOOLCHAIN_FILE=%ROOT%\tools\switch\cmake\switch-devkitA64.cmake" ^
    "-DREXSDK_DIR=%ROOT%\sdk" "-DDEVKITPRO=%DEVKITPRO%" %NINJA_ARG% %NVK_ARG% ^
    "-DPYTHON_EXECUTABLE=%PYEXE_CMAKE%" "-DPython3_EXECUTABLE=%PYEXE_CMAKE%" %CMAKE_EXTRA% || exit /b 1
)

set "BANJO_IN_PLACE=%IN_PLACE%"
if "%BANJO_IN_PLACE%"=="" if /i "%GUARD_FORMS%"=="ON" set "BANJO_IN_PLACE=OFF"
set "BANJO_RECONFIGURE="
if not "%BANJO_IN_PLACE%"=="" findstr /x /i /c:"SASRT_HOT_IN_PLACE:BOOL=%BANJO_IN_PLACE%" "%BUILD_DIR%\CMakeCache.txt" >nul || set "BANJO_RECONFIGURE=-DSASRT_HOT_IN_PLACE=%BANJO_IN_PLACE%"
if not "%GUARD_FORMS%"=="" findstr /x /i /c:"SASRT_HOT_GUARD_FORMS:BOOL=%GUARD_FORMS%" "%BUILD_DIR%\CMakeCache.txt" >nul || set "BANJO_RECONFIGURE=%BANJO_RECONFIGURE% -DSASRT_HOT_GUARD_FORMS=%GUARD_FORMS%"
if not "%BANJO_RECONFIGURE%"=="" (
  cmake %BANJO_RECONFIGURE% "%BUILD_DIR%" || exit /b 1
)
cmake --build "%BUILD_DIR%" -j %JOBS% %*
