@echo off
rem Starts the VR copy of Invisible War. Start SteamVR and connect the headset first.
rem PowerShell is used because the game only accepts its option after exactly one space, and "start" adds two.
cd /d "%~dp0System"
powershell -NoProfile -Command "Start-Process -FilePath (Join-Path (Get-Location).ProviderPath 'DX2Main.exe') -ArgumentList '-NoIMeanItReally' -WorkingDirectory (Get-Location).ProviderPath"
