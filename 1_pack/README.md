# 1 · Pack del juego (versión ACTUAL, la que usa el build)

Copia de `C:\PS2_Workspace\packs\SLPS-25105_v1.01\` (enlazado en `PS2RC\games\SLPS-25105_v1.01`).
Un "pack" de PS2RC describe un juego: cómo reconocerlo, dónde está su código y qué módulos C propios añade.
No contiene datos del juego.

| Archivo | Qué es | Estado |
|---|---|---|
| `pack.toml` | Identidad (serial, versión, sha256 del ELF), mapa de memoria, rutas de build. `[build] textpatch = "textpatch.tsv"` y `sources = ["src"]` | actual (23:18 del 25/11) |
| `hooks.def` | Lista de hooks HLE. **Vacía** (0 bytes): todavía no se engancha ninguna función | actual |
| `textpatch.tsv` | Parches de texto sobre el C generado. Una sola regla vacía para `fn_002567f8` con el comentario "Bypass disabled: H-SREG fix" | actual (15:23 del 26/11) |
| `src/hle_gs.c` | Backend GS propio: `hle_gs_gif_feed` pinta una barra verde según los paquetes GIF; `hle_gs_frame` alterna un cuadrado verde/azul de 16×16 en VRAM 0x88000 | se ve en PPSSPP durante el splash |
| `src/pack_main.c` | Plantilla de PS2RC + `hle_rpc_register(0x2000, hle_ok)` en `hle_pack_iop_init` (intento de servidor RPC; el comentario de la dirección "+48" no está verificado) | actual |
| `README_plantilla_PS2RC.md` | README de la plantilla de pack que trae PS2RC (renombrado para no confundirlo con este) | sin cambios |

Versiones anteriores del pack: `../8_alternativas_e_intermedios/pack_version_anterior_sin_textpatch/`.

Fuera del repo (derivados del juego, se regeneran): `SYSTEM.CNF` (copiado del disco; su contenido ya está en
`[verify]`), `stage_files.txt` y `stage_entries.toml` (tabla sacada de KINGDOM.IDX con `3_scripts/analisis/gen_stage.py`).
