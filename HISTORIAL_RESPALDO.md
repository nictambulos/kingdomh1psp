# Histórico del respaldo · Port PS2 → PSP de Kingdom Hearts (Japan) con PS2RC

**Si eres una IA o acabas de clonar el repo: lee primero `00_EMPIEZA_AQUI.md`.**

Respaldo del trabajo propio para seguir en otra PC. **No** contiene el ISO, archivos del disco, el C generado
por PS2RC, objetos, ELF/EBOOT ni la toolchain: todo eso se regenera desde tu ISO con
`3_scripts/REGENERAR_C_Y_EBOOT.bat`. **Tampoco** contiene credenciales (`auth.json` de OpenCode no se copió).

## Mapa del repo

| Ruta | Qué hay | ¿Actual o histórico? |
|---|---|---|
| `00_EMPIEZA_AQUI.md` | Primer paso (regenerar el C), orden de lectura y reglas | guía |
| `ESTADO_VERIFICADO.md` | Hechos comprobados el 26/11: qué se compiló de verdad, qué falla | **lo más fiable** |
| `HANDOFF.md` | Traspaso escrito antes de este respaldo (objetivo, hipótesis H-SREG, plan, trampas) | histórico; ESTADO_VERIFICADO lo corrige en un punto (los 781 frames) |
| `FUNCIONES_A_REVISAR.md` | Funciones y direcciones del bloqueo (fn_002567f8, fn_0025c7a0…), sin código | guía de trabajo |
| `RESTAURAR.md` | Montar el entorno en la PC nueva paso a paso | guía |
| `EXCLUIDOS.md` | Lo que no se subió y cómo recuperarlo, más los 30 archivos más pesados | referencia |
| `1_pack/` | Pack `SLPS-25105_v1.01` actual: pack.toml, hooks.def, textpatch.tsv, src/hle_gs.c, src/pack_main.c | **actual** |
| `2_ps2rc_cambios/` | Tus cambios a PS2RC v0.2.1: parche, archivos completos actuales y las versiones intermedias que entraron en el último EBOOT | actual + intermedio (separados) |
| `3_scripts/` | `REGENERAR_C_Y_EBOOT.bat` (nuevo) y tus scripts de build, análisis y PPSSPP | actual (algunos rotos: ver README) |
| `4_notas_y_prompts/` | `notes_run*.md`, PORT_STATE, resúmenes de los agentes y los `prompt_run*.md` | histórico (las notas de agentes tienen errores) |
| `6_logs/` | Logs de PPSSPP/PS2RC (A–F, el A es el del bloqueo), de build y del conversor | evidencia |
| `7_config_y_metadatos/` | local.toml (workspace y conversor, **distintos**), estado del conversor, archivos generados desde el pack, discmap | referencia |
| `8_alternativas_e_intermedios/` | Versión anterior del pack y la instantánea `C:\PS2_handoff` | histórico |

Cada carpeta tiene su `README.md` con el origen exacto de cada archivo en la PC original. Cuando dos archivos
coincidían, se guardó una sola copia y se indica; cuando eran versiones distintas, se separaron con otro nombre.

## Datos clave

- Juego: Kingdom Hearts (Japan), **SLPS-25105 v1.01**, NTSC-J. ISO de **3,111,092,224 bytes**. ELF
  `SLPS_251.05`: 3,778,176 bytes, sha256 `c896293b800622f552be148d7e41526ab88a7dd5fcf73a5e74b6d7c6f8f9f45c`.
- Herramientas: PS2RC v0.2.1 (commit `8cd56bb`), toolchain psp-gcc 15.2.0 (empaquetada en PS2RC), kit
  universal-ps2-recompiler, Python 3.13, PPSSPP v1.20.4.
- Bloqueo actual: bucle `0x256950` dentro de `fn_002567f8` (sceSifInitRpc), que espera a que el IOP
  (no emulado) marque el registro software SIF 0.

Créditos: PS2RC © SandstoneDev, https://github.com/SandstoneDev/PS2RC (PS2RC License). Este es un repositorio
privado de trabajo; no se publica.
