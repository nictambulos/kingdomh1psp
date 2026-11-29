# RESTAURAR en otro PC (Windows / PowerShell)

Empieza por **00_EMPIEZA_AQUI.md**; luego **ESTADO_VERIFICADO.md** y **HANDOFF.md**. Este repo solo tiene trabajo propio; todo lo
derivado del juego se regenera en la PC nueva desde tu propio ISO (ver EXCLUIDOS.md).

Usa rutas sin espacios cuando puedas (la ruta `C:\Users\lenovo 100\...` rompió lanzamientos desde cmd/Python).
Aquí se usa `C:\PS2_Workspace` como en la PC original.

## 1. Clonar este repo

```powershell
winget install --id Git.Git -e          # si no tienes Git
git clone <URL-DEL-REPO> C:\PS2_handoff_repo
```

## 2. Obtener el ISO aparte (no está en el repo)

Copia tu ISO `Kingdom Hearts (Japan).iso` (por USB/disco externo), por ejemplo a `C:\KH\king.iso`, y comprueba el tamaño:

```powershell
(Get-Item C:\KH\king.iso).Length      # debe ser 3111092224
```

SHA-256 esperado del programa de arranque dentro del ISO (lo comprueba el conversor): `SLPS_251.05`
= `c896293b800622f552be148d7e41526ab88a7dd5fcf73a5e74b6d7c6f8f9f45c` (3,778,176 bytes).

## 3. Reinstalar PS2RC v0.2.1 + toolchain psp-gcc 15.2.0

Con el kit universal-ps2-recompiler (como en la PC original): descarga `universal-ps2-recompiler-main.zip`,
descomprímelo y sigue `skills/setup-ps2rc/SKILL.md` (`python skills/setup-ps2rc/setup_ps2rc.py ...` con
workspace `C:\PS2_Workspace`, tag `v0.2.1`). Eso crea `C:\PS2_Workspace\PS2RC` (commit `8cd56bb`) y la
toolchain empaquetada en `PS2RC\toolchain` (psp-gcc 15.2.0). Verifica:

```powershell
C:\PS2_Workspace\PS2RC\toolchain\bin\psp-gcc.exe --version   # 15.2.0
```

Alternativa manual: zip `https://github.com/SandstoneDev/PS2RC/archive/refs/tags/v0.2.1.zip`
(sha256 `9f18fab9688fc8892828b57647b6e862c53aa83c08141eed30a1662563fde8ef`) + PSPDEV con psp-gcc 15.2.0.

## 4. Aplicar tus cambios a PS2RC

```powershell
cd C:\PS2_Workspace\PS2RC
git init; git add -A; git commit -m "PS2RC v0.2.1"     # para poder ver git diff después
git apply --whitespace=nowarn C:\PS2_handoff_repo\2_ps2rc_cambios\PS2RC_changes.patch
git status --short                                      # 7 archivos M
```

Antes de convertir, arregla el IndentationError de `ps2rc/pipeline/translate.py` (ver 2_ps2rc_cambios/README.md).

## 5. Restaurar el pack, la configuración y los scripts

```powershell
robocopy C:\PS2_handoff_repo\1_pack\SLPS-25105_v1.01 C:\PS2_Workspace\packs\SLPS-25105_v1.01 /E /XF README_plantilla_PS2RC.md
copy C:\PS2_handoff_repo\7_config_y_metadatos\workspace\local.toml C:\PS2_Workspace\local.toml
robocopy C:\PS2_handoff_repo\3_scripts C:\PS2_Workspace\scripts /E
```

Luego enlaza el pack y copia local.toml a PS2RC (lo hace el kit: `setup_ps2rc.py link`), o a mano:

```powershell
cmd /c mklink /J C:\PS2_Workspace\PS2RC\games\SLPS-25105_v1.01 C:\PS2_Workspace\packs\SLPS-25105_v1.01
copy C:\PS2_Workspace\local.toml C:\PS2_Workspace\PS2RC\local.toml
```

`local.toml` (workspace) contiene solo `[paths] work = "C:/PS2_Workspace/work"` y
`analysis = "C:/PS2_Workspace/work/analysis"`; ajústalo si cambias de ruta.

## 6 y 7. Regenerar el C, el EBOOT, el hardlink disc\KINGDOM.IMG y discmap.txt

Todo esto lo hace `3_scripts\REGENERAR_C_Y_EBOOT.bat` (lee el script: no borra nada):

```bat
C:\PS2_handoff_repo\3_scripts\REGENERAR_C_Y_EBOOT.bat "C:\KH\king.iso" C:\PS2_Workspace
```

- Ejecuta `python -m ps2rc.convert "<ISO>" --pack SLPS-25105_v1.01 --out C:\PS2_Workspace\Output --jobs N --restart`.
  Debe llegar a `[14/14]` y crear `Output\PS2RC_SLPS25105\EBOOT.PBP` (unos 8.9 MB), `discmap.txt` (16 entradas)
  e `iso_meta.bin`, y en `%LOCALAPPDATA%\PS2RC\work`: `trans\main_000..045.c`, `result.json`, `local.toml`
  y `stage_md5.json` (los de la PC original están en `7_config_y_metadatos/conversor_appdata/` para comparar).
- Crea `Output\PS2RC_SLPS25105\disc\KINGDOM.IMG` como hardlink al ISO (`mklink /H`, misma unidad NTFS).
- Avisa si `discmap.txt` no tiene la entrada RAW de KINGDOM.IMG que usa el cambio de `hle_disc.c`.
- Copia el EBOOT a `C:\PS2_Workspace\test\` (ruta sin espacios para PPSSPP).

Comprobación manual del hardlink: `(Get-Item C:\PS2_Workspace\Output\PS2RC_SLPS25105\disc\KINGDOM.IMG).Length` → 3111092224.

## 8. Probar

PPSSPP v1.20.4 (`PPSSPPWindows64.exe`), cargando `Output\PS2RC_SLPS25105\EBOOT.PBP` (o una copia en
`C:\PS2_Workspace\test`). Cierra PPSSPP antes de copiar un EBOOT nuevo. Los logs de referencia están en
`6_logs/ppsspp/` (el A es el del bloqueo).
