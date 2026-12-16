@echo off
REM ===================================================================
REM  lowlevel-debug - build script (MSVC ABI via clang-cl + lld-link)
REM
REM  Usage:   build.bat            build into .\build
REM           build.bat clean      remove .\build
REM
REM  Requires:
REM    - LLVM  (clang-cl.exe, lld-link.exe)
REM    - Windows SDK 10
REM    - MSVC import libraries
REM ===================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "CLANG=C:\Program Files\LLVM\bin\clang-cl.exe"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKV=10.0.26100.0"
set "MSVC=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025"

if /i "%~1"=="clean" (
    if exist build rmdir /s /q build
    echo [clean] build directory removed
    exit /b 0
)

if not exist build mkdir build

set "SRC="
for %%f in (src\*.c) do set "SRC=!SRC! %%f"

echo [build] compiling lowlevel-debug
"%CLANG%" --target=x86_64-pc-windows-msvc /nologo /W4 /O2 /Zi /MT /D_CRT_SECURE_NO_WARNINGS ^
    /imsvc"%SDK%\Include\%SDKV%\ucrt" ^
    /imsvc"%SDK%\Include\%SDKV%\um" ^
    /imsvc"%SDK%\Include\%SDKV%\shared" ^
    /imsvc"%MSVC%\include" ^
    !SRC! /Fe:build\lowlevel-debug.exe /Fo:build\ /Fd:build\ ^
    /link /DEBUG /INCREMENTAL:NO ^
    /libpath:"%SDK%\Lib\%SDKV%\ucrt\x64" ^
    /libpath:"%SDK%\Lib\%SDKV%\um\x64" ^
    /libpath:"%MSVC%\lib\x64" 
if errorlevel 1 (
    echo [build] FAILED
    exit /b 1
)
echo [build] OK -^> build\lowlevel-debug.exe
endlocal
