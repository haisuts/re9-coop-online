@echo off
rem Builds and runs the offline test of the direct (IP) transport: a host and two guests on this PC,
rem with 15 percent of all datagrams dropped. Prints PASS or FAIL for each of the three.
setlocal
set HERE=%~dp0
set SRC=%HERE%..\..\re9coop\plugin\src
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%HERE%obj" mkdir "%HERE%obj"
pushd "%HERE%obj"
cl /nologo /O2 /MT /W4 /EHsc /std:c++20 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /DRE9COOP_DIRECT_TEST_LOSS=15 ^
   /I"%SRC%" "%HERE%direct_test.cpp" "%SRC%\direct.cpp" /Fe:direct_test.exe ws2_32.lib || (popd & exit /b 1)
start /b "" direct_test.exe host > host.txt
start /b "" direct_test.exe g1 > g1.txt
start /b "" direct_test.exe g2 > g2.txt
ping -n 46 127.0.0.1 >nul
type host.txt g1.txt g2.txt
popd
