<#
  NikoCraft deploy: copies a finished SylCore build into the repack folder.

  - binaries (+ .pdb for crash dumps) and runtime DLLs  -> repack\server
  - *.conf.dist templates                                -> repack\server\configs
    (a .conf is only created when it does not exist yet; your edits are never overwritten)
  - SQL used by the auto-updater                         -> repack\source
  - NikoCraft's addons (addon\*: the panel, the talents)  -> game\...\Interface\AddOns\*
  - the client patch (tools\client-patch\build.py)       -> game\...\Data\patch-N.MPQ
    (patch_exe.py first: Wow.exe loads the changed character creation screen and spell book; the original is kept)

  Usage:  powershell -ExecutionPolicy Bypass -File tools\deploy.ps1 [-Config RelWithDebInfo]
#>
param(
    [string]$Config = 'RelWithDebInfo'
)
$ErrorActionPreference = 'Stop'

$Root    = Split-Path $PSScriptRoot -Parent
$Src     = Join-Path $Root 'sylcore\SylCore-WoTLK'
$Bin     = Join-Path $Root "build\bin\$Config"
$Repack  = Join-Path $Root 'repack'
$Server  = Join-Path $Repack 'server'
$Configs = Join-Path $Server 'configs'
$OpenSSL = 'C:\Program Files\OpenSSL-Win64\bin'
$Utf8    = New-Object System.Text.UTF8Encoding($false)

if (-not (Test-Path (Join-Path $Bin 'worldserver.exe'))) { throw "No build found in $Bin - build first (tools\build.ps1)." }
if (Get-Process worldserver, authserver -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Server*" }) {
    throw 'The repack servers are running. Stop them first (Stop-NikoCraft.bat), then deploy.'
}

New-Item -ItemType Directory -Force -Path $Server, $Configs, (Join-Path $Configs 'modules'), (Join-Path $Server 'logs'), (Join-Path $Server 'lua_scripts') | Out-Null

# --- binaries ---------------------------------------------------------------
Write-Host "Copying binaries from $Bin"
Get-ChildItem $Bin -File | Where-Object { $_.Extension -in '.exe', '.dll', '.pdb' } | Copy-Item -Destination $Server -Force
Copy-Item (Join-Path $Repack 'mysql\lib\libmysql.dll') $Server -Force
# legacy.dll is the OpenSSL "legacy" provider; SylCore asserts it sits next to the executables.
foreach ($dll in 'libcrypto-3-x64.dll', 'libssl-3-x64.dll', 'legacy.dll') { Copy-Item (Join-Path $OpenSSL $dll) $Server -Force }

# --- configs ----------------------------------------------------------------
function Set-ConfValue([string]$Text, [string]$Key, [string]$Value) {
    $pattern = '(?m)^' + [regex]::Escape($Key) + '[ \t]*=[^\r\n]*'
    if ($Text -notmatch $pattern) { throw "Config key '$Key' not found" }
    return [regex]::Replace($Text, $pattern, "$Key = $Value")
}

# Repack-specific values, applied only when a .conf is first created.
$Overrides = @{
    'worldserver.conf' = [ordered]@{
        'DataDir'         = '"../data"'
        'LogsDir'         = '"logs"'
        'SourceDirectory' = '"../source"'
        'MySQLExecutable' = '"../mysql/bin/mysql.exe"'
        'BindIP'          = '"127.0.0.1"'
    }
    'authserver.conf'  = [ordered]@{
        'LogsDir'         = '"logs"'
        'SourceDirectory' = '"../source"'
        'MySQLExecutable' = '"../mysql/bin/mysql.exe"'
        'BindIP'          = '"127.0.0.1"'
    }
}

$distFiles = Get-ChildItem (Join-Path $Bin 'configs') -Recurse -Filter '*.conf.dist'
foreach ($dist in $distFiles) {
    $relDir  = $dist.DirectoryName.Substring((Join-Path $Bin 'configs').Length).TrimStart('\')
    $destDir = if ($relDir) { Join-Path $Configs $relDir } else { $Configs }
    New-Item -ItemType Directory -Force -Path $destDir | Out-Null
    Copy-Item $dist.FullName $destDir -Force   # always refresh the .dist so new options are visible

    $confName = $dist.Name -replace '\.dist$', ''
    $confPath = Join-Path $destDir $confName
    if (Test-Path $confPath) {
        # Report settings the new template has but the existing .conf lacks (the server would use defaults).
        $keyRx = '(?m)^([A-Za-z][\w.]*)[ \t]*='
        $have = @{}; foreach ($m in [regex]::Matches([IO.File]::ReadAllText($confPath), $keyRx)) { $have[$m.Groups[1].Value] = 1 }
        $missing = @([regex]::Matches([IO.File]::ReadAllText($dist.FullName), $keyRx) | ForEach-Object { $_.Groups[1].Value } | Where-Object { -not $have.ContainsKey($_) } | Select-Object -Unique)
        if ($missing.Count) {
            Write-Warning ("{0} is missing {1} setting(s) from the new template: {2}" -f $confName, $missing.Count, (($missing | Select-Object -First 8) -join ', ') + $(if ($missing.Count -gt 8) { ', ...' } else { '' }))
            Write-Warning "  Compare with $($dist.Name), or delete $confName and re-deploy."
        }
        continue
    }

    $text = [IO.File]::ReadAllText($dist.FullName)
    if ($Overrides.ContainsKey($confName)) {
        foreach ($kv in $Overrides[$confName].GetEnumerator()) { $text = Set-ConfValue $text $kv.Key $kv.Value }
    }
    [IO.File]::WriteAllText($confPath, $text, $Utf8)
    Write-Host "  created $confPath"
}

$robo = { param($from, $to) robocopy $from $to /MIR /NJH /NJS /NDL /NFL /NP | Out-Null; if ($LASTEXITCODE -ge 8) { throw "robocopy failed: $from" } }

# --- Eluna bundled extensions (only adds missing files; your scripts are never touched) ---
$binLua = Join-Path $Bin 'lua_scripts'
if (Test-Path $binLua) {
    robocopy $binLua (Join-Path $Server 'lua_scripts') /E /XC /XN /XO /NJH /NJS /NDL /NFL /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw 'robocopy failed: lua_scripts' }
    # NikoCraft's own NpcBots.ext only holds constants for the bot API, so keep it current
    $npcbotsExt = Join-Path $binLua 'extensions\NpcBots.ext'
    if (Test-Path $npcbotsExt) { Copy-Item $npcbotsExt (Join-Path $Server 'lua_scripts\extensions\NpcBots.ext') -Force }
}

# --- SQL for the database auto-updater ---------------------------------------
# the talent rework's spells and talents (tools\talents\rework.py) - written again first, so the server and the client
# patch (build.py reads the same source) never differ
$pythonForRework = Get-Command python -ErrorAction SilentlyContinue
if ($pythonForRework) { & $pythonForRework.Source (Join-Path $PSScriptRoot 'talents\rework.py') }
else { Write-Warning 'Python not found: the talent rework SQL was not written again - see tools\talents\rework.py.' }
# ... and the Classless spells' (tools\classless\classless.py: the spells, the start they replace, the trainers)
if ($pythonForRework) { & $pythonForRework.Source (Join-Path $PSScriptRoot 'classless\classless.py') }
else { Write-Warning 'Python not found: the Classless spells SQL was not written again - see tools\classless\classless.py.' }
# ... and the telegraphs' Swing (tools\telegraphs\telegraphs.py: a creature's swing winding up)
if ($pythonForRework) { & $pythonForRework.Source (Join-Path $PSScriptRoot 'telegraphs\telegraphs.py') }
else { Write-Warning 'Python not found: the telegraphs SQL was not written again - see tools\telegraphs\telegraphs.py.' }
Write-Host 'Mirroring SQL into repack\source'
& $robo (Join-Path $Src 'data\sql') (Join-Path $Repack 'source\data\sql')
Get-ChildItem (Join-Path $Src 'modules') -Directory | ForEach-Object {
    $modSql = Join-Path $_.FullName 'data\sql'
    if (Test-Path $modSql) { & $robo $modSql (Join-Path $Repack "source\modules\$($_.Name)\data\sql") }
}

# --- NikoCraft's addons (the bot panel, the wide talent window) -> the repack's WoW client ---
$client = Join-Path $Root 'game\World Of Warcraft 3.3.5a'
if (Test-Path (Join-Path $client 'Wow.exe')) {
    # a folder with a .toc is an addon
    foreach ($addon in Get-ChildItem (Join-Path $Root 'addon') -Directory | Where-Object { Test-Path (Join-Path $_.FullName "$($_.Name).toc") }) {
        Write-Host "Copying the $($addon.Name) addon into the WoW client"
        & $robo $addon.FullName (Join-Path $client "Interface\AddOns\$($addon.Name)")
    }
}

# --- the level cap: the spells the C++ creature scripts cast (the worldserver reads them at startup) ---
$pythonForSpells = Get-Command python -ErrorAction SilentlyContinue
if ($pythonForSpells) { & $pythonForSpells.Source (Join-Path $PSScriptRoot 'levels\script_spells.py') }
else { Write-Warning 'Python not found: the script spell list (repack\server\nikocraft_script_spells.txt) was not written - see tools\levels\script_spells.py.' }

# --- the client patch (the client's own copy of tables NikoCraft changes, e.g. Undead knowing Common) ---
if (Test-Path (Join-Path $client 'Wow.exe')) {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if ($python) {
        # Wow.exe stops checking the login screen's and the interface's files (original kept), so the creation
        # screen and the spell book's class tabs can load
        & $python.Source (Join-Path $PSScriptRoot 'client-patch\patch_exe.py') $client
        & $python.Source (Join-Path $PSScriptRoot 'client-patch\build.py') $client
        if ($LASTEXITCODE -ne 0) { Write-Warning 'The client patch was not updated (see above).' }
    } else {
        Write-Warning 'Python not found: the client patch (Data\patch-N.MPQ) was not built - see tools\client-patch\build.py.'
    }
}

Write-Host 'Deploy complete.'
