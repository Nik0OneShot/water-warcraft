<#
  NikoCraft launcher - start / stop / status for the singleplayer repack.
  Called by Start-NikoCraft.bat and Stop-NikoCraft.bat in the repack root.
#>
param(
    [ValidateSet('start', 'stop', 'status')]
    [string]$Action = 'status'
)
$ErrorActionPreference = 'Continue'

$Root   = Split-Path $PSScriptRoot -Parent
$MySQL  = Join-Path $Root 'mysql'
$MyIni  = Join-Path $MySQL 'my.ini'
$Server = Join-Path $Root 'server'

function Write-Step([string]$msg) { Write-Host "[NikoCraft] $msg" }

# Starts a server in its own console window, minimized and NOT activated (SW_SHOWMINNOACTIVE): the window you're in -
# the game, a browser - keeps the focus and the mouse (starting the servers snatched both). Start-Process can't ask
# for that: its Minimized activates the window, as a normal start does.
if (-not ('NikoCraftLauncher.Quiet' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
namespace NikoCraftLauncher {
    public static class Quiet {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct STARTUPINFO {
            public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
            public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
            public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
        }
        [StructLayout(LayoutKind.Sequential)]
        struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern bool CreateProcess(string app, StringBuilder cmd, IntPtr procAttr, IntPtr threadAttr, bool inherit,
            uint flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
        [DllImport("kernel32.dll")]
        static extern bool CloseHandle(IntPtr handle);
        const int STARTF_USESHOWWINDOW = 1;
        const short SW_SHOWMINNOACTIVE = 7;
        const uint CREATE_NEW_CONSOLE = 0x10;
        public static int Start(string exe, string dir) {
            STARTUPINFO si = new STARTUPINFO();
            si.cb = Marshal.SizeOf(si);
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_SHOWMINNOACTIVE;
            PROCESS_INFORMATION pi;
            if (!CreateProcess(exe, new StringBuilder("\"" + exe + "\""), IntPtr.Zero, IntPtr.Zero, false, CREATE_NEW_CONSOLE,
                    IntPtr.Zero, dir, ref si, out pi))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return pi.dwProcessId;
        }
    }
}
'@
}

function Start-Quietly([string]$exe, [string]$dir) {
    Get-Process -Id ([NikoCraftLauncher.Quiet]::Start($exe, $dir))
}

function Get-RepackProcess([string]$name, [string]$dir) {
    Get-Process $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($dir, [StringComparison]::OrdinalIgnoreCase) }
}

function Test-MySQL {
    cmd /c "`"$MySQL\bin\mysqladmin.exe`" --defaults-file=`"$MyIni`" -uroot --connect-timeout=2 ping >nul 2>&1"
    return $LASTEXITCODE -eq 0
}

# Sends Ctrl+Break to a console process (graceful shutdown: worldserver saves all players, same as Ctrl+C).
# Not Ctrl+C: a process can inherit "ignore Ctrl+C" from whatever started it (Git Bash does that), and then
# it never gets the signal; Ctrl+Break can't be ignored that way. The helper keeps a handler of its own so
# the event doesn't close it too.
# Runs in a hidden helper process because attaching to another console detaches our own.
function Send-CtrlC([int]$TargetPid) {
    $code = @"
Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
public static class NikoCraftCon {
    public delegate bool Handler(uint ctrlType);
    static readonly Handler Keep = t => true;
    [DllImport("kernel32.dll")] static extern bool FreeConsole();
    [DllImport("kernel32.dll")] static extern bool AttachConsole(uint pid);
    [DllImport("kernel32.dll")] static extern bool SetConsoleCtrlHandler(Handler h, bool add);
    [DllImport("kernel32.dll")] static extern bool GenerateConsoleCtrlEvent(uint ev, uint group);
    public static int Send(uint pid) {
        FreeConsole();
        if (!AttachConsole(pid)) return 1;
        SetConsoleCtrlHandler(Keep, true);
        bool sent = GenerateConsoleCtrlEvent(1, 0); // CTRL_BREAK_EVENT
        System.Threading.Thread.Sleep(500);
        return sent ? 0 : 2;
    }
}
'@
exit [NikoCraftCon]::Send($TargetPid)
"@
    $enc = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($code))
    $p = Start-Process powershell -ArgumentList '-NoProfile', '-NonInteractive', '-EncodedCommand', $enc -WindowStyle Hidden -Wait -PassThru
    return $p.ExitCode -eq 0
}

function Stop-ServerProcess([string]$name, [int]$timeoutSec) {
    foreach ($proc in @(Get-RepackProcess $name $Server)) {
        Write-Step "Stopping $name (PID $($proc.Id)), saving and shutting down..."
        if (Send-CtrlC $proc.Id) {
            if ($proc.WaitForExit($timeoutSec * 1000)) { Write-Step "$name stopped."; continue }
            Write-Step "$name did not exit within $timeoutSec s; forcing it to close."
        } else {
            Write-Step "Could not signal $name; forcing it to close."
        }
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
    }
}

function Start-NikoCraft {
    if (-not (Test-Path (Join-Path $Server 'worldserver.exe'))) {
        Write-Step "server\worldserver.exe not found. Build and deploy first."; exit 1
    }
    # the server's game data (maps, vmaps, mmaps, dbc) comes from the WoW client, so a fresh install has none yet
    if (-not (Test-Path (Join-Path $Root 'data\dbc\Spell.dbc'))) {
        Write-Step "The server's game data is missing (data\dbc, maps, mmaps, vmaps)."
        Write-Step 'Download AzerothCore''s client-data v16 (1.2 GB): https://github.com/wowgaming/client-data/releases/download/v16/data.zip'
        Write-Step "and unzip it into $(Join-Path $Root 'data') - so that data\dbc, data\maps, data\mmaps and data\vmaps are there. Then start again."
        exit 1
    }

    if (Test-MySQL) {
        Write-Step 'MySQL already running.'
    } else {
        Write-Step 'Starting MySQL...'
        Start-Process (Join-Path $MySQL 'bin\mysqld.exe') -WindowStyle Hidden -ArgumentList `
            "--defaults-file=`"$MyIni`"", "--basedir=`"$MySQL`"", "--datadir=`"$MySQL\data`""
        $deadline = (Get-Date).AddSeconds(60)
        while (-not (Test-MySQL)) {
            if ((Get-Date) -gt $deadline) { Write-Step "MySQL did not start. See mysql\data\mysql-error.log"; exit 1 }
            Start-Sleep -Milliseconds 500
        }
        Write-Step 'MySQL is up.'
    }

    # Worldserver first: it applies all database updates (auth, characters, world).
    # The authserver is only started once the world is listening, so the two never
    # update the auth database at the same time and you can't log in too early.
    $world = Get-RepackProcess 'worldserver' $Server
    if ($world) { Write-Step 'Worldserver already running.' }
    else {
        # keep the last run's logs (the worldserver starts them over): Server.previous.log, Errors.previous.log
        foreach ($log in 'Server', 'Errors') {
            $file = Join-Path $Server "logs\$log.log"
            if (Test-Path $file) { Copy-Item $file (Join-Path $Server "logs\$log.previous.log") -Force -ErrorAction SilentlyContinue }
        }
        Write-Step 'Starting worldserver (its window - on the taskbar, it takes no focus - is your GM console)...'
        $world = Start-Quietly (Join-Path $Server 'worldserver.exe') $Server
    }

    Write-Step 'Waiting for the world to finish loading (first start or big updates can take a few minutes)...'
    while (-not (Test-WorldListening)) {
        if ($world.HasExited) { Write-Step 'Worldserver closed during startup. See server\logs\Server.log and Errors.log'; exit 1 }
        Start-Sleep -Seconds 1
    }
    Write-Step 'World is ready.'

    if (Get-RepackProcess 'authserver' $Server) { Write-Step 'Authserver already running.' }
    else {
        Write-Step 'Starting authserver...'
        Start-Quietly (Join-Path $Server 'authserver.exe') $Server | Out-Null
    }
    Write-Step 'Done. You can log in now.'
}

function Test-WorldListening {
    [bool](Get-NetTCPConnection -State Listen -LocalPort 8085 -ErrorAction SilentlyContinue)
}

function Stop-NikoCraft {
    Stop-ServerProcess 'worldserver' 120
    Stop-ServerProcess 'authserver' 20

    if (Test-MySQL) {
        Write-Step 'Stopping MySQL...'
        cmd /c "`"$MySQL\bin\mysqladmin.exe`" --defaults-file=`"$MyIni`" -uroot shutdown >nul 2>&1"
        $deadline = (Get-Date).AddSeconds(60)
        while (Get-RepackProcess 'mysqld' $MySQL) {
            if ((Get-Date) -gt $deadline) { Write-Step 'MySQL is taking a long time to stop; leaving it running.'; break }
            Start-Sleep -Milliseconds 500
        }
    }
    Write-Step 'All stopped.'
}

function Show-Status {
    $state = { param($ok) if ($ok) { 'running' } else { 'stopped' } }
    Write-Step ("MySQL:       " + (& $state (Test-MySQL)))
    Write-Step ("Authserver:  " + (& $state ([bool](Get-RepackProcess 'authserver' $Server))))
    Write-Step ("Worldserver: " + (& $state ([bool](Get-RepackProcess 'worldserver' $Server))))
}

switch ($Action) {
    'start'  { Start-NikoCraft }
    'stop'   { Stop-NikoCraft }
    'status' { Show-Status }
}
