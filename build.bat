@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
msbuild "PixelGun.sln" /p:Configuration=Release /p:Platform=x64 /t:Rebuild /v:minimal
echo BUILD_EXIT_CODE=%ERRORLEVEL%
