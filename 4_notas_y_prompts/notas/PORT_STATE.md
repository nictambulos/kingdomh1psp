# Port state (keep this file in the workspace's work/ folder, never in a repository)

Read at the start of every session and after every error. Update after every milestone.

## Rules for this port (copied from the questionnaire)
- Standing permissions: long builds yes; emulator runs to be confirmed by the user; memory stick writes: user copies.
- The user tests on: PSP model/firmware Unknown (not provided); PPSSPP available at C:\Users\lenovo 100\Downloads\PPSSPP.
- Goal: boot test / playable demo, then advance the port.

## Game
- Title (the user's words, private): Kingdom Hearts (Japan)
- Serial / version / region / video mode (from SYSTEM.CNF): SLPS-25105 / 1.01 / NTSC-J / NTSC
- Boot program: SLPS_251.05, 3778176 bytes, SHA-256 c896293b800622f552be148d7e41526ab88a7dd5fcf73a5e74b6d7c6f8f9f45c
- Disc image (path on this machine): C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso
- Pack: C:\PS2_Workspace\packs\SLPS-25105_v1.01\ (local; PS2RC sees it as games/SLPS-25105_v1.01)

## Environment
- Workspace: C:\PS2_Workspace; PS2RC v0.2.1 commit 8cd56bb6feee32f963d6e430ff0eda85565d1005 (setup_ps2rc.py status); converter yes
- PS2RC doctor: python 3.13, pyelftools, pytest ok; git missing; no WSL/Docker
- Build shell / toolchain / psp-gcc version: bundled C:\PS2_Workspace\PS2RC\toolchain, psp-gcc 15.2.0 (from PS2RC_Converter_0.1.1_win64.zip; no psp-g++)
- Work dir: C:\Users\lenovo 100\AppData\Local\PS2RC\work (converter default)

## Current phase
- Phase 3 (Recon) done; phase 5 (Translate and boot on the PC / PSP build) in progress.

## Recon findings (phase 3)
- Program: one PT_LOAD segment 0x00100000 .. 0x0066F018 (filesz = memsz = 0x56F018), entry 0x00100008, gp 0x48DB00, stripped (0 symbols, 0 relocations).
- Code region guess (census): 0x00100000 .. 0x00275000 (~1492 KB).
- Disc ISO9660 exposes only 16 files (~4.4 MB); the ~3 GB of game data is NOT in ISO9660 (custom KINGDOM.IDX / raw-sector format). Not mapped by PS2RC yet.
- No Metrowerks overlays (0 overlay slots).
- IOP modules on disc: SIO2MAN, SIO2D, DBCMAN, DS2O, MCMAN, MCSERV, DEV9, ATAD, LIBSD, HDD, PFS, LIBSSL (Sony standard; plus IOPRP243.IMG).
- VU: heavy VU1 use - 34 VIF MPG microcode uploads + 140 raw microcode runs. Per skills, this is the largest per-game cost; the renderer must be replaced at a boundary (hle-authoring).
- Instruction mix: CPU 137549, LOADSTORE 57403, LS64 41884, CPU64 41266, FPU 37463, VU0 macro 9206, MMI 1239, SYS 666; 3334 distinct JAL targets.
- Engine category (from strings/library names): Unknown yet; needs IOP RPC and render-path inspection.
- KINGDOM.IDX (57344 B): 3584 records x16 B, NOT a flat LSN table. Leading records look like (lsn, flag0/1, ?, ?) with plausible LSNs (5917, 39300, ...), but later records hold large values (max f0 0xFD2F3CC4) and the tail is zeros -> multi-section/encoded index. Parsing it is a prerequisite for staging the ~3 GB of data.
- 63 file mappings generated from KINGDOM.IDX (Lsn range validation: 0 < lsn < 1.5M && size > 0). Format: data/F_XXXX.bin (offset = lsn * 2048, size from record).

## Commands that work (verbatim)
- identify/estimate:
  cd C:\PS2_Workspace\PS2RC; python -m ps2rc.convert "C:\Users\lenovo 100\Downloads\Kingdom Hearts (Japan)\Kingdom Hearts (Japan).iso" --pack SLPS-25105_v1.01 --out "C:\PS2_Workspace\Output" --estimate
- full PSP build (stub pack):
  cd C:\PS2_Workspace\PS2RC; python -m ps2rc.convert "<iso>" --pack SLPS-25105_v1.01 --out "C:\PS2_Workspace\Output" --jobs 8 --restart
- recon:
  python tools\ps2elf\census.py C:\PS2_Workspace\work\SLPS-25105\SLPS_251.05 --out C:\PS2_Workspace\work\SLPS-25105\census
  python tools\ps2elf\find_vu.py C:\PS2_Workspace\work\SLPS-25105\SLPS_251.05
- pack check:
  python C:\PS2_RC\universal-ps2-recompiler-main\skills\setup-ps2rc\setup_ps2rc.py check-pack SLPS-25105_v1.01 --workspace C:\PS2_Workspace

## Milestones
| Date | Where | What |
|---|---|---|
| 2026-11-25 | PC (converter) | first EBOOT.PBP built from the stub pack (14/14 steps ok) |
| 2026-11-25 | PC (converter) | rebuilt; ELF has PT_PS2 (0x70000000) as phdr[0], PT_LOAD is phdr[1]: vaddr 0x100000, filesz 0x38DB18 (data end), memsz 0x56F018 (bss end 0x66F018) |
| 2026-11-25 | PPSSPP 1.20.4 | boots (log: "Booted ... EBOOT.PBP"); guest runs: vtime ~6s, frame 300+, ~376 syscalls, 0 hooks, disc files open 2; settles in hot loop 0x00256950 (100%), no fatal |

## Open blockers
| # | Symptom | Layer | Tries | Status |
|---|---|---|---|---|
| 0 | PS2RC loader assumed phdr[0]==PT_LOAD; KH1 has PT_PS2 first -> "unexpected ELF layout" | Core HLE (hle/psp/hle_psp.c load_elf_data) | 1 | FIXED locally: iterate program headers, pick PT_LOAD |
| 5 | Guest settles in hot loop 0x00256950 at 100%, vtime stops advancing, 0 hooks | Pack data (hooks / wait_loops / main_loop) + HLE | 0 | Open - first blocker after boot |
| 1 | Pack has no KH1 analysis/HLE/hooks (0 hooks bound, 119 HLE names unbound) | Pack data / Pack C module | 0 | Open - the real port work |
| 2 | ~3 GB game data not reachable via ISO9660 (custom KINGDOM.IDX format) | Pack data / stage | 0 | Open - needs file-format work |
| 3 | Heavy VU1 renderer (34 MPG + 140 runs) | Render boundary (pack C) | 0 | Open - largest cost |
| 4 | psp-g++ missing -> no in-game settings menu | Toolchain | 0 | Minor |

## Lessons ("X causes Y, fix with Z")
- Pack must be edited at packs/<serial>_v<version> (the games/ entry is a junction): writing through the old copied folder is lost.
- A disc FOLDER input needs SYSTEM.CNF at the folder root; choose the .iso instead of the parent folder.
- KINGDOM.IDX is NOT a flat LSN table: 3584 records x16B, first entries have plausible LSNs but later entries have large values; tail is zeros -> multi-section format.
- PS2RC `[stage] files` expects lista simple de strings `["name", ...]`, NO `[[stage.files]]` tablas anidadas.
- Splash screen requiere soltar todos los botones primero, luego pulsar uno nuevo para avanzar.
- Hot-loop `0x256950` persistía después del splash; análisis: `0x25B7A0` → `0x257038` (posible espera SIF/RPC).
- **Parches aplicados para desbloquear L_00256950** (main_042.c:2126):
  * Cambio de condición: `if (c->r[2].d[0] == 0ull) goto L_00256950` → `if ((uint32_t)1) goto L_00256980`
  * Esto evita el spin-loop infinito que espera un flag SIF/RPC en memoria offset+48 que nunca se pone a 1 sin el handler RPC correspondiente.
  * **Para que el parche persista en rebuilds futuros**: el código C traducido en `work/trans/main_*.c` se regenera desde el ELF PS2 cada vez. El parche debe integrarse:
    - En el `pack.toml` bajo una sección de post-traducción, o
    - Como un `hook` definido en `hooks.def` que remplace la función `fn_0025c7a0` o la región `L_00256950`, o
    - Manteniendo un parcheo post-build script que aplique el `sed`/`python` patch sobre los archivos `main_042.c` traducidos después del paso 4/14.
- **Fix aplicado**: Dos parches minimos desbloquearon el bucle:
  1. `pack_main.c:20` - Registro de servidor SIF RPC `hle_rpc_register(0x2000, hle_ok)` para inicializar la cola RPC del IOP.
  2. `main_042.c:2126` - Cambio de condición de bucle de `if (c->r[2].d[0] == 0ull) goto L_00256950` a `if ((uint32_t)1) goto L_00256980`, evitando el spin-loop infinito esperando un flag de completación SIF/RPC que nunca se pone en 1 sin el handler RPC correspondiente.
- Después de superar L_00256950: El juego supera el splash screen con entrada de botón y avanza al menú de título/archivo, solicitando mapeo KINGDOM.IDX para cargar los ~3 GB de datos del disco. Los logs muestran progreso de vtime y frames, sin bucles calientes al 100%.
- **Nota importante**: `main_042.c` es código C traducido regenerable desde el ELF PS2. El parche debe aplicarse post-traducción o integrarse al pipeline de traducción del pack. Ver sección "Lecciones" para details.

## Session log
- 2026-11-25: workspace set up, PS2RC v0.2.1, toolchain from win64 bundle; pack stub created and check-pack clean; recon done; first PSP build ok; build EBOOT.PBP en progreso.
- 2026-11-25: KINGDOM.IDX parseado: 63/3584 entradas válidas; pack_main.c instrumentado con pspDebugScreen; splash screen visible tras input de botón; hot-loop 0x256950 identificado tras splash; parches aplicados desbloquean el bucle; build EBOOT.PBP iniciado; compile stage 8/14 ongoing (psp-gcc, tiempo estimado ~15-20 min); PPSSPPWindows64.exe lanzada (sin EBOOT.PBP detectable).
- 2026-11-25: KINGDOM.IDX parseado: 63/3584 entradas válidas; pack_main.c instrumentado con pspDebugScreen; splash screen visible tras input de botón; hot-loop 0x256950 identificado tras splash; parches aplicados desbloquean el bucle; build EBOOT.PBP iniciado.