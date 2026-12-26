@echo off
setlocal
pushd "%~dp0" || exit /b 1
if not defined VSCMD_VER (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
)
if not defined VSCMD_VER call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
if not exist build mkdir build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File icon.ps1 || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File dictionary.ps1 || exit /b 1
rc /nologo /fo build\Tinycast.res Tinycast.rc || exit /b 1
set "flags=/nologo /std:c++17 /permissive- /EHsc /utf-8 /W4 /WX /O2 /MT /Gy /Gw /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00"
cl %flags% /MP4 /c src\*.cpp /Fobuild\ || exit /b 1
link /nologo /out:build\Tinycast.exe /subsystem:windows /opt:ref /opt:icf /delayload:icu.dll /delayload:d3d11.dll /delayload:windows.data.pdf.dll /manifest:no build\*.obj build\Tinycast.res user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib advapi32.lib uuid.lib comctl32.lib dwmapi.lib d2d1.lib dwrite.lib windowscodecs.lib winsqlite3.lib icu.lib winhttp.lib windowsapp.lib psapi.lib comdlg32.lib oleaut32.lib propsys.lib imm32.lib shcore.lib ws2_32.lib bcrypt.lib crypt32.lib PowrProf.lib || exit /b 1
set "sample=build\Examples\colors.tcext\Contents"
if not exist "%sample%\Windows" mkdir "%sample%\Windows" || exit /b 1
if not exist "%sample%\Resources" mkdir "%sample%\Resources" || exit /b 1
copy /Y examples\colors\extension.json "%sample%\Resources\extension.json" >nul || exit /b 1
cl %flags% examples\colors\colors.cpp /Fo"build\Examples\colors.obj" /Fe"%sample%\Windows\colors.exe" /link /opt:ref /opt:icf windowsapp.lib || exit /b 1
if /i "%1"=="test" (
  call :verify --test test.txt || exit /b 1
  call :verify --e2e e2e.txt || exit /b 1
)
popd
exit /b 0

:verify
start /wait "" build\Tinycast.exe %1
set "result=%errorlevel%"
type build\%2
if not "%result%"=="0" (
  echo Tinycast %1 exited with code %result%
  exit /b 1
)
exit /b 0
