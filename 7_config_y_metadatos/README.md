# 7 · Configuración y metadatos (sin datos del juego)

| Ruta | Qué es |
|---|---|
| `workspace/local.toml` | Configuración de PS2RC del workspace: `work = C:/PS2_Workspace/work`. setup_ps2rc.py la copia a `PS2RC\local.toml` |
| `workspace/WORKSPACE.txt` | Descripción de las carpetas del workspace (del kit) |
| `workspace/ps2rc-workspace.json` | Qué instaló el kit: PS2RC v0.2.1, commit, sha256 del zip, packs creados |
| `conversor_appdata/local.toml` | El `local.toml` que escribe el conversor en `%LOCALAPPDATA%\PS2RC\work` (work, analysis, pack por defecto, carpeta disc). **Distinto** del del workspace: no lo confundas |
| `conversor_appdata/result.json` | Resultado de la última conversión (tiempos, toolchain, tamaño de salida) |
| `conversor_appdata/stage_md5.json` | md5 de los archivos de la carpeta PSP generada (sirve para saber si un EBOOT es el mismo) |
| `conversor_appdata/stats.json` | Estadísticas de traducción (unidades, funciones traducidas y stubs) |
| `conversor_appdata/steps/*.json` | Estado de cada paso del conversor (extract, analysis, translate, prepare, compile, link, prx, eboot, stage, extras) |
| `conversor_appdata/build_prepare.json`, `build_obj_stamps.json` | Estado de `prepare_gen` y sellos de los `.o` (por qué se recompila o no un objeto) |
| `generados_por_ps2rc_desde_el_pack/` | Archivos que PS2RC genera **desde el pack**, no desde el juego: `hle_pack.h` (de pack.toml), `hle_bind.h/.c` (de hooks.def: todo sin enlazar), `hle_fnmap.c`, `hle_zones.c` (vacíos). Muestran qué ve el runtime del pack |
| `metadatos_disco/discmap.txt` | Mapa de archivos del disco que usa el runtime: LBA, tamaño y nombre de 16 archivos. Son datos de identificación (sin contenido del juego); se regenera solo |
| `metadatos_disco/ps2rc.cfg`, `ps2rc_manifest.json`, `README_PS2RC.txt` | Opciones de ejecución, manifiesto con hashes de la carpeta PSP generada y README que pone el conversor |
