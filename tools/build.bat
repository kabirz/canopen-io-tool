@echo off
rem 一键构建: 定位 Visual Studio 的 vcvars64 后用 vs preset 编译
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [error] vswhere not found, install Visual Studio
    exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT (
    echo [error] Visual Studio not found
    exit /b 1
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
cmake --preset vs || exit /b 1
cmake --build --preset vs-release || exit /b 1
echo [ok] out\bin\Release\canopen-io-tool.exe
endlocal
