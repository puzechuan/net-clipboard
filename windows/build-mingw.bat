@echo off
rem ZETAI剪切板 Windows 客户端 MinGW 构建脚本
rem 用法: build-mingw.bat [Qt-mingw_64目录] [MinGW工具链bin目录]
rem   build-mingw.bat C:\Qt\6.8.3\mingw_64 C:\Qt\Tools\mingw1310_64\bin
rem 也可用环境变量 QT_ROOT / MINGW_ROOT 指定。

setlocal EnableDelayedExpansion
set "QT_DIR=%~1"
if "%QT_DIR%"=="" set "QT_DIR=%QT_ROOT%"
set "MINGW_DIR=%~2"
if "%MINGW_DIR%"=="" set "MINGW_DIR=%MINGW_ROOT%"

if "%QT_DIR%"=="" (
  for /d %%Q in ("C:\Qt\6.*\mingw_64" "D:\Qt\6.*\mingw_64") do if exist "%%Q\bin\qmake.exe" set "QT_DIR=%%Q"
)
if "%QT_DIR%"=="" (
  echo [错误] 未找到 Qt MinGW 版，请传入 mingw_64 目录或设置 QT_ROOT。
  exit /b 1
)
if not exist "%QT_DIR%\bin\qmake.exe" (
  echo [错误] %QT_DIR%\bin\qmake.exe 不存在。
  exit /b 1
)

rem 未显式指定工具链时，优先使用 Qt 自带的 MinGW，其次系统 PATH 中的 g++
if "%MINGW_DIR%"=="" (
  for /d %%M in ("%QT_DIR%\..\..\Tools\mingw*\bin" "%QT_DIR%\..\Tools\mingw*\bin") do (
    if exist "%%M\g++.exe" set "MINGW_DIR=%%M"
  )
)
if not "%MINGW_DIR%"=="" (
  if not exist "%MINGW_DIR%\g++.exe" (
    echo [错误] %MINGW_DIR%\g++.exe 不存在。
    exit /b 1
  )
  set "PATH=%MINGW_DIR%;%PATH%"
)

set "PATH=%QT_DIR%\bin;%PATH%"
where g++ >nul 2>nul || (echo [错误] PATH 中找不到 g++，请安装 MinGW-w64。 & exit /b 1)
g++ --version | findstr /r "^g++" 

set "BUILD_DIR=%~dp0build-mingw"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
pushd "%BUILD_DIR%"

qmake "%~dp0ZETAIClipboard.pro" -spec win32-g++ "CONFIG+=release" || goto :fail
mingw32-make -j%NUMBER_OF_PROCESSORS% || goto :fail

if not exist "release\ZETAIClipboard.exe" goto :fail
if exist "%QT_DIR%\bin\windeployqt.exe" (
  echo [部署] 收集 Qt 运行库...
  "%QT_DIR%\bin\windeployqt.exe" --no-translations --no-system-d3d-compiler --no-opengl-sw "release\ZETAIClipboard.exe"
)
echo.
echo [完成] %BUILD_DIR%\release\ZETAIClipboard.exe
popd
exit /b 0

:fail
echo [失败] 构建未成功，请检查上面的错误信息。
popd
exit /b 1
