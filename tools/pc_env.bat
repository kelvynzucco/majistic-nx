@echo off
rem Sets up the Windows host toolchain for building ReXGlue projects:
rem   - Auto-discovers Visual Studio 2022 (Community/Pro/Enterprise/BuildTools) via vswhere
rem   - Uses VS-bundled CMake, Ninja, and Clang/LLVM (or standalone LLVM if present)
rem   - Auto-discovers Python 3 (ignoring WindowsApps store alias)
rem Usage: call tools\pc_env.bat, then run cmake with %REX_CMAKE_COMPILERS%.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo [pc_env] ERROR: vswhere.exe not found. Install Visual Studio 2022 C++ Build Tools.
  exit /b 1
)
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if "%VSROOT%"=="" (
  echo [pc_env] ERROR: Visual Studio with C++ x64 tools not found.
  exit /b 1
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

set "LLVM_BIN=%VSROOT%\VC\Tools\Llvm\x64\bin"
if not exist "%LLVM_BIN%\clang++.exe" set "LLVM_BIN=%ProgramFiles%\LLVM\bin"
if not exist "%LLVM_BIN%\clang++.exe" (
  echo [pc_env] ERROR: clang++.exe not found in VS LLVM or Program Files\LLVM.
  exit /b 1
)
set "PATH=%LLVM_BIN%;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

set "PY_EXE="
for %%P in ("%LOCALAPPDATA%\Programs\Python\Python314\python.exe" "%LOCALAPPDATA%\Programs\Python\Python313\python.exe" "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" "C:\Python314\python.exe" "C:\Python313\python.exe" "C:\Python312\python.exe") do (
  if "%PY_EXE%"=="" if exist %%~P set "PY_EXE=%%~P"
)
if "%PY_EXE%"=="" (
  echo [pc_env] ERROR: Python 3 executable not found.
  exit /b 1
)
for %%D in ("%PY_EXE%") do set "PATH=%%~dpD;%PATH%"
set "PY_EXE_FWD=%PY_EXE:\=/%"

set REX_CMAKE_COMPILERS=-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_CXX_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_LINKER_TYPE=LLD -DCMAKE_RC_COMPILER=llvm-rc -DCMAKE_AR=llvm-ar "-DCMAKE_C_FLAGS=-march=x86-64-v2" "-DCMAKE_CXX_FLAGS=-march=x86-64-v2" "-DPYTHON_EXECUTABLE=%PY_EXE_FWD%" "-DPython3_EXECUTABLE=%PY_EXE_FWD%"
set "REXGLUE_DUMP_IMAGE=%~dp0..\out\renut_image.bin"
