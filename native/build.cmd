@echo off
setlocal
cd /d "%~dp0"
python import_assets.py
if errorlevel 1 exit /b 1
set "VSROOT=C:\Program Files\Microsoft Visual Studio\2022\Professional"
call "%VSROOT%\VC\Auxiliary\Build\vcvarsall.bat" x64 uwp 10.0.26100.0
if errorlevel 1 exit /b 1
set "LIB=%VSROOT%\VC\Tools\MSVC\14.44.35207\lib\x64;C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0\um\x64;C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0\ucrt\x64;%LIB%"
set "SDLROOT=third_party\SDL3-uwp"
set "SDLOUT=%SDLROOT%\VisualC-WinRT\x64\Release\SDL-UWP"
if not exist "%SDLOUT%\SDL3.lib" (
  "%VSROOT%\MSBuild\Current\Bin\MSBuild.exe" "%SDLROOT%\VisualC-WinRT\SDL-UWP.vcxproj" /m /t:Build /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /p:BaseOutputPath=build\ /p:OutputPath=build\ /v:minimal
  if errorlevel 1 exit /b 1
)
copy /y "%SDLOUT%\SDL3.dll" build\package\SDL3.dll >nul
copy /y "%SDLOUT%\SDL3.pri" build\package\SDL3.pri >nul
if defined CVR_DATA_WIN (
  if not exist "%CVR_DATA_WIN%" (
    echo CVR_DATA_WIN does not exist: %CVR_DATA_WIN%
    exit /b 1
  )
  copy /y "%CVR_DATA_WIN%" build\package\data.win >nul
  if errorlevel 1 exit /b 1
) else if exist build\package\data.win (
  echo A previous data.win is still in the package. Set CVR_DATA_WIN to the intended Windows VM build before rebuilding.
  exit /b 1
)
cl /nologo /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWINAPI_FAMILY=WINAPI_FAMILY_APP /Ibuild /Iwrapper /I"%SDLROOT%\include" /I"C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\cppwinrt" /c App.cpp /Fobuild\App.obj
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWINAPI_FAMILY=WINAPI_FAMILY_APP /Ibuild /Iwrapper /I"%SDLROOT%\include" /I"C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\cppwinrt" /c wrapper\runner_host.cpp /Fobuild\runner_host.obj
if errorlevel 1 exit /b 1
link /nologo /OUT:build\package\ReVamped.exe /APPCONTAINER /SUBSYSTEM:WINDOWS build\App.obj build\runner_host.obj windowsapp.lib d3d11.lib d2d1.lib windowscodecs.lib "%SDLOUT%\SDL3.lib"
if errorlevel 1 exit /b 1
"C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\makeappx.exe" pack /d build\package /p build\ReVamped.NativePreview.unsigned.msix /o
exit /b %errorlevel%
