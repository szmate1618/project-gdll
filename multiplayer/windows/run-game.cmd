@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="" goto arguments
if exist "output\godollo.glb.gdmap" goto prepared
if exist "output\godollo.glb.zst" goto compressed
if not exist "output\godollo.glb" goto sample
"%~dp0godollo_client.exe" output/godollo.glb
exit /b %errorlevel%
:prepared
"%~dp0godollo_client.exe" output/godollo.glb.gdmap
exit /b %errorlevel%
:compressed
"%~dp0godollo_client.exe" output/godollo.glb.zst
exit /b %errorlevel%
:sample
"%~dp0godollo_client.exe" assets/test.glb --no-trees --zombie-count 0
exit /b %errorlevel%

:arguments
"%~dp0godollo_client.exe" %*
exit /b %errorlevel%
