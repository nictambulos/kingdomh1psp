# probar_eboot.ps1 - abre el EBOOT en PPSSPP, espera, cierra PPSSPP y muestra el resumen del session.log
# (eventos, alto final, bucles calientes).
# No pulsa teclas ni captura la pantalla: compila con NOSPLASH=1 (REGENERAR_C_Y_EBOOT.bat) para que el splash
# de PS2RC no espere un boton. Asi no interfiere con lo que el usuario tenga abierto.
# Uso: powershell -File probar_eboot.ps1 [-Segundos 40] [-MaxSeconds N]  (N: limite de la ejecucion en ps2rc.cfg,
# solo durante la prueba; el archivo se restaura al terminar)
# -Autopad "1300 2000 6;1360 0008 6": pulsaciones guionizadas (VBlank, botones PS2 en hex, duracion) escritas en
# autopad.txt junto al EBOOT solo durante la prueba (el pack las lee; ver pack_main.c autopad_buttons).
param([int]$Segundos = 40, [int]$MaxSeconds = 0, [string]$Dir = "C:\PS2_Workspace\Output\PS2RC_SLPS25105",
      [string]$Autopad = "", [string]$StopOn = "")
$exe = "C:\Users\lenovo 100\Downloads\PPSSPP\PPSSPPWindows64.exe"
$dir = $Dir
# no se cierra ningun PPSSPP abierto (el usuario puede estar jugando): solo el que abre esta prueba
$cfg = "$dir\ps2rc.cfg"
$cfgOrig = Get-Content -Raw $cfg -ea 0
if ($MaxSeconds -gt 0) { Add-Content -Encoding ascii $cfg "max_seconds=$MaxSeconds" }   # se restaura al final
$auto = "$dir\autopad.txt"
# borra autopad.txt aunque PPSSPP aun lo tenga abierto un momento (reintentos) y avisa si queda
function Remove-Autopad {
    for ($k = 0; $k -lt 20 -and (Test-Path -LiteralPath $auto); $k++) {
        try { Remove-Item -LiteralPath $auto -Force -ErrorAction Stop } catch { Start-Sleep -Milliseconds 250 }
    }
    if (Test-Path -LiteralPath $auto) { Write-Warning "no se pudo borrar $auto" }
}
Remove-Autopad                                           # un autopad.txt residual de una prueba anterior
$p = $null
$tStart = Get-Date
try {
    if ($Autopad) { Set-Content -Encoding ascii -LiteralPath $auto -Value (($Autopad -split ';') -join "`n") }
    $p = Start-Process $exe -ArgumentList "`"$dir\EBOOT.PBP`"" -PassThru -WindowStyle Minimized
    # espera hasta: PPSSPP termina, el log muestra -StopOn o "result=" (el juego acabo), el contador de frames no
    # avanza en 180 s (log a rafagas con log_sync=0), o se agota -Segundos. Asi la prueba dura lo que dura lo que se mide, no un tiempo fijo.
    $log = Join-Path $dir "session.log"; $lastFrame = -1; $lastMove = Get-Date; $deadline = (Get-Date).AddSeconds($Segundos + 8)
    while (-not $p.HasExited -and (Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 5
        if (-not (Test-Path $log) -or (Get-Item $log).LastWriteTime -lt $tStart) { continue }
        $tail = Get-Content $log -Tail 60 -ErrorAction SilentlyContinue
        if (($StopOn -and ($tail -match [regex]::Escape($StopOn))) -or ($tail -match '^result=')) { "fin: marca encontrada"; break }
        $m = ($tail | Select-String 'progress: .* frame (\d+),' | Select-Object -Last 1)
        if ($m) { $f = [int]$m.Matches[0].Groups[1].Value; if ($f -ne $lastFrame) { $lastFrame = $f; $lastMove = Get-Date } }
        if ($lastFrame -ge 0 -and ((Get-Date) - $lastMove).TotalSeconds -gt 180) { "fin: el juego no avanza (frame $lastFrame)"; break }
    }
} finally {
    # tambien con Ctrl+C o un error: cierra solo el PPSSPP de esta prueba, restaura ps2rc.cfg y borra autopad.txt
    if ($p -and -not $p.HasExited) { Stop-Process $p -Force -ea 0; $null = $p.WaitForExit(5000) }
    if ($null -ne $cfgOrig) { Set-Content -Encoding ascii -NoNewline -LiteralPath $cfg -Value $cfgOrig }   # ps2rc.cfg como estaba (para jugar)
    Remove-Autopad                                                                                   # sin pulsaciones para jugar
}
Start-Sleep 1
# un log fresco: si PPSSPP no llego a arrancar el juego, session.log es el de la prueba anterior (avisar, no leerlo
# como si fuera nuevo). El "real" del log es el reloj EMULADO de la PSP: con PPSSPP por debajo del 100 % de velocidad
# la ultima linea "progress: real N s" queda por debajo de -Segundos aunque el juego corriera hasta el final.
$logItem = Get-Item "$dir\session.log" -ea 0
if (-not $logItem -or $logItem.LastWriteTime -lt $tStart) {
    Write-Warning "session.log NO es de esta prueba (ultima escritura $($logItem.LastWriteTime), prueba iniciada $tStart): PPSSPP no arranco el juego"
    exit 2
}
"prueba: $([int]((Get-Date) - $tStart).TotalSeconds) s de reloj; session.log escrito por ultima vez $($logItem.LastWriteTime)"
$log = Get-Content "$dir\session.log"
$skip = '^(progress|frame |clock watch|exit |ctx:|slow |host |memory|io:|log:|files:|native|indirect|wait-loop|main-loop|DMA|stats|fcr|  thread|  sema|  INTC|    intc|  vtime|  \[thr|IOP module load|sceSifBindRpc|DBC_HLE: fno)'
$i0 = ($log | Select-String -Pattern 'StartThread\(3' | Select-Object -First 1).LineNumber
if (-not $i0) { $i0 = 1 }
($log | Select-String 'splash:' | Select-Object -First 2 | ForEach-Object Line)
$log[($i0)..($log.Count - 1)] | Where-Object { $_ -notmatch $skip } | Select-Object -First 45 | ForEach-Object { $_.Substring(0, [Math]::Min(190, $_.Length)) }
"--- hot loops:"
$log | Select-String 'hot loops' | Select-Object -Last 2 | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
