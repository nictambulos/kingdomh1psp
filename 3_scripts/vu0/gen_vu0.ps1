# gen_vu0.ps1 - traduce a C los microprogramas VU0 de Kingdom Hearts (SLPS-25105) con ps2rc.vu.micro_gen.
# El C resultante deriva del juego: se genera en la copia de compilacion del pack (nunca en el repo).
# Uso: powershell -File gen_vu0.ps1 [-Ws C:\PS2_Workspace]
#   Programa 1: cadena VIF0 0x274c50 (904 bytes, se sube al empezar NEW GAME), entrada 0x0 (fn_163d5c: rotacion -> matriz)
param([string]$Ws = "C:\PS2_Workspace")
$ps2rc = Join-Path $Ws "PS2RC"
$elf = Join-Path $Ws "disc\SLPS_251.05"
$out = Join-Path $Ws "packs\SLPS-25105_v1.01\SLPS-25105_v1.01\src\gen_kh_vu0.c"
if (-not (Test-Path $elf)) { Write-Error "no encuentro el ELF del juego: $elf"; exit 1 }
Push-Location $ps2rc
try {
    python -m ps2rc.vu.micro_gen --elf $elf --chain 0x274c50 --entries 0x0 --sym kh_vu0 -o $out
    if ($LASTEXITCODE -ne 0) { Write-Error "micro_gen fallo"; exit 1 }
} finally { Pop-Location }
Get-Item $out | Select-Object FullName, Length, LastWriteTime
