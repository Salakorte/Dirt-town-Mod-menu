@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
if not defined vs exit /b 1
call "%vs%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
pushd build
ml64 /nologo /c ..\src\economy_hook.asm
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /DNOMINMAX %DIRTMENU_TEST_FLAGS% /I..\sdk\game-imgui /LD ..\src\native_menu.cpp ..\src\dxgi.cpp ..\src\input.cpp ..\src\library.cpp ..\src\economy.cpp economy_hook.obj bcrypt.lib user32.lib comctl32.lib /link /DEF:..\src\dxgi.def /IMPLIB:dirtmenu_dxgi.lib /OUT:dxgi.dll
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 ..\tests\headers.cpp ..\src\library.cpp /Fe:headers.exe
if errorlevel 1 exit /b 1
headers.exe
exit /b %errorlevel%





