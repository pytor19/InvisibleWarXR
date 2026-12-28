# Downloads the OpenXR headers and loader (Khronos, Apache-2.0) from nuget.org into external\ and checks them.
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.IO.Compression.FileSystem
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$packages = @(
    @{ Folder = 'openxr';         Name = 'OpenXR.Loader';  Hash = 'A9286F2977A207689E6838487C85685317309B7BD1F528655E552C760E335B12' }
    @{ Folder = 'openxr-headers'; Name = 'OpenXR.Headers'; Hash = 'F1BD28E0EB0CF6C476E211F3E9201DD480D7CF37BE4C8BA75EBBA9C60B75A8C8' }
)
foreach ($p in $packages) {
    $dir = Join-Path $PSScriptRoot "external\$($p.Folder)"; $zip = "$dir\package.zip"
    New-Item -ItemType Directory -Force $dir | Out-Null
    if (-not (Test-Path $zip)) { Invoke-WebRequest "https://www.nuget.org/api/v2/package/$($p.Name)/1.0.10.2" -OutFile $zip -UseBasicParsing }
    if ((Get-FileHash $zip).Hash -ne $p.Hash) { throw "$zip is not the expected file. Delete it and try again." }
    if (-not (Test-Path "$dir\files")) { [IO.Compression.ZipFile]::ExtractToDirectory($zip, "$dir\files") }
    "$($p.Name) ready"
}
