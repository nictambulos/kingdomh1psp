# 6 · Logs

## ppsspp/ (logs de sesión del runtime PS2RC dentro de PPSSPP, y logs de PPSSPP)

Renombrados con letra + fecha porque había copias con el mismo nombre en `Output\`, `PSP\` y `test\`.

| Archivo | Origen | Qué muestra |
|---|---|---|
| `A_2026-11-25_2302_sesion_completa_781frames.log` | `Output\last_session.log` (= `last_session4.log` = `PSP\session.log`, idénticos) | Sesión completa: splash 781 frames, después `hot loops: 00256950 100%`. **El log de referencia del bloqueo.** |
| `B_2026-11-25_2244_sesion_anterior.log` | `PSP\session_prev.log` | Ejecución anterior (splash de 154 frames) |
| `C_2026-11-26_1452_run5a.log` | `Output\last_session5a.log` | Log de PPSSPP del run 5 (arranque) |
| `D_2026-11-26_1528_run5b_ppsspp.log` | `Output\last_session5b.log` | Log de PPSSPP: "ISO looks bogus" (normal con un EBOOT suelto), no encuentra `ps2rc_exc.prx` |
| `E_2026-11-26_1526_test_sesion_anterior.log` | `test\session_prev.log` | Sesión PS2RC con el EBOOT de `test\` (00:57), corta |
| `F_2026-11-26_1528_test_sesion_ultima.log` | `test\session.log` | La última ejecución que hubo |

## build_workspace/ (salida de las conversiones lanzadas a mano en C:\PS2_Workspace)

`build.log`, `convert.log`, `convert2.log` (UTF-16) y `build_*.txt`/`estimate.txt` (de `C:\PS2_Workspace\work\`):
intentos del 25/11. `build_out2.txt` muestra errores de enlace (`undefined reference to fn_…`)
faltaban unidades. La mayoría de `build_*.txt` (~1.1 KB) acaban en `ERROR (no_pack)`: el nombre del pack se pasaba mal en `--pack`.

## conversor_appdata/ (logs que el conversor escribe en %LOCALAPPDATA%\PS2RC)

| Archivo | Qué es |
|---|---|
| `work_logs/convert.log` | Log completo de la última conversión (26/11 00:57, [1/14]…[14/14]) |
| `work_logs/build.log` | Compilación con psp-gcc de esa conversión |
| `work_logs/translate.log` | Traducción ELF→C (estadísticas, sin código) |
| `logs_gui/convert_20261125_*.log` | Conversiones lanzadas desde la GUI de PS2RC el 25/11 |
| `logs_gui/convert_20261019_111155.log` | Conversión de **otro juego** (SLES-52541, octubre). Se deja como referencia de una conversión completa que funcionó |
| `logs_gui/gui_start.log` | Arranque de la GUI |
