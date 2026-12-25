# Spousti GDB testy z prikazove radky pres ST-LINK_gdbserver z CubeIDE (nic neflashuje).
# Konektor J1 ("JTAG", 2x5 1.27 mm): vychozi rozhrani JTAG, -Interface swd prepne na SWD.
# Pouziti:  powershell -File run_jtag.ps1 [-Test boot|hlidac|stav|hw|ulohy|zastaveni|fpb|vse|<soubor.gdb>] [-Config Release|Debug]
# POZOR: zastaveni jadra muze shodit I2C4 (dotyk, jas, TMP117) az do power-cyklu.
# Pred spustenim ukonci debug session v CubeIDE (ST-LINK smi drzet jen jeden).
param(
    [string]$Test = 'vse',
    [ValidateSet('Release','Debug')] [string]$Config = 'Release',
    [int]$BootWaitS = 20,
    [int]$TimeoutS = 60,     # po limitu se gdb ukonci a breakpointy v cipu se uklidi
    [ValidateSet('jtag','swd')] [string]$Interface = 'jtag'
)
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$proj = (Resolve-Path (Join-Path $here '..\..')).Path
$elf  = (Join-Path $proj "CM7\$Config\H757_21_CM7.elf")
if (-not (Test-Path $elf)) { Write-Host "Chybi $elf"; exit 1 }

function Find-Tool($pattern) {
    $f = Get-ChildItem "C:\ST\STM32CubeIDE*\STM32CubeIDE\plugins\$pattern" -ErrorAction SilentlyContinue |
         Sort-Object FullName | Select-Object -Last 1
    if (-not $f) { Write-Host "Nenalezeno: $pattern"; exit 1 }
    return $f.FullName
}
$server = Find-Tool '*stlink-gdb-server.win32*\tools\bin\ST-LINK_gdbserver.exe'
$cubep  = Split-Path (Find-Tool '*cubeprogrammer.win32*\tools\bin\STM32_Programmer_CLI.exe')
$gdb    = Find-Tool '*gnu-tools-for-stm32.14*\tools\bin\arm-none-eabi-gdb.exe'

$logDir = Join-Path $here 'logs'
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir ("jtag_{0}_{1}.log" -f ($Test -replace '\.gdb$',''), (Get-Date -Format 'yyyyMMdd_HHmmss'))

function Invoke-GdbTest([string]$script, [bool]$cleanup = $false) {
    $srvArgs = "-p 61234 -m 0 -g -cp `"$cubep`""
    if ($Interface -eq 'swd') { $srvArgs += ' -d' }   # bez -d jede gdbserver po JTAG
    $srv = Start-Process $server -ArgumentList $srvArgs -PassThru -WindowStyle Hidden
    Start-Sleep -Seconds 2
    if ($srv.HasExited) { Write-Host "gdbserver neodstartoval (ST-LINK obsazeny nebo odpojeny)"; exit 1 }
    $out = Join-Path $logDir 'posledni.tmp'
    $gdbArgs = "-batch -ex `"file '$($elf.Replace('\','/'))'`" -ex `"target extended-remote localhost:61234`" -x $script -ex detach"
    $p = Start-Process $gdb -ArgumentList $gdbArgs -WorkingDirectory $here -PassThru -NoNewWindow `
         -RedirectStandardOutput $out -RedirectStandardError "$out.err"
    $null = $p.Handle
    $done = $p.WaitForExit($TimeoutS * 1000)
    if (-not $done) { Stop-Process -Id $p.Id -Force; Start-Sleep -Milliseconds 500 }
    Get-Content $out | Tee-Object -FilePath $log -Append
    Get-Content "$out.err" | Where-Object { $_ } | Tee-Object -FilePath $log -Append
    Start-Sleep -Seconds 1
    if (-not $srv.HasExited) { Stop-Process -Id $srv.Id -Force }
    if (-not $done -and -not $cleanup) {
        "[LIMIT] $script nedobehl do $TimeoutS s (u hlidace = zadna porucha), uklizim breakpointy" | Tee-Object -FilePath $log -Append
        Start-Sleep -Seconds 1
        Invoke-GdbTest 'uklid_fpb.gdb' $true
    }
}

$map = @{ boot='t1_boot.gdb'; hlidac='t2_hlidac.gdb'; stav='t3_stav.gdb'; hw='t4_hw.gdb'; ulohy='t5_ulohy.gdb'; zastaveni='t6_zastaveni.gdb'; fpb='t7_fpb.gdb' }
if ($Test -eq 'vse') {
    Invoke-GdbTest $map.boot
    Write-Host "... necham bezet $BootWaitS s"; Start-Sleep -Seconds $BootWaitS
    foreach ($k in 'stav','hw','ulohy','fpb') { Invoke-GdbTest $map[$k] }
} elseif ($map.ContainsKey($Test)) { Invoke-GdbTest $map[$Test]
} elseif (Test-Path (Join-Path $here $Test)) { Invoke-GdbTest $Test
} else { Write-Host "Neznamy test: $Test"; exit 1 }
Write-Host "Zaznam: $log"
