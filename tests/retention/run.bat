@echo off
rem Builds and runs the unit tests of the retention rule engine (src\RetentionCore.cpp).
rem Needs Visual Studio with the C++ toolset. Build output goes to %TEMP%\ditto-retention-tests.
setlocal
set "SRC=%~dp0..\..\src"
set "TESTS=%~dp0"
set "OUT=%TEMP%\ditto-retention-tests"
if not exist "%OUT%" mkdir "%OUT%"

where cl >nul 2>nul && goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" ( echo Visual Studio not found, run this from a Developer Command Prompt & exit /b 1 )
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR ( echo No Visual Studio with the C++ toolset found & exit /b 1 )
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

:build
pushd "%OUT%"
if not exist sqlite.obj cl /nologo /c /O1 /w "%SRC%\sqlite\sqlite3mc_amalgamation.c" /Fosqlite.obj || goto failed
cl /nologo /EHsc /W3 /utf-8 /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I "%SRC%" "%TESTS%RetentionTests.cpp" "%SRC%\RetentionCore.cpp" "%SRC%\TinyXml\tinyxml.cpp" "%SRC%\TinyXml\tinystr.cpp" "%SRC%\TinyXml\tinyxmlerror.cpp" "%SRC%\TinyXml\tinyxmlparser.cpp" sqlite.obj /Fe:RetentionTests.exe user32.lib advapi32.lib || goto failed
.\RetentionTests.exe
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:failed
popd
exit /b 1
