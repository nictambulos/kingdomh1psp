# PS2RC_UPSTREAM

## Estado del repo PS2RC en la PC original

`C:\PS2_Workspace\PS2RC` **no tiene carpeta `.git`**: se instaló desde el zip oficial con `setup_ps2rc.py`
(ver `config/ps2rc-workspace.json`). Por eso `git remote -v`, `git rev-parse HEAD`, `git branch` y
`git status --short` no se pueden ejecutar allí. Sus equivalentes:

| Comando pedido | Equivalente |
|---|---|
| `git remote -v` | origen: `https://github.com/SandstoneDev/PS2RC` (zip `archive/refs/tags/v0.2.1.zip`) |
| `git rev-parse HEAD` | `8cd56bb6feee32f963d6e430ff0eda85565d1005` (tag `v0.2.1`, según ps2rc-workspace.json) |
| `git branch` | ninguna (instalación desde zip, tag fijo `v0.2.1`) |
| zip sha256 | `9f18fab9688fc8892828b57647b6e862c53aa83c08141eed30a1662563fde8ef` |
| `git status --short` | ver abajo (calculado comparando la carpeta con el zip original `downloads\PS2RC-v0.2.1-source.zip`) |

```
 M hle/core/hle_disc.c
 M hle/core/hle_mmio.c
 M hle/core/hle_syscall.c
 M hle/psp/hle_psp.c
 M hle/psp/hle_splash.c
 M ps2rc/convert/build.py
 M ps2rc/pipeline/translate.py
?? local.toml            (copia automática del local.toml del workspace; no se sube)
?? toolchain/            (toolchain psp-gcc 15.2.0 empaquetada; no se sube)
```

El zip tiene 466 archivos; aparte de esos 7, los 366 que están fuera de `games/` tienen el mismo tamaño y la
fecha de extracción (2026-11-25 15:50). `games` es ahora un enlace (junction) a `C:\PS2_Workspace\packs`
(los 93 archivos de ejemplo de `games/` del zip no se revisaron por ese motivo). El parche se comprobó con
`git apply --check` sobre el zip v0.2.1 limpio: aplica sin errores. Se confirmó el IndentationError de
translate.py con `ast.parse`.

## PS2RC_changes.patch

Equivalente a `git diff HEAD` de esos 7 archivos contra v0.2.1 (7 archivos, +174/-25). Solo código del
motor (HLE y pipeline), sin material del juego. Aplicar en un PS2RC v0.2.1 limpio:

```
cd C:\PS2_Workspace\PS2RC
git apply --whitespace=nowarn C:\PS2_handoff_repo\2_ps2rc_cambios\PS2RC_changes.patch
```

## Avisos sobre lo que contiene el parche (comprobado leyéndolo)

- `ps2rc/pipeline/translate.py`: el `for fn in files:` quedó comentado pero su cuerpo sigue indentado:
  **IndentationError** al importar translate.py. Hay que arreglarlo (quitar el bloque o descomentar el `for`).
- `ps2rc/convert/build.py`: el comentario dice "Bypass replacement disabled", pero el código **sigue
  reemplazando** `if (t_) goto L_00256950;` por `if (1) goto L_00256980;` en el C generado.
- `hle/core/hle_syscall.c`: `case 122` (sceSifGetSreg) devuelve 1 para sreg 0 (fix H-SREG) y registra
  `SIF_HLE: sreg0 set`.
- `hle/core/hle_mmio.c`: alimenta el DMA GIF (canal 2) a `hle_gs_gif_feed` del pack y fija bits en los
  registros SIF.
- `hle/psp/hle_splash.c`: log `TRACE: BUILD_ID=` y patrón de prueba visual tras el splash.
- `hle/psp/hle_psp.c`: busca el segmento PT_LOAD en vez de usar el program header 0.
- `hle/core/hle_disc.c`: entrada RAW `KINGDOM.IMG` (lsn 0) para servir sectores fuera del árbol ISO9660.

## Archivos sin seguimiento que son tuyos (fuera de PS2RC)

Todo está en las carpetas `1_`…`9_` de este repo (ver README.md). Dentro de PS2RC no hay archivos
nuevos tuyos.
