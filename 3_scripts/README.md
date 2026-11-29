# 3 · Scripts

| Ruta | Para qué | Estado / aviso |
|---|---|---|
| **`REGENERAR_C_Y_EBOOT.bat`** | **Paso 1 en la PC nueva.** Pasa tu ISO a `ps2rc.convert`, regenera el C y el EBOOT, rehace `disc\KINGDOM.IMG` y copia el EBOOT a `test\`. Comprueba antes el tamaño del ISO, PS2RC, la toolchain, python y la sintaxis de translate.py. `set PPSSPP_EXE=…` lo abre al final. | nuevo (escrito al hacer este respaldo) |
| `SUBIR_A_GITHUB.bat` | Sube este repo a `github.com/nictambulos/ps2rc-port-backup` con Git for Windows (alternativa si Claude no tiene acceso a tu GitHub) | nuevo |
| `build/run_convert.bat` | Conversión original con `--restart`, log en `C:\PS2_Workspace\convert.log` y `DONE_EXIT=` | la ruta del ISO apunta a `C:\Users\lenovo 100\Downloads\…`: cámbiala |
| `build/build_kh.bat` | Igual, sin `--restart`, log en `build.log` | misma ruta antigua |
| `entorno/env.cmd`, `env.ps1`, `env.sh` | Variables `UPR_WORKSPACE` y `PS2RC_LOCAL` del kit | generados por setup_ps2rc.py |
| `analisis/analyze_hotloop.py` | Desensambla tramos del ELF (0x256940…, 0x25B790…, 0x257028…) con `ps2rc.r5900.decode` | ejecútalo desde `PS2RC\` y ajusta la ruta del ELF |
| `analisis/run_analysis.ps1` | Intento de hacer lo mismo desde PowerShell | **roto**: mezcla sintaxis de Python dentro de PowerShell |
| `analisis/analyze.py`, `analyze.ps1` | Buscan `identify`, `--pack` y `list_packs` en `convert.py` | `analyze.ps1` está roto (usa `for … to …`, que no es PowerShell); el `.py` funciona |
| `analisis/fix_sif.py` | Busca o prueba el reemplazo de `case 122` en hle_syscall.c (solo imprime; no escribe) | |
| `analisis/gen_stage.py` | Genera `packs\…\stage_files.txt` leyendo la tabla de `work\SLPS-25105\KINGDOM.IDX` | regenera lo que se excluyó del repo |
| `ppsspp/run_ppsspp.py` … `run_ppsspp5.py` | 5 variantes para lanzar PPSSPP con `test\EBOOT.PBP`, esperar 30 s y capturar (F12, ImageGrab, ventana al frente) | `run_ppsspp5.py` es la última; todas tienen la ruta de PPSSPP de la PC antigua |

`C:\PS2_Workspace\ps2rc_analysis\analyze_hotloop.py` era idéntico a `analisis/analyze_hotloop.py` (no se duplica).
