# 8 · Versiones alternativas o intermedias (no son las actuales)

Se guardan con otro nombre o carpeta para no mezclarlas con lo actual. Sirven para ver la evolución o para volver atrás.

| Ruta | Original en la PC | Para qué sirve |
|---|---|---|
| `pack_version_anterior_sin_textpatch/pack.toml` (+ `hooks.def` vacío) | `packs\SLPS-25105_v1.01\SLPS-25105_v1.01\` (carpeta anidada por error) y `work\backup_20261125_231006\SLPS-25105_v1.01_pack.toml` (idénticos, 25/11 18:36) | pack.toml antes de añadir `textpatch = "textpatch.tsv"`. Es la única diferencia con `1_pack`. La carpeta anidada **sobra**: PS2RC no la lee |
| `snapshot_PS2_handoff/local.toml`, `result.json` | `C:\PS2_handoff\work_snapshot\` (26/11 00:56) | Instantánea manual de la conversión de las 00:57. Idéntica a `7_config_y_metadatos/conversor_appdata/` |

Intermedios guardados en otra parte, para no duplicarlos:
- `hle_mmio.c` y `hle_splash.c` compilados en el último EBOOT → `2_ps2rc_cambios/compilado_en_ultimo_eboot/`.
- `work\backup_20261125_231006\psp_hle_splash.c` = ese mismo `hle_splash.c` intermedio.
- `work\backup_20261125_231006\core_hle_disc.c`, `core_hle_mmio.c`, `core_hle_sched.c` = originales de PS2RC v0.2.1 (están en el zip).
- `work\backup_20261125_231006\src_pack_main.c` = `1_pack/…/src/pack_main.c` (idéntico).
- `C:\PS2_handoff\PS2_Workspace\` = copia anterior de todo el workspace, sin `HANDOFF.md` ni ISO. Lo propio ya está en este repo.
