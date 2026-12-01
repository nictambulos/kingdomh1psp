# kingdomh1psp · Port experimental de Kingdom Hearts (PS2, Japón) a PSP con PS2RC

Trabajo en curso para convertir **Kingdom Hearts (Japan), SLPS-25105 v1.01** de PlayStation 2 en un juego que
arranque en una **PSP** (probado en el emulador PPSSPP), usando el recompilador estático
**[PS2RC](https://github.com/SandstoneDev/PS2RC)**.

> **Este repositorio no contiene ningún dato del juego**: ni el ISO, ni archivos del disco, ni el ejecutable de
> PS2, ni el C generado a partir de él, ni EBOOT, ni capturas o volcados de memoria. Todo eso se genera en tu PC a
> partir de **tu propia copia legal** del disco. Ver [Aviso legal](#aviso-legal).

## Qué se usa y para qué

| Herramienta | Papel | Notas |
|---|---|---|
| **[PS2RC](https://github.com/SandstoneDev/PS2RC)** (SandstoneDev) | El **recompilador**: traduce el programa de PS2 (R5900) a C, lo compila con la toolchain de PSP (`psp-gcc` 15.2, incluida en PS2RC) junto a un runtime que sustituye al hardware que la PSP no tiene, y genera el `EBOOT.PBP` | v0.2.1 (commit `8cd56bb`) con nuestros cambios en `2_ps2rc_cambios/` |
| **[universal-ps2-recompiler](https://github.com/SandstoneDev/universal-ps2-recompiler)** (SandstoneDev) | El **kit de instalación** ("el PS2 universal"): descarga y verifica PS2RC, crea el espacio de trabajo (`C:\PS2_Workspace`) y enlaza el pack del juego dentro de `PS2RC/games/` | No compila nada por sí mismo |
| **Pack `SLPS-25105_v1.01`** (`1_pack/`) | Lo **propio de este juego**: ganchos (`hooks.def`), emulación del GS (gráficos de PS2) sobre la GPU de la PSP, ajustes del flujo del juego | Es donde está casi todo el trabajo |
| **PPSSPP** v1.20.4 | Ejecutar y probar el EBOOT | Scripts en `3_scripts/ppsspp/` |
| **PCSX2** 2.x | **Referencia**: el juego real en PS2 para comparar. Sus volcados del GS (`.gs`) muestran exactamente qué dibuja el juego | Analizador en `3_scripts/analisis/pcsx2_gsdump.py` |

### Sobre "el compilador que no funcionaba"

No hay un compilador roto. La conversión completa de PS2RC (`python -m ps2rc.convert`) parte del ISO y, si cambia
una cabecera del pack, recompila **todas** las unidades HLE. Con poca memoria libre baja a 2 procesos y llegó a
tardar más de una hora. Para iterar sobre el pack se añadió **`3_scripts/build/build_incremental.py`**:

- copia al directorio de trabajo de PS2RC solo los fuentes del pack que cambiaron;
- compila solo esas unidades (y las que incluyen una cabecera cambiada), con los mismos flags que PS2RC;
- vuelve a enlazar con el comando exacto de la última compilación completa;
- sustituye el ejecutable dentro del `EBOOT.PBP` y recrea el enlace `disc/KINGDOM.IMG`.

Un cambio en `hle_gs.c` tarda unos 15 s. La conversión completa solo hace falta la primera vez o si cambia la
traducción del juego.

## Estado (2026-11-28)

| Parte | Estado |
|---|---|
| Arranque, IOP/SIF, disco, sonido, tarjeta de memoria | Funciona (logo, título, menú) |
| Pantalla de título y "New Game" | Funciona |
| Vídeos FMV | Se omiten (se emula el fin del vídeo) |
| Guion de eventos de la escena inicial | Avanza hasta el diálogo |
| Microprogramas VU1 (geometría 3D) | Traducidos con `micro_gen` (9 programas) |
| Escena inicial (plataforma de vidriera) | Texto del diálogo, cuadro de tutorial y figura **correctos**; el suelo cercano a la cámara aún sale oscuro |

### Lo último: comparación con PCSX2

Con un volcado del GS de PCSX2 en la misma escena se encontraron diferencias reales con la emulación del pack:

1. **Suelo en mosaico** → el juego usa los modos de textura `REGION_REPEAT` / `REGION_CLAMP` del GS (baldosas
   de 64x64 dentro de un atlas). Implementados en el rasterizador por software y en la GPU de la PSP. Resultado:
   la vidriera ya muestra sus colores reales.
2. **Figura central oscura** → se dibuja aparte en un búfer de 256x256 con prueba de profundidad **Z16S**, que
   faltaba. Implementado (formatos CT16/CT16S/Z16/Z16S).
3. **Granulado del suelo** → el juego pide filtrado bilineal (`TEX1`); ahora se respeta.
4. **Letras del diálogo como cajas** → la caché de texturas de la GPU no se enteraba de lo que el rasterizador
   por software reescribía en la misma memoria. Ahora se marca.

Los puntos 2–4 están compilados, pero en PPSSPP no dieron mejora visible. Además se descubrió que las
primitivas de la vidriera (~1650 por frame en PS2) **no se dibujan** en el port: el fallo está en la geometría
(VU1), antes del GS. Es el siguiente paso. Detalle completo y cronológico en
[`ESTADO_VERIFICADO.md`](ESTADO_VERIFICADO.md).

## Estructura

| Ruta | Contenido |
|---|---|
| `1_pack/SLPS-25105_v1.01/` | El pack actual: `pack.toml`, `hooks.def`, `trapset.txt`, `src/hle_gs.c` (GS por software), `src/hle_gs_ge.h` (GS sobre la GPU de la PSP), `src/pack_main.c` |
| `2_ps2rc_cambios/` | Nuestros cambios a PS2RC como parches numerados (`PS2RC_changes_*.patch`) y los archivos completos |
| `3_scripts/build/` | `build_incremental.py`, scripts de conversión completa |
| `3_scripts/ppsspp/` | `probar_eboot.ps1`: lanza PPSSPP con pulsaciones guionizadas y comprueba que el log es de esa prueba |
| `3_scripts/analisis/` | Desensamblador, `gslayout.py` (orden de memoria del GS), `pcsx2_gsdump.py` (lee volcados `.gs` de PCSX2) |
| `3_scripts/vu1/` | Generación de los microprogramas VU1 |
| `4_notas_y_prompts/`, `6_logs/` | Notas de trabajo y registros de PPSSPP/PS2RC |
| `7_config_y_metadatos/`, `8_alternativas_e_intermedios/` | Configuración del espacio de trabajo y versiones anteriores |
| `ESTADO_VERIFICADO.md` | Bitácora de lo comprobado, fase por fase (**la fuente más fiable**) |
| `00_EMPIEZA_AQUI.md`, `RESTAURAR.md` | Cómo montar el entorno desde cero |
| `HISTORIAL_RESPALDO.md`, `HANDOFF.md` | Documentos de las primeras fases (históricos) |

## Cómo compilarlo

Necesitas: Windows 10/11, Python 3.11+, tu ISO de **SLPS-25105 v1.01** (3,111,092,224 bytes), PPSSPP.

1. Instala PS2RC con universal-ps2-recompiler (crea `C:\PS2_Workspace\PS2RC`), y aplica los parches de
   `2_ps2rc_cambios/` en orden.
2. Copia `1_pack/SLPS-25105_v1.01` a `C:\PS2_Workspace\packs\SLPS-25105_v1.01\` (enlazado desde
   `PS2RC/games/`).
3. Primera conversión completa (traduce el juego; tarda):
   ```
   python -m ps2rc.convert "C:\ruta\a\tu.iso" --pack SLPS-25105_v1.01 --out "C:\PS2_Workspace\Output" --jobs 4 --no-splash
   ```
4. Después de cada cambio en el pack: `python 3_scripts/build/build_incremental.py`.
5. Prueba: `3_scripts/ppsspp/probar_eboot.ps1 -Segundos 1700 -MaxSeconds 330 -Autopad "1250 2000 10;1400 0008 10;1550 2000 10;1700 2000 10"`.

Detalles y trampas conocidas en [`RESTAURAR.md`](RESTAURAR.md) y [`ESTADO_VERIFICADO.md`](ESTADO_VERIFICADO.md).

## Aviso legal

- Proyecto de aficionados, gratuito, **sin relación** con Square Enix, Disney, Sony ni con los autores de PS2RC.
  *Kingdom Hearts* es marca de sus respectivos dueños.
- No se distribuye ningún dato del juego, y no se aceptarán contribuciones que lo incluyan. Necesitas tu propia copia.
- El código de PS2RC (y lo derivado de él en `2_ps2rc_cambios/` y en el pack) sigue bajo la
  **[licencia de PS2RC](https://github.com/SandstoneDev/PS2RC/blob/main/LICENSE)** (v1.2, SandstoneDev): uso
  gratuito, con crédito al recompilador original. Ver [`LICENSE`](LICENSE) y [`NOTICE.md`](NOTICE.md).

## Créditos

- **PS2RC** y **universal-ps2-recompiler**: SandstoneDev — https://github.com/SandstoneDev/PS2RC
- **PPSSPP** y **PCSX2**: sus equipos respectivos (herramientas de prueba y referencia; no se incluye su código).
- Port, pack y análisis: nictambulos, con ayuda de agentes de IA.
