<#
  NikoCraft build: (re)configures and compiles SylCore with the toolchain set up for this repack.
  New modules dropped into sylcore\SylCore-WoTLK\modules are picked up automatically.

  Usage:  powershell -ExecutionPolicy Bypass -File tools\build.ps1 [-Config RelWithDebInfo] [-Jobs 1] [-Deploy]

  Gentle on the PC, so it stays usable while it builds: -Jobs compilers at once (default 1 - SylCore's /MP otherwise starts one per CPU thread in every
  project, and two projects at once made that two dozen), one project at a time, below-normal priority (the compilers
  inherit it), and MSBuild's helper processes gone when it's done. More jobs build faster and take more memory (each
  compiler takes about 0.5 - 2 GB).
#>
param(
    [string]$Config = 'RelWithDebInfo',
    [int]$Jobs = 1,
    [switch]$Deploy
)
$ErrorActionPreference = 'Stop'
[System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'

$Root  = Split-Path $PSScriptRoot -Parent
$Src   = Join-Path $Root 'sylcore\SylCore-WoTLK'
$Build = Join-Path $Root 'build'
$Boost = Join-Path $Root 'deps\boost_1_86_0'
$MySQL = Join-Path $Root 'repack\mysql'
$CMake = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'

$env:Boost_ROOT = $Boost
& $CMake -S $Src -B $Build -G 'Visual Studio 17 2022' -A x64 -T v143 `
    "-DBOOST_ROOT=$Boost" "-DBoost_ROOT=$Boost" `
    '-DOPENSSL_ROOT_DIR=C:\Program Files\OpenSSL-Win64' `
    "-DMYSQL_INCLUDE_DIR=$MySQL\include" "-DMYSQL_LIBRARY=$MySQL\lib\libmysql.lib" `
    -DSCRIPTS=static -DMODULES=static -DTOOLS_BUILD=none -DLUA_VERSION=lua52 -DWITH_WARNINGS=0 -Wno-dev
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }

& $CMake --build $Build --config $Config --parallel 1 -- /nologo /v:minimal "/p:CL_MPCount=$Jobs" /nr:false
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }

if ($Deploy) { & (Join-Path $PSScriptRoot 'deploy.ps1') -Config $Config }
