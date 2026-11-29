# crear_acceso_directo.ps1 - deja en el Escritorio "Kingdom Hearts PSP (PPSSPP).lnk", que abre PPSSPP cargando el
# EBOOT.PBP compilado (C:\PS2_Workspace\Output\PS2RC_SLPS25105). Cada build nueva se usa sin rehacer el acceso.
# Uso: powershell -File crear_acceso_directo.ps1 [-Ppsspp ruta\PPSSPPWindows64.exe] [-Eboot ruta\EBOOT.PBP]
# Nota: las pruebas automaticas escriben max_seconds / verbose en ps2rc.cfg junto al EBOOT; para jugar, ese archivo
# debe quedar solo con lo que escribe el conversor (movies=0, audio=0).
param(
    [string]$Ppsspp = "C:\Users\lenovo 100\Downloads\PPSSPP\PPSSPPWindows64.exe",
    [string]$Eboot = "C:\PS2_Workspace\Output\PS2RC_SLPS25105\EBOOT.PBP"
)
$desk = [Environment]::GetFolderPath('Desktop')
$lnk = Join-Path $desk "Kingdom Hearts PSP (PPSSPP).lnk"
$ws = New-Object -ComObject WScript.Shell
$s = $ws.CreateShortcut($lnk)
$s.TargetPath = $Ppsspp
$s.Arguments = '"' + $Eboot + '"'
$s.WorkingDirectory = Split-Path $Ppsspp
$s.IconLocation = "$Ppsspp,0"
$s.Description = "Port PS2RC de Kingdom Hearts (SLPS-25105) en PPSSPP"
$s.Save()
"Creado: $lnk"
"  PPSSPP: $Ppsspp  (existe: $(Test-Path $Ppsspp))"
"  EBOOT:  $Eboot  (existe: $(Test-Path $Eboot))"
