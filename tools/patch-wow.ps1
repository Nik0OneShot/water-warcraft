<#
  NikoCraft client patch for a player's own WoW 3.3.5a client (Patch-WoW.bat runs this). It
    - changes Wow.exe so it loads NikoCraft's login screen and interface files (the original kept: Wow.exe.nikocraft-original),
    - builds NikoCraft's client patch (Data\patch-N.MPQ) from the client's own files (tools\client-patch\build.py),
    - copies NikoCraft's addons into Interface\AddOns,
    - points the client at this PC's server (Data\enUS\realmlist.wtf: set realmlist 127.0.0.1; the old one kept).
  Run it again after updating NikoCraft. Needs Python 3.10+ (python.org); it offers to install numpy and Pillow.

    powershell -ExecutionPolicy Bypass -File tools\patch-wow.ps1 [-Client "C:\Games\WoW 3.3.5a"] [-Yes]
#>
param(
    [string]$Client = '',
    [switch]$Yes          # install numpy / Pillow without asking
)
# (not Stop: Windows PowerShell turns a native program's stderr into errors - a failed "import numpy" would end the
# script before the offer to install it; every step checks its own result)
$ErrorActionPreference = 'Continue'

$Root = Split-Path $PSScriptRoot -Parent
$Remember = Join-Path $PSScriptRoot 'wow-folder.txt'
function Say([string]$msg) { Write-Host "[NikoCraft] $msg" }
function Fail([string]$msg) { Write-Host "[NikoCraft] $msg" -ForegroundColor Yellow; exit 1 }

# --- the server's game data: the patch is made from the same tables the server uses ---
if (-not (Test-Path (Join-Path $Root 'repack\data\dbc\Spell.dbc'))) {
    Fail ("The server's game data is missing. Download AzerothCore's client-data v16 (1.2 GB):`n" +
        "    https://github.com/wowgaming/client-data/releases/download/v16/data.zip`n" +
        "  and unzip it into $(Join-Path $Root 'repack\data') - then run this again.")
}

# --- the WoW folder ---
if (-not $Client -and (Test-Path $Remember)) {
    $saved = (Get-Content $Remember -TotalCount 1).Trim()
    if ($saved -and (Test-Path (Join-Path $saved 'Wow.exe'))) {
        $answer = if ($Yes) { 'y' } else { Read-Host "Patch the WoW client in `"$saved`"? [Y/n]" }
        if ($answer -eq '' -or $answer -match '^[Yy]') { $Client = $saved }
    }
}
if (-not $Client) {
    $Client = Read-Host 'Your WoW 3.3.5a folder (the one with Wow.exe - you can drag it into this window), then Enter'
}
$Client = $Client.Trim().Trim('"')
if (-not (Test-Path (Join-Path $Client 'Wow.exe'))) { Fail "No Wow.exe in `"$Client`"." }
if (-not (Test-Path (Join-Path $Client 'Data\enUS\locale-enUS.MPQ'))) {
    Fail 'NikoCraft needs an English (enUS) 3.3.5a client - this one has no Data\enUS\locale-enUS.MPQ.'
}
$exePath = (Resolve-Path (Join-Path $Client 'Wow.exe')).Path
if (Get-Process Wow -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exePath }) {
    Fail 'This WoW client is running - close it, then run this again.'
}
Set-Content -Path $Remember -Value $Client -Encoding utf8

# --- Python 3.10+, with numpy and Pillow (the icons and the shapes on the ground are drawn with them) ---
$python = $null
foreach ($candidate in @(@('py', '-3'), @('python'))) {
    if (-not (Get-Command $candidate[0] -ErrorAction SilentlyContinue)) { continue }
    $exeArgs = @($candidate | Select-Object -Skip 1)
    $ok = & $candidate[0] @exeArgs -c "import sys; print(int(sys.version_info >= (3, 10)))" 2>$null
    if ($ok -eq '1') { $python = $candidate; break }
}
if (-not $python) {
    Fail ('Python 3.10 or newer is needed to build the client patch. Install it from https://www.python.org/downloads/' +
        "`n  (tick `"Add python.exe to PATH`"), then run this again.")
}
$py = $python[0]
$pyArgs = @($python | Select-Object -Skip 1)
& $py @pyArgs -c "import numpy, PIL" 2>$null
if ($LASTEXITCODE -ne 0) {
    $answer = if ($Yes) { 'y' } else { Read-Host 'The client patch needs two Python libraries, numpy and Pillow. Install them now (pip)? [Y/n]' }
    if (-not ($answer -eq '' -or $answer -match '^[Yy]')) { Fail 'Not installed - the patch needs them. Run this again when you want to.' }
    & $py @pyArgs -m pip install --user numpy pillow
    & $py @pyArgs -c "import numpy, PIL" 2>$null
    if ($LASTEXITCODE -ne 0) { Fail 'numpy / Pillow still not found - see the pip output above.' }
}

# --- Wow.exe, then the patch ---
Say 'Patching Wow.exe (the original is kept as Wow.exe.nikocraft-original)...'
& $py @pyArgs (Join-Path $Root 'tools\client-patch\patch_exe.py') $Client
if ($LASTEXITCODE -ne 0) { Fail 'Wow.exe was not patched (see above).' }
Say 'Building the client patch from your client''s files (a minute or two)...'
& $py @pyArgs (Join-Path $Root 'tools\client-patch\build.py') $Client
if ($LASTEXITCODE -ne 0) { Fail 'The client patch was not written (see above).' }

# --- the addons ---
foreach ($addon in Get-ChildItem (Join-Path $Root 'addon') -Directory | Where-Object { Test-Path (Join-Path $_.FullName "$($_.Name).toc") }) {
    Say "Addon: $($addon.Name)"
    robocopy $addon.FullName (Join-Path $Client "Interface\AddOns\$($addon.Name)") /MIR /NJH /NJS /NDL /NFL /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { Fail "Could not copy the $($addon.Name) addon." }
}

# --- the realm: this PC ---
$realmlist = Join-Path $Client 'Data\enUS\realmlist.wtf'
$wanted = 'set realmlist 127.0.0.1'
$current = if (Test-Path $realmlist) { (Get-Content $realmlist -Raw).Trim() } else { '' }
if ($current -ne $wanted) {
    if ($current -and -not (Test-Path "$realmlist.before-nikocraft")) { Copy-Item $realmlist "$realmlist.before-nikocraft" }
    Set-Content -Path $realmlist -Value $wanted -Encoding ascii
    Say 'realmlist.wtf now points at this PC (the old one: realmlist.wtf.before-nikocraft).'
}

Say 'Done - your client is ready for NikoCraft. Start the server (Start-NikoCraft.bat), then Wow.exe.'
