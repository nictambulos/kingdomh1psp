# EXCLUIDOS

Todo lo que NO está en este repositorio y cómo recuperarlo. Regla: nada derivado del juego (ISO, archivos del disco, C generado, objetos, ELF/EBOOT, tablas sacadas del disco) ni la toolchain empaquetada, ni credenciales (auth.json).

| Ruta | Bytes | Motivo | Cómo recuperarlo |
|---|---:|---|---|
| `C:\KH\king.iso` | 3,111,092,224 | EXCLUIR: ISO del juego | Llevarlo aparte (3,111,092,224 bytes) |
| `C:\PS2_handoff\PS2_Workspace\ — 904 archivos` | 119,856,861 | EXCLUIR: copia anterior del workspace (mismos tamaños; sin HANDOFF.md ni ISO) | Duplicado: lo propio ya viene de C:\PS2_Workspace |
| `C:\PS2_handoff\work_snapshot\EBOOT.PBP` | 8,918,632 | EXCLUIR: EBOOT generado | REGENERAR_C_Y_EBOOT.bat |
| `C:\PS2_RC\universal-ps2-recompiler-main\ — 94 archivos` | — | EXCLUIR: kit universal-ps2-recompiler (terceros, sin cambios) | Descargar de nuevo universal-ps2-recompiler-main.zip |
| `C:\PS2_Recompiler_Workspace\universal-ps2-recompiler-main(.zip)` | 181,621 | EXCLUIR: mismo kit (duplicado) | ídem |
| `C:\PS2_Workspace\.ps2rc-files.sha256` | 43,744 | EXCLUIR: hashes de los archivos de PS2RC (setup) | setup_ps2rc.py lo regenera |
| `C:\PS2_Workspace\convert.pid` | 14 | EXCLUIR: PID temporal | - |
| `C:\PS2_Workspace\diag.log` | 10,380 | EXCLUIR: diagnóstico que incluye ~100 líneas del C generado | No hace falta; su resumen está en HANDOFF.md |
| `C:\PS2_Workspace\disc\ (archivos extraídos del disco: ELF SLPS_251.05, IRX, KINGDOM.IDX...) — 16 archivos` | 4,437,331 | EXCLUIR: archivos del juego | Se extraen del ISO al convertir |
| `C:\PS2_Workspace\downloads\PS2RC-v0.2.1-source.zip` | 2,510,325 | EXCLUIR: release oficial de PS2RC | https://github.com/SandstoneDev/PS2RC/archive/refs/tags/v0.2.1.zip |
| `C:\PS2_Workspace\excerpt_patched.txt` | 5,737 | EXCLUIR: extracto del C generado | Regenerar con ps2rc.convert |
| `C:\PS2_Workspace\Nueva carpeta\, refdocs\, PSP\disc\` | — | EXCLUIR: carpetas vacías | - |
| `C:\PS2_Workspace\Output\main_042.patched.c` | 165,045 | EXCLUIR: C generado por PS2RC (derivado del juego) | Regenerar con ps2rc.convert desde el ISO |
| `C:\PS2_Workspace\Output\PS2RC_SLPS25105\ (carpeta PSP generada: EBOOT, ELF, iso_meta, discmap...) — 13 archivos` | 13,365,387 | EXCLUIR: salida generada desde el juego | ps2rc.convert --out C:\PS2_Workspace\Output |
| `C:\PS2_Workspace\Output\PS2RC_SLPS25105\disc\KINGDOM.IMG` | 3,111,092,224 | EXCLUIR: hardlink al ISO del juego (3.1 GB) | mklink /H ...\disc\KINGDOM.IMG <ISO> (ver RESTAURAR.md) |
| `C:\PS2_Workspace\packs\SLPM-65001_v1.00\ (pack de ejemplo creado por el kit) — 7 archivos` | 14,330 | EXCLUIR: pack plantilla de otro juego, no es tu trabajo | setup_ps2rc.py new-pack lo recrea |
| `C:\PS2_Workspace\packs\SLPM-65001_v1.00\iso\disc.iso` | 3,111,092,224 | EXCLUIR: ISO del juego (hardlink/copia, 3.1 GB) | Es el ISO del juego: copiarlo aparte |
| `C:\PS2_Workspace\packs\SLPS-25105_v1.01\stage_files.txt` | 1,071 | EXCLUIR: lista generada desde KINGDOM.IDX del juego (gen_stage.py) | python scripts/gen_stage.py (lee work\SLPS-25105\KINGDOM.IDX) |
| `C:\PS2_Workspace\packs\SLPS-25105_v1.01\SYSTEM.CNF` | 54 | EXCLUIR: archivo copiado del disco del juego | Se lee del ISO; su contenido está resumido en pack.toml [verify] |
| `C:\PS2_Workspace\ppsspp.pid` | 6 | EXCLUIR: PID temporal | - |
| `C:\PS2_Workspace\PS2RC\ (motor PS2RC v0.2.1 sin cambios) — 446 archivos` | 7,784,956 | EXCLUIR: código upstream sin modificar | Descargar PS2RC v0.2.1 (commit 8cd56bb) y aplicar PS2RC_changes.patch |
| `C:\PS2_Workspace\PS2RC\games (enlace a packs\)` | — | EXCLUIR: junction creada por el kit | setup_ps2rc.py link o REGENERAR_C_Y_EBOOT.bat |
| `C:\PS2_Workspace\PS2RC\local.toml` | 533 | EXCLUIR: copia automática de local.toml (rutas de esta PC) | setup_ps2rc.py link la recrea desde el local.toml del workspace (incluido en config/) |
| `C:\PS2_Workspace\PS2RC\toolchain\ (toolchain psp-gcc 15.2.0 empaquetada) — 467 archivos` | 66,160,519 | EXCLUIR: toolchain de terceros | Reinstalar: viene dentro de PS2RC (setup_ps2rc.py / release v0.2.1) o PSPDEV con psp-gcc 15.2.0 |
| `C:\PS2_Workspace\PSP\ (copia de la carpeta PSP generada) — 7 archivos` | 13,283,929 | EXCLUIR: salida generada (EBOOT, ELF, discmap...) | Copiar de nuevo desde Output tras convertir |
| `C:\PS2_Workspace\stage_entries.toml` | 5,381 | EXCLUIR: offsets/tamaños sacados del índice del juego | Regenerar desde KINGDOM.IDX como hizo gen_stage.py |
| `C:\PS2_Workspace\test\ (EBOOT de prueba) — 3 archivos` | 17,837,267 | EXCLUIR: EBOOT generado + contador | Copiar EBOOT nuevo tras convertir |
| `C:\PS2_Workspace\work\backup_20261125_231006\core_hle_disc.c` | 11,748 | EXCLUIR: copia idéntica (mismo tamaño) al original de PS2RC v0.2.1 | Está en PS2RC v0.2.1 |
| `C:\PS2_Workspace\work\backup_20261125_231006\core_hle_mmio.c` | 25,511 | EXCLUIR: copia idéntica (mismo tamaño) al original de PS2RC v0.2.1 | Está en PS2RC v0.2.1 |
| `C:\PS2_Workspace\work\backup_20261125_231006\core_hle_sched.c` | 28,693 | EXCLUIR: copia idéntica (mismo tamaño) al original de PS2RC v0.2.1 | Está en PS2RC v0.2.1 |
| `C:\PS2_Workspace\work\SLPS-25105\ (archivos extraídos del disco + census) — 19 archivos` | 4,690,562 | EXCLUIR: archivos del juego | ps2rc.convert los extrae de nuevo |
| `C:\Users\lenovo 100\.config\opencode\node_modules\` | 31,000,000 | EXCLUIR: dependencias npm | npm install |
| `C:\Users\lenovo 100\.local\share\opencode\auth.json` | 212 | EXCLUIR: CREDENCIALES de OpenCode | No se copia nunca: vuelve a hacer opencode auth login |
| `C:\Users\lenovo 100\.local\share\opencode\log\opencode.log, tool-output\ (13 archivos)` | 6,914,854 | EXCLUIR: log de la app (todos los proyectos) y salidas completas de herramientas (con C generado) | Lo útil está en las sesiones exportadas |
| `C:\Users\lenovo 100\AppData\Local\PS2RC\work\build\gen\main_*.c, main.h, main_tab.c — 49 archivos` | 20,000,000 | EXCLUIR: C generado (con el bypass aplicado por build.py) | REGENERAR_C_Y_EBOOT.bat |
| `C:\Users\lenovo 100\AppData\Local\PS2RC\work\build\hle\ (resto: copias de PS2RC original/actual)` | — | EXCLUIR: copias de fuentes HLE de PS2RC (iguales a v0.2.1 o a 2_ps2rc_cambios/actual) | Duplicados |
| `C:\Users\lenovo 100\AppData\Local\PS2RC\work\build\obj\, prx\*.o, *.elf, ps2rc.elf, ps2rc_strip.elf, ps2rc.map, EBOOT.PBP, disc\SLPS_251.05, iso_meta.bin` | 45,000,000 | EXCLUIR: objetos, ELF/EBOOT, mapa de símbolos del juego, ELF del disco | REGENERAR_C_Y_EBOOT.bat |
| `C:\Users\lenovo 100\AppData\Local\PS2RC\work\trans\main_000..045.c, main.h, main_tab.c — 49 archivos` | 19,900,000 | EXCLUIR: C GENERADO por PS2RC desde el juego | REGENERAR_C_Y_EBOOT.bat (lo pediste: no subir el C) |
| `C:\Users\lenovo 100\AppData\Local\PS2RC\xmb\xmb_cache\icon0-*.png` | 435 | EXCLUIR: icono en caché de la GUI | Se regenera |
| `C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso` | 3,111,092,224 | EXCLUIR: ISO del juego (el que usaba build_kh.bat) | Llevarlo aparte |
| `C:\Users\lenovo 100\Downloads\PPSSPP\, PPSSPP_x64.zip` | 20,390,334 | EXCLUIR: emulador PPSSPP v1.20.4 | Descargar PPSSPP v1.20.4 de ppsspp.org |
| `C:\Users\lenovo 100\Downloads\PS2_Recompiler_Workspace\KH1_Project\iso\Kingdom Hearts (Japan).iso` | 3,111,092,224 | EXCLUIR: ISO del juego (otra copia) | Llevarlo aparte |
| `C:\Users\lenovo 100\Downloads\PS2_Recompiler_Workspace\universal-ps2-recompiler-main\` | — | EXCLUIR: kit (duplicado) | Descargar de nuevo |
| `C:\Users\lenovo 100\Downloads\PS2RC_Converter_0.1.1_sources(.zip), PS2RC_Converter_0.1.1_win64.zip, PS2RC-main.zip, universal-ps2-recompiler-main.zip` | 355,950,508 | EXCLUIR: descargas oficiales de PS2RC y del kit (versiones antiguas) | Descargar de nuevo si hace falta |
| `C:\Users\lenovo 100\Downloads\PS2RC_SLES52541\ (otro juego, GTA SA)` | 6,000,000,000 | EXCLUIR: salida generada de otro juego | No es de este proyecto |
| `C:\Users\lenovo 100\Downloads\PS2RC_SLPS25105\ — 11 archivos` | 4,814,097 | EXCLUIR: carpeta PSP generada (antigua, EBOOT de 445 KB) | REGENERAR_C_Y_EBOOT.bat |
| `Sesiones OpenCode 1–14 (17–20/11: OMORI, Narcissu, PSP, CV)` | — | EXCLUIR: otros proyectos; una contiene datos personales | Siguen en opencode.db de la PC original |
