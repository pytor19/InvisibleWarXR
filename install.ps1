# Makes a separate VR copy of the game and puts the mod in it. The original game folder is only read, never changed.
#   .\install.ps1 -Game 'C:\Program Files\GOG Galaxy\Games\Deus Ex - Invisible War' -Target 'D:\Games\InvisibleWarXR'
# Run it again after a new build to update the copy; your iwstereo.ini there is kept.
param([Parameter(Mandatory)][string]$Game, [Parameter(Mandatory)][string]$Target)
$ErrorActionPreference = 'Stop'
$Game = (Resolve-Path -LiteralPath $Game).ProviderPath.TrimEnd('\')
$Target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Target).TrimEnd('\')
if ("$Target\".StartsWith("$Game\", 'OrdinalIgnoreCase') -or "$Game\".StartsWith("$Target\", 'OrdinalIgnoreCase')) { throw 'Target must be a separate folder outside the game folder.' }
if (-not (Test-Path -LiteralPath "$Game\System\DX2Main.exe")) { throw "No System\DX2Main.exe in $Game" }
$dll = "$PSScriptRoot\out\d3d8.dll"; $loader = "$PSScriptRoot\external\openxr\files\native\Win32\release\bin\openxr_loader.dll"
foreach ($f in $dll, $loader) { if (-not (Test-Path -LiteralPath $f)) { throw "$f is missing: run fetch-deps.ps1 and build.cmd first." } }
# The mod uses fixed addresses inside this one program file.
if ((Get-FileHash -LiteralPath "$Game\System\DX2Main.exe").Hash -ne 'F31DB8C8D5C6CE33A4D8F4E0025E246DD3823026518F01F8BFA731A38F446692') { throw 'This is not the GOG version of DX2Main.exe that the mod was made for.' }

if (-not (Test-Path -LiteralPath "$Target\System\DX2Main.exe")) {
    'Copying the game, this can take a few minutes...'
    robocopy $Game $Target /E /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying failed (robocopy $LASTEXITCODE)." }
}

# The game's own settings files are changed only in the copy, always starting from the original ones.
$latin = [Text.Encoding]::GetEncoding(28591)
function Edit-Ini([string]$Name, [hashtable]$Sections) {
    $lines = [Collections.Generic.List[string]]([IO.File]::ReadAllText("$Game\System\$Name", $latin) -split "`r`n")
    foreach ($section in $Sections.Keys) {
        $start = $lines.IndexOf("[$section]"); if ($start -lt 0) { throw "$Name has no [$section]" }
        foreach ($key in $Sections[$section].Keys) {
            $at = -1; for ($i = $start + 1; $i -lt $lines.Count -and $lines[$i] -notmatch '^\['; $i++) { if ($lines[$i].StartsWith("$key=")) { $at = $i } }
            $line = "$key=$($Sections[$section][$key])"; if ($at -ge 0) { $lines[$at] = $line } else { $lines.Insert($start + 1, $line) }
        }
    }
    [IO.File]::WriteAllText("$Target\System\$Name", ($lines -join "`r`n"), $latin)
}
# Conversations: text centred at the top.
$text = @{ Placement_Y = 'TOP'; TextAlign_Horiz = 'TEXT_CENTER'; TextColor_A = 255; TextShadowColor_A = 255 }
Edit-Ini 'DX2UI.ini' @{ 'CinematicWindow.CinematicBottomWindow' = $text; 'CinematicChoiceWindow' = $text + @{ SelectedColor_A = 255; UnselectedColor_A = 255 } }
# No start-up logos.
$default = [IO.File]::ReadAllText("$Game\System\Default.ini", $latin)
[IO.File]::WriteAllText("$Target\System\Default.ini", [regex]::Replace($default, '(?m)^ShortIntroMovies__d=[^\r\n]*', 'ShortIntroMovies__d='), $latin)

Copy-Item -LiteralPath $dll, $loader -Destination "$Target\System" -Force
Copy-Item -LiteralPath "$PSScriptRoot\game\Play in VR.cmd" -Destination $Target -Force
if (-not (Test-Path -LiteralPath "$Target\System\iwstereo.ini")) { Copy-Item -LiteralPath "$PSScriptRoot\game\iwstereo.ini" -Destination "$Target\System" }
"Installed in $Target. Start SteamVR, then 'Play in VR.cmd'."
