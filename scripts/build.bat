@echo off
setlocal
cd /d "%~dp0.."
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
  for /f "usebackq tokens=*" %%D in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%D"
  if not defined VS exit /b 1
  call "%%VS%%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo || exit /b 1
)
if not exist build mkdir build
set "FLAGS=/nologo /std:c++17 /await:strict /EHsc /permissive- /MT /utf-8 /Zc:__cplusplus /Zc:preprocessor /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DNDEBUG /O1 /GL /Gy /Gw /W4 /WX /MP /Fo:build\"
set "LIBS=user32.lib gdi32.lib gdiplus.lib comctl32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib comdlg32.lib uuid.lib windowscodecs.lib d2d1.lib dxgi.lib d3d11.lib mfplat.lib mfreadwrite.lib mfuuid.lib WindowsApp.lib shcore.lib xmllite.lib dwmapi.lib dcomp.lib oleacc.lib advapi32.lib uxtheme.lib crypt32.lib delayimp.lib"
set "LINKFLAGS=/LTCG /incremental:no /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:crypt32.dll /DELAYLOAD:dxgi.dll /DELAYLOAD:d3d11.dll /DELAYLOAD:WindowsCodecs.dll /DELAYLOAD:d2d1.dll /DELAYLOAD:gdiplus.dll /DELAYLOAD:xmllite.dll"
if "%1"=="test" goto tests
if "%1"=="check" (
  cl %FLAGS% /c src\main.cpp src\platform\*.cpp
  if errorlevel 1 exit /b 1
  exit /b 0
)
cl /nologo /c /TC /O1 /MT /W3 /Gy /Gw /Fo:build\puff.obj third_party\puff\puff.c || exit /b 1
rc /nologo /fo build\app.res assets\app.rc || exit /b 1
cl %FLAGS% src\main.cpp src\platform\*.cpp src\ui\*.cpp build\app.res build\puff.obj /Fe:build\LightPreview.exe /link /SUBSYSTEM:WINDOWS /DELAYLOAD:mfplat.dll /DELAYLOAD:dcomp.dll /DELAYLOAD:oleacc.dll %LINKFLAGS% %LIBS% || exit /b 1
if "%1"=="app" exit /b 0
:tests
cl %FLAGS% src\tests\tests.cpp build\documents.obj build\imaging.obj build\load.obj build\runtime.obj build\markup.obj build\pdf_copy.obj build\pdf_edit.obj build\pdf_surface.obj build\hdr.obj build\puff.obj build\subject_ml.obj build\attachments.obj build\drop.obj build\timeline.obj build\cut.obj build\gainmap.obj build\ocr.obj build\pdf_text.obj build\annotation.obj /Fe:build\tests.exe /link %LINKFLAGS% %LIBS% || exit /b 1
build\tests.exe || exit /b 1
dumpbin /nologo /dependents build\LightPreview.exe > build\imports.txt || exit /b 1
findstr /i "vcruntime msvcp140 clr.dll webview wininet winhttp" build\imports.txt > nul && exit /b 1
for %%I in (build\LightPreview.exe) do (
  echo LightPreview.exe %%~zI bytes
  if %%~zI GTR 786432 exit /b 1
)
echo BUILD_OK
