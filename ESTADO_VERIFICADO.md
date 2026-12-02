# ESTADO_VERIFICADO (2026-11-26, comprobado al hacer este respaldo)

Cada punto indica cómo se comprobó. Lo que no está aquí sigue siendo hipótesis (ver HANDOFF.md §3 y §5).

## Orden T8 / T4 verificado con un volcado de la memoria del GS (2026-11-28 12:27)

- El pack vuelca la memoria completa del GS (4 MB) en el frame 2 900 (`gs_mem_f2900.bin` junto al EBOOT, no se sube: datos del juego). `3_scripts/analisis/gslayout.py` decodifica una textura con órdenes candidatos y mide la coherencia (diferencia media entre texels vecinos; menor = más imagen):
  - `tbp 13824` T8 128x256: orden del GS 31,9 / 43,4 (horiz. / vert.), lineal 71,2 / 56,7, traspuesto 42,4 / 32,7; T8 256x128 igual; T4 512x512: GS 1,66 / 1,42, lineal 5,16 / 3,48.
  - Conclusión: el orden de columnas del GS (`column8` / `column4`) es el correcto; las rayas negras horizontales que quedan en el suelo no vienen del direccionamiento.
- **Siguiente**: las rayas negras del suelo y el «mosaico» de los laterales con el orden ya verificado: la paleta (`cbp 14848`, que es a la vez el búfer 256x256 dibujado por software) y las coordenadas UV / STQ de esas primitivas.

## Verificación de la caché de texturas: no es la causa (2026-11-28 11:48)

- Contadores nuevos (`GSDIAG: tbp 13824 textures`): la GE decodificó las texturas de `tbp 13824` 169 / 181 veces y las sirvió de la caché 44 182 / 72 600 veces (ventanas de 600 frames). Al caducar, la caché compara un resumen del contenido real de los bloques (`ge_raw_hash`): marcar el búfer como escrito cada frame (prueba) **dejó los contadores idénticos** -> el contenido de `13824` no cambia de un frame a otro. La hipótesis «búfer regenerado cada frame que la caché no ve» queda descartada; la marca se revirtió (hacía el título más lento: vtime 19,96 a 25 s frente a 22,4).
- Los volcados de imagen (`gs_tex13824_*`, `gs_buf14848_*`) no se generaron porque solo se hacen al decodificar y no hubo decodificaciones tras el frame 3 290; quedan en el código.
- **Siguiente paso**: volcar esas texturas en el momento en que sí se decodifican (antes del frame 3 290) y comparar con una captura de referencia del mismo momento en PCSX2.

## Z en el rasterizador por software; los frames de la escena no cambian (2026-11-28 11:06)

- `hle_gs.c`: `fragment` aplica ZTE / ZTST contra el Z de la memoria del GS (ZBUF Z32 / Z24, máscara ZMSK), z interpolada en triángulos; el relleno rápido deja el camino general cuando debe escribir Z; con AFAIL FB_ONLY / RGB_ONLY el color se escribe sin Z.
- Resultado: los frames 2 700 / 3 300 / escena 3 450 salen **idénticos píxel a píxel** por cuarta vez (paleta T4, búfer de paleta, Z por software; EBOOT nuevo comprobado en cada caso). Conclusión: lo visible en esos frames no depende de los búferes generados por software, o la caché de texturas de la GE no detecta su cambio (hash `ge_raw_hash` del bloque de la textura). **Siguiente paso: verificar con datos** antes de más cambios: volcar la textura decodificada de `13824` (T8 / T4) y el contenido de `14848` en un frame concreto, y comprobar si la GE vuelve a decodificarlas cuando cambian; con una referencia del mismo frame en PCSX2 se podría comparar directamente.

## Búfer de paleta del GS (CLD / CSA) emulado (2026-11-28 10:40)

- `hle_gs.c`: la paleta se carga en un búfer interno de 256 entradas al escribir TEX0 / TEX2, según CLD (0 mantener, 1 cargar, 2 / 3 cargar y fijar CBP0 / CBP1, 4 / 5 cargar si CBP cambió), en la posición CSA (T4: bloque 8x2 de CBP -> entradas CSA*16..+15; T8: 256 entradas con CSM1); los texels se buscan en ese búfer. `hle_gs_ge.h`: la paleta en uso entra en la clave de la caché de texturas.
- Resultado: los frames 2 700 / 3 300 / escena 3 450 salen **idénticos** a la prueba anterior (mismos recuentos, EBOOT nuevo comprobado): estas texturas no dependían de ello. Se queda por ser el comportamiento del hardware.
- **Pista principal para el «mosaico» del suelo**: esa textura la genera el juego cada frame (≈500 tiras de triángulos en el búfer 256x256 `14848`, copiado a `13824` y releído como T8 / T4). Ese dibujo pasa ahora por el rasterizador por software del pack, que no tiene Z y no mapea todos los modos de mezcla / prueba alfa que usa (`ALPHA 0x800000002a`, `TEST 0x5000d`: prueba alfa GREATER + Z GEQUAL). Siguiente paso: completar el rasterizador por software para ese búfer (Z, mezclas) o volcar la superficie GE a la memoria del GS.

## Búferes pequeños por software: el suelo de la escena con textura de color (2026-11-28 10:21), log `6_logs/ppsspp/BH_2026-11-28_1021_buferes_pequenos_software.log`

- Diagnóstico (`GSDIAG: drawn into`): `14848` es un búfer CT32 de 256x256 (FBW 4): cada frame se limpia (sprite) y recibe ~500 tiras de triángulos sin textura; `13824` (256x256) recibe una copia texturizada de `14848`; la escena lee `13824` como T8 / T4 con paleta en `14848`. Lo dibujado por la GE va a VRAM, no a la memoria del GS: la vista T8 / T4 y la paleta salían vacías (puntos sueltos sobre negro).
- `hle_gs_ge.h`: los búferes de dibujo de 256 px o menos (FBW <= 4) van al rasterizador por software del pack, es decir a la memoria del GS. Resultado: el suelo de la escena muestra texturas de color (manchas amarillas, magenta y azules con dibujo); el título conserva su velocidad.
- `hle_gs.c`: paleta de T4 (CT32, CSM1) leída siempre del bloque 8x2 en CBP (CSA es solo el hueco del búfer de paleta); antes leía en CSA * 16. Correcto según el modelo del GS, sin cambio visible en estos frames.
- **Pendiente**: colores aún revueltos (mosaico) en el suelo y caracteres del cuadro de diálogo como recuadros; la figura central se ve oscura. Siguientes candidatos: el búfer de paleta del GS (CLD / CSA con cargas anteriores), TEXA / TCC en texturas CT24 / T8, y las 3 superficies de VRAM compartidas por 13824 / 14848.

## Calidad del dibujo: profundidad en la GE y texturas T8/T4 exactas (2026-11-28 09:41), log `6_logs/ppsspp/BG_2026-11-28_0941_texturas_t8t4_profundidad.log`

- **Búfer de profundidad en la GE** (`hle_gs_ge.h`): Z de 16 bits en VRAM tras las 3 superficies (`0x198000`), limpiado al empezar cada frame; por primitiva `TEST.ZTE` / `ZTST` (ALWAYS / GEQUAL / GREATER; NEVER no dibuja) y `ZBUF.ZMSK`; z del vértice saturada a 16 bits (la escena usa Z24 con valores 0x3f0..0x6bb). 1,38 M primitivas con prueba de Z por ventana. Mezcla nueva `A1 B0 C0 D2` = `(Cd - Cs) * As` -> `GU_REVERSE_SUBTRACT`.
- **Texturas de la escena** (diagnóstico `GSDIAG: scene texture`): la mayoría (~50 000 primitivas por ventana) leen `tbp 13824` como **T8 / T4** con paleta en `cbp 14848` / `16348`, y lo subido a 13824 es **CT32** (truco del PS2: subir indexadas como CT32). Dos fallos corregidos:
  - el GS del pack ordenaba T8 / T4 de forma lineal dentro de cada bloque: ahora usa el orden de columnas del GS (`column8` / `column4`), así una subida CT32 leída como T8 / T4 cae en los mismos bytes que en el hardware;
  - la GE tomaba la superficie de VRAM de 13824 (también usado como búfer de dibujo) para esa vista T8 / T4: el «render a textura» queda solo para formatos de color (CT32 / CT24 / CT16).
- **Resultado** (NEW GAME, 551 s de reloj, vtime 71,4): el frame 2 700 (antes negro) muestra **la pantalla de texto de introducción correcta** (fondo degradado y frase en japonés con la tipografía del juego); el 3 300 pasa de 46 740 a **105 586** píxeles: desaparecen los dígitos y el texto falsos del fondo, el cuadro de diálogo se dibuja con su tipografía, la figura del personaje y la plataforma con textura.
- **Pendiente**: la figura y el suelo siguen saliendo como puntos sueltos sobre negro. Hipótesis (no comprobada): la paleta `cbp 14848` es a la vez un búfer donde la GE dibuja mucho; lo dibujado por la GE va a la VRAM de la PSP, no a la memoria del GS, así que esa paleta se lee vacía. Siguiente: confirmarlo y, si es así, volcar la superficie de la GE a la memoria del GS cuando otra primitiva la use como textura / paleta en otro formato.
- `probar_eboot.ps1` detectó un arranque fallido de PPSSPP (log no fresco) y paró en vez de leer el log viejo.

## El comando 33 pasa: la escena inicial llega al diálogo (2026-11-28 00:49), log `6_logs/ppsspp/BF_2026-11-28_0049_comando33_pasa_dialogo.log`

- **El estado 4 del actor no era un bloqueo**: es una fase de la escena que dura más de lo que alcanzaban las pruebas anteriores (con PPSSPP al ~40-60 %, 300 s de reloj daban solo hasta el frame ~3200). Con 540 s de reloj (vtime 73,6, frame 3 681): el hueco 0 pasa 0 -> 2 -> 4 -> 6 por sí solo, `[0x375bc0]` vuelve a 0, el comando 33 deja de esperar y el script corre otros comandos (379 y 438, 150 veces por ventana, devuelven 2).
- La tarea del actor `0x1cd620` recorre los 4 huecos (estructuras de 0xb0 bytes en `0x6241b0`); por estado consulta la tabla `0x3854e0 + 0x1010 + estado * 4` y reprograma su función de actualización (`0x10bb10` / `0x10e8a0`).
- Atajo `ACTOR_UNSTICK` en `pack_main.c` (un hueco presente sin cambiar de estado 120 VBlanks -> 7): **no llegó a dispararse** y queda **desactivado** (0); se deja como palanca reversible.
- Frames: el 3 300 y el 3 600 muestran la escena 3D con la figura del personaje en el centro sobre la plataforma (bordes de color), texturas sueltas al fondo y, en el 3 600, **un cuadro de diálogo** arriba a la izquierda (los microprogramas VU1 `ee1ea522` / `9282ce41` traducidos dibujan ya esa geometría). Colores y texturas aún con fallos.
- **Siguiente**: velocidad (PPSSPP va lento en la escena: la prueba necesita ~9 min de reloj para 74 s de juego) y la calidad del dibujo (texturas / mezcla).

## Diagnóstico del «corte en vtime 65», del comando 33 y de la lentitud del título (2026-11-28 00:20), log `6_logs/ppsspp/BE_2026-11-28_0019_pool_texturas_actor_estado4.log`

- **El corte en vtime 65 no es un cuelgue**: el «real» de las líneas `progress` es el reloj EMULADO de la PSP. PSP arrancada 23:27:57, última escritura de `session.log` 23:33:03 = 306 s de reloj = el límite de `probar_eboot.ps1` (300 + 8 s), con PPSSPP al ~58 % (179 s de PSP). La prueba anterior igual (23:02:51 -> 23:07:56). `probar_eboot.ps1` ahora comprueba que `session.log` sea de esta prueba (sale con código 2 si no) e imprime los segundos de reloj.
- **Caída de imagen tras el frame 2100**: 110 914 MSCAL sin programa VU1: dos imágenes nuevas (`ee1ea522` 1 464 bytes, `9282ce41` 3 304 bytes) volcadas y sin traducir. Traducidas con `gen_vu1.py`: 0 MSCAL sin programa.
- **Lentitud del título (x3) tras traducirlas**: el EBOOT creció y el pool de texturas de la GE cayó de 3 072 a 2 048 KB (el título usa ~3,2 MB: redecodificaba cada frame). `hle_gs_ge.h`: listas de 256 KB (se vacían al llenarse) y pasos de 256 KB en el pool -> 3 072 KB de nuevo, título a velocidad normal.
- **Comando 33**: espera a que cada hueco de actor presente (`0x3854e0 + i`) esté en estado 7 (`0x386510 + i`); los manejadores de los comandos 0 / 1 / 80 crean el actor y registran su tarea (`0x10bb50` con `0x1cd620` / `0x1cda00`). Observado: hueco 0 presente, estado 0 -> 2 -> 4 y **parado en 4** desde el VBlank 3000; 33 devuelve 4 (esperar) 150 veces por ventana. No es un stub (ELF sin stubs) ni las suposiciones de `bc2*` / `mfps` (no intervienen en esa tarea).
- **Siguiente**: qué hace pasar el actor del estado 4 al 5..7 (tabla de funciones por estado de la tarea `0x1cd620`).

## Parche 12: el ELF principal sin funciones sin traducir; corte silencioso hacia vtime 65 (2026-11-27 23:33), log `6_logs/ppsspp/BD_2026-11-27_2333_elf_sin_stubs_corte_vtime65.log`

- Punto de partida: `fe93955`. `FATAL: JALR/indirect jump to unknown guest address 001b95d0` no era una semilla de función: `0x1ad0a0` es el retorno de un `jal` directo a `fn_001b8aa0`, y el traductor cortaba esa función (y otras 70 del renderizador del escenario) con un `rc_dispatch` en una instrucción que el decodificador rechazaba: `VCLIPw` con dest `.xy` (31) y `VSQRT` con fs / fsf != 0 (40), campos que el hardware ignora. Revisados de una vez los 71 cortes del C generado: solo esos dos tipos; tras el cambio no queda ninguna instrucción sin decodificar en el código del ELF.
- Añadidas las últimas instrucciones sin traducir (`stats.json`): `ppach`, `pdivw` / `pdivuw`, `bc2f` / `bc2t` (+l), `mfps` / `mtps` / `mtpc`, `vmfir`, `pmflo` / `pmfhi`. ELF principal: **6 846 funciones, 0 stubs** (antes 7).
- Prueba (NEW GAME, retraducción completa `--restart`, 1 167 s + 773 s): sin `FATAL`; el frame 2100 vuelve a mostrar la escena 3D (42 792 píxeles), el 3000 casi negro (745); el script espera en el comando 33 (actores sin llegar al estado 7) y **el registro se corta en silencio hacia vtime 65** (179 s reales), sin `FATAL` ni fin de ejecución: probable cuelgue o caída del lado del host (PPSSPP).
- **Siguiente**: averiguar el corte silencioso (último progreso: bucles `0x11ef98`, `0x160f80`, hilo 1 en interrupción) y por qué los actores no llegan al estado 7.

## Tras NEW GAME: primera imagen 3D en pantalla; el script de eventos avanza (2026-11-27 22:20), log `6_logs/ppsspp/BB_..` y `6_logs/ppsspp/BC_2026-11-27_2220_newgame_escena_tras_video.log`

- **Brillo / fundido**: el color de la copia escena→pantalla (paquete estático `0x2a2ba0`, RGBAQ en `0x2a2ba8`) sale del brillo global `0x2b85c0..cc`; el fundido de entrada (`0x106578`, actualización `0x1064f8`, paso de tiempo `[0x2b8344]` = VBlanks × `[0x2b8334]` × escala `[0x2b8348]`) lo lanza el comando de evento 27. El paso de tiempo era correcto; el script de eventos estaba parado.
- **Intérprete de eventos** (despachador `0x1ddcb8`, tabla de 750 comandos en `0x3d4a20`; gancho `evt_dispatch` de diagnóstico): el script del inicio hace 584 (cargar vídeo `fn_110e38`) → 585 (esperar estado 2) → 27 (fundido de entrada) → 489 (reproducir `fn_110e78`) → 490 (esperar estado 4).
- **Reproductor `dkmovie.x`**: estado (`0xf278d0`, banderas en `[ctx+0x3ddd0]`): 0x40000→5, 0x8000→4, 0x4→3, 0x200→2, 0x40→3. La actualización `0xf20140` termina con el estado 5 (`fn_110fc8`: `[0x2b9084]=1`, `[0x2b9030]=0`, modo normal) y con el 4 llama a `0xf200f8`. El pack ponía 0x40000 al empezar (el script esperaba el 2 para siempre). Ahora (ganchos `movie_load` / `movie_play`): cargado → 0x200; reproducido → 0x8000 y, 20 VBlanks después, 0x40000 (cierre). El ancho del vídeo (halfword `0xf28210`, de la cabecera MPEG que nunca se decodifica) valía 0 → `fn_261ca0` dividía por él (`BREAK 7` en `0x261d78`) y el juego volvía al título: el pack pone 512.
- **GS**: `FINISH` / `SIGNAL` (registros 0x61 / 0x60) activan `CSR` (`hle_gs_csr`); la espera `0x262c40` ya no aparece. `0x185ac0` (MMI + macro VU0 sin traducir, paso de un fundido de color) implementada como gancho.
- **Trapset**: seis funciones del renderizador del escenario (`0x1aba80`, `0x1ad188`, `0x1b0118`, `0x1b59c0`, `0x1b8aa0`, `0x1ba340`) usaban registros DMA sin estar en `trapset.txt` (accesos como memoria normal: la escritura de `D2_CHCR` no lanzaba el DMA y `0x1b8a40` esperaba `STR` para siempre). Añadidas (encontradas buscando constantes `0x1000xxxx` en el C generado).
- **Resultado**: tras el vídeo el juego no se reinicia, el script sigue (comandos 251, 34, 139, 353, 8, 33, 163, 167, 374, 25, 95, 13, 56…) y el frame 2100 muestra **la primera imagen 3D tras NEW GAME** (una superficie grande en perspectiva con líneas oscuras; colores aún planos).
- Evaluación de propuestas externas: inyectar `fn_110fc8` desde el pack no hace falta (el propio juego lo llama con el estado 5; las direcciones citadas `0x2B24BC` / `0x2B26DC` / `0x48D1C0` eran erróneas: las reales son `0x2b9084`, `0x2a0514`, `0x48de90`); forzar `FINISH` tras cada paquete GIF tampoco (ya se activa con el registro 0x61, de forma exacta).
- **Siguiente bloqueo**: `FATAL: JALR/indirect jump to unknown guest address 001b95d0` (llamada por puntero desde `0x1ad0a0` a código con `VCLIP` que el descubrimiento de funciones no encontró). Hace falta que PS2RC acepte semillas de función extra del pack (`discover_functions` solo parte del punto de entrada) y retraducir.

## VU1, fase 3: la escena 3D se dibuja (flujo VIF1 corregido); la pantalla sigue negra por un fundido en 0 (2026-11-27 20:00), log `6_logs/ppsspp/BB_2026-11-27_2000_vu1_escena_dibujada_copia_negra.log`

- **Causa raíz de la «basura» de la VU1**: Kingdom Hearts lanza sus cadenas VIF1 con `CHCR 0x105` (sin TTE; lanzador del juego en `0x106bb0`: `QWC 0`, `TADR`, `D_STAT 2`, `CHCR 0x105`), pero las palabras altas de sus etiquetas llevan los códigos VIF. Leídas desde el ELF (`vifchain.py`, sin PPSSPP), las cadenas estáticas 0x26f370 (`STCYCL` + `UNPACK V4-32 n9` = 144 bytes justos), 0x26f890 (`MPG` de 125 instrucciones + `MSCAL`) y 0x26f2f0 solo cuadran con esas palabras. El modelo VIF1 las ignoraba sin TTE: interpretaba vértices como códigos (UNPACK «7f», `STCYCL 0x60/0xEB`), la VU1 recibía datos sin sentido y sus paquetes GIF escribían basura en el GS (`FRAME 46177c78c605ae05`). **Parche 11**: el VIF1 recibe siempre esas palabras.
- Con el flujo bien leído (NEW GAME, 200 s): **sin bloqueos** (frame 4 560, vtime 91 s, ~0,45x); UNPACK 0 con máscara y 0 en modo de relleno; **196 608 ejecuciones VU1, 457 878 XGKICK**, 0 MSCAL sin programa (7 programas traducidos, incluida la imagen nueva de 1000 bytes); el búfer de escena (bp 6656) recibe **~750 primitivas por frame** (antes ~60).
- Prueba alfa de la GE: la escena usa `TEST 0x31001` (`ATST NEVER`, `AFAIL FB_ONLY`: color sí, Z no). La GE la trataba como `KEEP` y descartaba todos los píxeles; corregido en `hle_gs_ge.h` (con `FB_ONLY` / `RGB_ONLY` la prueba no se aplica).
- Volcado del búfer de escena (`gs_scene_NNNN.bmp`, cada 300 frames tras el 2000): **la escena está dibujada y texturizada** (86 % de píxeles no negros, una zona texturizada arriba a la izquierda), pero todo por debajo de 16/255 de brillo, idéntica entre los frames 2250 y 4350. La copia al búfer visible (bp 0, 16 sprites de 32 px con textura bp 6656, `MODULATE`) lleva color **0** → la pantalla sale negra. Hipótesis (no comprobada): fundido de entrada que se queda en 0 (el juego escala el color de la escena y de la copia por un brillo que no sube).
- Robustez del pack (`hle_gs.c` / `hle_gs_ge.h`): la lista de la GE se cierra y reabre si quedan menos de 16 KB (`sceGuGetMemory` no comprueba el final; 7 vaciados en la prueba); el rasterizador por software recorta al scissor y tiene un presupuesto de 512×448 píxeles por frame (la geometría basura lo colgaba minutos); `VU1_HLE` registra en potencias de dos y el aviso de la guarda de bucles. Diagnósticos `GSDIAG` / `VU1DIAG` limitados (destinos por bp, copias local→local, triángulos en píxeles, copia al bp 0, muestras de XGKICK).
- micro_gen (parche 11): análisis de vida de los VI de salto (la entrada 0x60 del programa de 3200 bytes converge: 3 118 instancias; 97d09e59 baja de 77 700 a 48 600 líneas), guarda de bucles, `--entries auto,…`.
- **Siguiente**: averiguar por qué el brillo de la escena / la copia se queda en 0 (buscar la variable de fundido y qué espera el juego para subirla), y quitar después los diagnósticos.

## VU1, fase 2: micro_gen traduce microprogramas VU1 volcados del juego (2026-11-27 20:00), log `6_logs/ppsspp/BA_2026-11-27_2000_vu1_volcados_estable.log`

- **Parche 10** (`2_ps2rc_cambios/PS2RC_changes_10_micro_gen_vu1.patch`, detalle en `2_ps2rc_cambios/README.md`): micro_gen con `--unit 1` (LQI/LQD/SQI/SQD, ILWR/ISWR, XTOP/XITOP, XGKICK, FCSET, RINIT, MAX/MINI/FTOI), historial de productores, `vi_rel` y entradas `auto`.
- Pack (`pack_main.c`): `hle_pack_vu1_mscal(addr, top, itop)` busca el programa traducido por longitud + últimos 64 bytes de la micromemoria (con caché, también de «no hay»), ejecuta y guarda el TPC de salida para MSCNT; `rt_vu1_xgkick` recorre las etiquetas GIF (NLOOP / EOP / FLG / NREG, con vuelta en 16 KB) hacia `hle_gs_gif_feed`. Sin programa traducido, la imagen se **vuelca** una vez por FNV-32 (`vu1_<fnv>.bin` junto al EBOOT; la escritura se aplaza al VBlank: hacer E/S dentro de la interrupción congelaba PPSSPP). `hle_gs.c`: `hle_pack_write_file`.
- Prueba (NEW GAME, 200 s): estable, ~0,6x tiempo real (vtime 121 s), **10 imágenes VU1 volcadas**. `3_scripts/vu1/gen_vu1.py` las traduce: **6 de 10** (2afb5fb1 134 líneas, 3ebead29 636, 97d09e59 77 737, a611c021 645, bb023818 2 910, e0dd1e4b 5 103). Las otras 4 (8101c497, ec40ec41, ef2a2382, fe8a1a58) saltan (`BAL` a 0x176) a una zona a medio subir: el MPG que cruza transferencias DMA no se aplica entero sin arrastre.
- El arrastre de comandos VIF1 entre transferencias (`2_ps2rc_cambios/hle_mmio_vif1_carry_wip.c`) congelaba el juego (descartaba DIRECT incompletos); se volvió al `hle_mmio.c` estable (15ef659 + longitud del último MPG).
- **Siguiente**: compilar con los 6 programas traducidos (`gen_vu1.py` genera `gen_kh_vu1_*.c` y la tabla en la copia de compilación; **no se suben**) y comprobar en la partida que la VU1 ejecuta y XGKICK llega a la GE; después, arrastre correcto (DIRECT parcial al GS) para los 4 programas restantes y el tamaño del C de 97d09e59.

## VU1, fase 1b: modelo de VIF1 activo y coherente (2026-11-27 17:20), log `6_logs/ppsspp/AZ_2026-11-27_1720_vif1_modelo_activo_mscal_ok.log`

- Volcado del flujo real (cadena 0x48e800, etiquetas REF con TTE): en el flujo `… 11000000 (FLUSH) 50000005 (DIRECT 5) 00008001 40000000 …` el paquete GIF (NLOOP 1, EOP, 4 A+D) empieza **en la palabra siguiente** al código, y en la posición +80 llega `50000801` (DIRECT 2049) con una etiqueta GIF IMAGE (textura). La VIF lee palabras: nada se alinea a qwords (ni DIRECT, ni MPG, ni la mitad alta de las etiquetas TTE).
- Con eso corregido el modelo queda **activo** (`HLE_VIF1_MODEL` 1, parche 9 regenerado). Prueba limpia de NEW GAME (220 s): MSCAL solo en **0x0000** (5 867) y **MSCNT** (331 923): ya no hay direcciones imposibles; MPG periódicos (256 instrucciones en 0 + 118 o 144 en 2048: dos programas alternos); 1,3 M UNPACK (2 684 con máscara, 2 761 en modo de llenado sin modelar); 16,6 M qwords DIRECT al GS (texturas). Sin atasco: vtime 139,5 s a 221,6 s reales (~0,63x; antes ~0,9x sin VIF1). La GE sigue dibujando 16 primitivas por frame: la VU1 aún no ejecuta nada (pantalla negra).
- Siguiente: traducir los programas VU1 (imágenes en el ELF, p. ej. la REF 0x483470 de 188 qw = MPG 256 + 118) con micro_gen en modo VU1 — entradas 0x0000 y la continuación de MSCNT (el TPC tras cada E-bit), LQI/SQI, ILWR/ISWR, XTOP/XITOP, XGKICK → `hle_gs_gif_feed`, FCSET, FTOI, MAX/MINI —, `hle_pack_vu1_mscal` en el pack, y el modo de llenado de UNPACK.

## VU1, fase 1: inventario y modelo de VIF1 (en curso, desactivado) (2026-11-27 16:30), log `6_logs/ppsspp/AY_2026-11-27_1630_vif1_modelo_desactivado_partida_ok.log`

- Inventario (`extract_mpg` + `decode_program` sobre las cadenas MPG del ELF): **9 microprogramas VU1, 1 261 instrucciones**, todas decodificables, 10 `XGKICK`. Lower: MOVE 404, LQ 141, IADDI 116, B 80, LQI 79, IBEQ 75, IADDIU 61, ILWR 56, SQ 36, IADD 24, IBNE 17, DIV 15, ISW 15, JR 15, ISWR 13, SQI 12, WAITQ 11, IAND 11, XGKICK 10, XTOP 9, FMAND 9, IOR 8, ILW 7, FCSET 7, FCAND 5, ISUBIU 4, IBGEZ 4, IBLTZ 2, MR32 2, BAL 1. Upper: MADD 149, MUL 67, SUB 29, FTOI 18, OPMULA 14, OPMSUB 14, ADD 8, CLIP 5, ITOF 3, MAX 2, MINI 2. Decisión: traducción estática (micro_gen en modo VU1; un intérprete sería demasiado lento por vértice en la PSP). Faltan en micro_gen: LQI/SQI, ILWR/ISWR, XTOP, XGKICK, FCSET, FTOI, MAX/MINI.
- Parche 9 (`2_ps2rc_cambios/PS2RC_changes_9_vif1_model_wip.patch`): memorias VU1 en el runtime y modelo de VIF1 en `hle_mmio.c` tras `HLE_VIF1_MODEL` (**0 por defecto**). Con el modelo activo: MPG de los programas (10 instrucciones en 0; 256 + 118 en 0 / 2048; 66 en 14864; 74 en 8656; 59 en 4632; 80 en 8608…) y MSCAL en 0x0000 y MSCNT correctos, pero aparecen MSCAL imposibles (0xd128, 0x9880, 0x54d60…) porque el flujo se desalinea tras un `DIRECT` (imm 5) cuya continuación no son códigos VIF; corregido por el camino STCYCL WL 0 (no es 256) y la alineación TTE (8 bytes a cero + 8 altos). Con el modelo activo la partida se atasca hacia el frame 2090; **desactivado**, la partida vuelve a ir casi a tiempo real (vtime 145 s a 161 s reales, VU0 correcto).
- Siguiente: seguir exactamente el tratamiento de PCSX2 de la DMA de VIF1 con TTE (palabras de la etiqueta y DIRECT/MPG que cruzan bloques de la cadena), activar el modelo, obtener las entradas MSCAL reales y ampliar micro_gen para la VU1 + XGKICK → `hle_gs_gif_feed`.

## Pantalla negra en la partida: la escena 3D va por VIF1 a microprogramas VU1 (2026-11-27 15:30), log `6_logs/ppsspp/AX_2026-11-27_1530_partida_negra_vif1_vu1.log`

- Registros nuevos (el informe final no llega cuando la ejecución no termina limpia): renderer del pack cada 600 frames `GS: activity …`; núcleo (`hle_mmio.c`, parche 8 regenerado) `DMA VIF1:` (16 primeros envíos) y `DMA: <canal> N kicks` cada 65 536.
- Resultado (NEW GAME limpio, 220 s): **VIF1 > 17 000 envíos en modo cadena** (CHCR 0x105/0x145), descartados por el modelo de PS2RC; GIF mucho tráfico (~300 000 qw cada 1024 envíos) pero la GE solo dibuja **16 primitivas por frame** (+9 600 / 600 frames, uploads +9 900): solo 2D.
- Las cadenas VIF1 apuntan al microcódigo de 0x26f2f0 / 0x26f370 / 0x26f890 (MPG de programas VU1) y a datos de la escena (0xfe3960, 0xff6cd0, 0xfff1b0…). La escena 3D se transforma en la VU1 (UNPACK de vértices, MSCAL, XGKICK al GS): sin VU1 no llega nada al GS → pantalla negra.
- Siguiente (fase nueva): ejecutar los microprogramas VU1 — modelo de VIF1 (UNPACK con STCYCL / máscaras, MSCAL/MSCNT, ITOP/TOPS, doble búfer), memoria de datos VU1 (16 KB), traducción de su microcódigo (ampliar micro_gen: XGKICK, XTOP/XITOP, VU1) y llevar lo que sale por XGKICK a `hle_gs_gif_feed` del pack.

## Vídeo de la partida terminado desde el pack: la partida corre a tiempo real con pantalla negra (2026-11-27 15:00), log `6_logs/ppsspp/AW_2026-11-27_1500_newgame_video_terminado_pantalla_negra.log`

- Interfaz de vídeos del ELF: `fn_110e38(id)` carga dkmovie.x, `fn_110e78` arranca (comando 1 del overlay), `fn_110ea8` consulta (comando 2 → `[0xf28204]` = 0xf278d0); la actualización `0xf20140` devuelve 4 ("terminado", tras `fn_110fc8`) cuando el estado vale 5. Estado (0xf278d0): contexto del reproductor `[0xf281f0]`, banderas en `contexto + 0x3DDD0`: bit 0x40000 → 5 (fin), 0x8000 → 4, 0x4 / 0x200 / 0x40 → 3 / 1 / 2.
- `pack_main.c` (`gt_report`, `MOVIE_SKIP`): con dkmovie.x cargado, estado de arranque < 11 y la tarea del reproductor activa, activa el bit 0x40000 (lo que hace el reproductor al acabar el flujo). Prueba limpia: `MOVIE_HLE: game movie (context 013c1000, flags 00000102): ended (flag 0x40000, vtime 40.580)`; después la partida corre **a tiempo real** sin FATAL (frame 18 175 a los 363 s; actividad repartida: 0x164850, 0x11ef98, 0x182388; >1,2 M syscalls).
- **Nuevo alto**: todos los frames volcados tras el vídeo son negros (0 píxeles). Hipótesis (no comprobada): la escena es 3D y la geometría pasa por la VU1 (VIF1 + microprogramas VU1, XGKICK), que el modelo de PS2RC descarta. Además el log se corta unos 20-30 s antes del límite sin informe final (sin estadísticas DMA/GE): revisar si el cierre se bloquea (p. ej. sincronización de la GE) o se pierde la cola del log.

## Vídeo de introducción de la partida: START lo pausa y sin IPU no termina (2026-11-27 15:10), logs `6_logs/ppsspp/AU_2026-11-27_1450_newgame_video_start_pausa.log`, `AV_2026-11-27_1510_newgame_video_sin_ipu_no_termina.log`

- Tras NEW GAME (estado de arranque 3) la partida carga dkmovie.x en el frame 2026 y reproduce un vídeo (lsn 722548…).
- START durante ese vídeo **lo pausa** (pantalla «PAUSE» del juego sobre restos de VRAM; frames 2100-14400), no lo salta. El salto con START (`movie_skip_buttons`) queda solo para el vídeo del título (estado de arranque ≥ 11, con la tarea del reproductor activa este VBlank o el anterior: `movie_task_running`, contador `gt_runs`).
- Sin START (prueba de 580 s): el reproductor lee 5 bloques (lsn 727139-729381) y se para; `toIPU` transfiere 0 qw, así que la entrada nunca se consume y el vídeo **no termina** (bucle de conversión 32→24 bits `0x24b0f8` al 81 %, ~0,3x tiempo real). No hay FATAL.
- Opciones: (A) HLE de la IPU (decodificar MPEG-2 en la PSP: trabajo grande, daría imagen); (B) dar por terminado el vídeo de la partida desde el pack (encontrar en dkmovie.x la condición de fin de flujo y forzarla, como `MOVIE_SKIP` en el título).

## VU0 en NEW GAME: VCALLMS superado con micro_gen ampliado (2026-11-27 14:10), log `6_logs/ppsspp/AT_2026-11-27_1410_vu0_vcallms_ok_newgame.log`

- **Parche 8** (`2_ps2rc_cambios/PS2RC_changes_8_vu0_micro_lq_jr.patch`, detalle en `2_ps2rc_cambios/README.md`): memoria de datos y micromemoria VU0 en el runtime, cadenas VIF0 (`MPG` / `UNPACK`) en `hle_mmio.c`, y `micro_gen` con `LQ`/`SQ`/`ILW`/`ISW`, saltos `JR` calculados (conjuntos de valores VI) y retardo VI.
- Pack: `hle_pack_vcallms` en `pack_main.c` (modo `hle` activado en `overlay_init`) ejecuta `kh_vu0` solo si `kh_vu0_is_code(rt_vu0_micro, rt_vu0_micro_len)` coincide; si no, FATAL explícito. El C (`src/gen_kh_vu0.c`, 904 bytes de microcódigo → 501 instancias) se genera en la copia de compilación con `3_scripts/vu0/gen_vu0.ps1` y **no se sube** (`.gitignore`: `1_pack/**/src/gen_*.c`).
- Causa de que el microcódigo llegara vacío: `pack.toml` declaraba `memory.code = [0x100000, 0x275000]` y PS2RC no carga esa zona en la RAM guest; el código real acaba en 0x26f2e0 y 0x26f2f0-0x275150 son las cadenas VIF0 con microcódigo VU (las "funciones" 0x271228-0x274820 eran palabras VU decodificadas como MIPS). Ahora `code = [0x100000, 0x26F2F0]` (retraducción completa).
- **Resultado (prueba limpia de NEW GAME)**: `VIF0: tag at 00274c50 = 000000007000004b`, `MPG 113 instructions at 0 -> micro memory 904 bytes`; `VU0_HLE: VCALLMS 0000 at 00163d60 (in 0.0000 1.5708 1.5708): rows |1.0000| |1.0000| |1.0000|` (las 4 primeras llamadas dan rotaciones con filas de norma 1). Sin FATAL: 48 lecturas de disco tras confirmar, lecturas en la ventana de overlays que no son overlays conocidos (lsn 41669, 31438, 31442) y en el frame 2026 vuelve a cargarse dkmovie.x (vídeo de introducción de la partida).
- Limpieza: quitados `OVW:`, `SPT:` (`hle_pack_trace`), el resumen periódico `TASK_HLE` y los `TRACE` de depuración de `hooks.def` (las trazas de arranque vuelven a flag 9). Quedan el aviso de creación de tareas, `AUTOPAD` (solo con autopad) y los registros limitados `DMA VIF0:` / `VIF0:`.
- **Siguiente**: ese vídeo no se salta (el salto con START exige estado de arranque ≥ 13 y aquí el arranque sigue en 3): el reproductor transmite el vídeo entero en negro y la partida queda esperando (bucle `0x24b10c`).

## VCALLMS de NEW GAME: microprograma VU0 localizado (cadena VIF0 0x274c50), usa memoria de datos VU0 (2026-11-27 14:20), log `6_logs/ppsspp/AS_2026-11-27_1420_vif0_cadena_microcodigo.log`

- `fn_163d5c`: `vf1 = [a0]`; `VCALLMS 0`; resultado en vf26/vf27/vf28 → `[a2+0/16/32]`, `[a2+48] = [a1]` con w = 1.0: rotación (vf1) + traslación → matriz 4x4.
- Registro nuevo en el núcleo (`hle_mmio.c`, solo diagnóstico): `DMA VIF0: mode 1 madr 00000000 qwc 0 tadr 00274c50` = el único envío por VIF0 antes del fallo; la cadena en 0x274c50 sube el microcódigo (113 instrucciones; MPG 0x4a710000 en 0x274d84).
- `python -m ps2rc.vu.micro_gen --elf SLPS_251.05 --chain 0x274c50 --entries 0x0` (el traductor VU0 micro → C de PS2RC, pensado como generador del pack: `[convert] generators` kind "python") **lo rechaza**: `0x004: LQ not supported`. El programa lee coeficientes de la memoria de datos VU0 (LQ), usa `fmand`/`ibeq` y un salto calculado (`jr vi03`); parece seno/coseno por polinomios + composición de la matriz. `R5900VU0` (runtime) no tiene memoria de datos.
- Opciones: (A) memoria de datos VU0 en el runtime + `UNPACK` de VIF0 en `hle_mmio.c` + LQ/SQ en `micro_gen` (general, para todos los VCALLMS); (B) HLE en C de `fn_163d5c` con sinf/cosf (rápido, aproximado, uno por cada VCALLMS).

## NEW GAME carga la partida; nuevo alto: VCALLMS (microsubrutina VU0) (2026-11-27 13:40), log `6_logs/ppsspp/AR_2026-11-27_1340_newgame_carga_partida_vcallms.log`

- Causa del "reinicio" tras confirmar NEW GAME (sección siguiente): **no era el juego**. `0x1000c8` es una función real justo detrás de crt0 (`sp -= 16; jal 0x106a40` = prepara dos búferes; `v0 = 0`) que la detección de funciones de PS2RC no encontró; al llamarla, el alias de nop del núcleo ("call target 001000c8 is inside the nop padding of fn_00100000 - entered there") ejecutaba **fn_00100000 = crt0** → SetupThread, reinicio del IOP y la inicialización `fn_1091xx`, que siempre pone el estado de arranque a 0 (0x109238) = título. `main` (0x100438) nunca retorna (bucle sobre la máquina de estados 0x109580) y `_ExecPS2` habría sido un error explícito.
- Arreglo: `pack_main.c` `ctor_1000c8` (llama a 0x106a40 conservando `ra`, `v0 = 0`) servido por `hle_pack_dispatch_miss` (parche 7) antes del alias de nop.
- Máquina de estados (0x486a20): 13 = vídeo, pasa a 14 con cualquier botón mantenido (`[0x2c2024]`); 14 → `0x2b834c = 3`; 0 = carga dktitle.x.
- **Resultado (prueba limpia, 0 entradas reales)**: tras la confirmación (VBlank 1700), estado 3 sin reinicio y **carga de la partida**: 30 lecturas nuevas de KINGDOM.IMG (lsn 72906, 35935, 72914 n 615, 429228-429290, 488557 n 323, 436352/436512 n 791 → 0xfe0000, 551808-552201 → 0x720000-0x7d2c00, 557164/557180 → 0x6a0000).
- **Nuevo alto** (frame ~1998): `FATAL: VCALLMS at 00163d60: VU0 micro subroutine at VU0 address 0000 (VU0 micro mode is not emulated)`, ra 0x165ebc. El juego usa microprogramas de la VU0 (probablemente geometría del escenario). Siguiente: ver qué microprograma sube a la micromemoria de la VU0 (dirección 0) y si se puede hacer HLE en C (como el traductor VU0 macro) o hace falta un intérprete de microcódigo VU0.

## NEW GAME: tras confirmar, el programa entero se reinicia y vuelve al título (2026-11-27 13:10), log `6_logs/ppsspp/AQ_2026-11-27_1310_newgame_reinicio_crt0_limpio.log`

- Prueba limpia (`-Autopad "1250 2000 10;1400 0008 10;1550 2000 10;1700 2000 10"`, 0 líneas `pad: buttons` = ninguna entrada real de PPSSPP). Nota: las líneas `pad: buttons XXXX` del log son entrada **real** del teclado/mando del PC en PPSSPP; en la prueba anterior (13:00) el usuario pulsó teclas y la contaminó.
- Secuencia: CÍRCULO → diálogo de vibración, START → ON, CÍRCULO → «この設定でいいですか? はい», CÍRCULO (VBlank 1700) → `boot_state_step` (0x10a0e0, encola una tarea) en el frame 1900 → `AddDmacHandler` ch1/ch2 → llamada a 0x1000c8 (constructor estático de crt0: `fn_106a40`, búferes) → **crt0 otra vez** (`SetupThread`, `SetupHeap`, `sceSifRebootIop`, módulos IOP) → estado de arranque 3 (frame 1894, conservado: 0x2b8330 está en .data, crt0 solo borra .bss 0x48db00-0x66f018) → **estado 0** (carga dktitle.x = título) → ciclo de demostración normal.
- Estados de arranque (tabla 0x486a20): 0 = carga dktitle.x (título); 1/3/5/7 = mismo manejador de espera 0x10983c; 11/12/13/14 = vídeo (dkmovie.x). No se ha encontrado quién salta a crt0 (ningún `j`/`jal` a 0x100008; ningún `LoadExecPS2`/`ExecPS2` en el log) ni qué escribe el 0 tras el reinicio (las escrituras a 0x2b8330 son por puntero, `s1 - 31952`).
- Falta una referencia: no hay log de PCSX2 que llegue a NEW GAME (`6_logs/pcsx2/emulog_kh_fastboot_20261126.txt` solo cubre el arranque). Siguiente: capturar en PCSX2 un log hasta empezar partida (¿hay también un reinicio / segundo `cdvdLoadElf`?) y, si no lo hay, trazar el camino de NEW GAME en dktitle.x (qué estado pide al confirmar).

## Vídeos saltados con START: ciclo título → vídeo → título sin FATAL y a tiempo real (2026-11-27 12:30), log `6_logs/ppsspp/AP_2026-11-27_1230_videos_saltados_con_start.log`

- Sin IPU (decodificador MPEG) no hay imagen de vídeo. Tres piezas en el pack:
  1. `gt_report` (`MOVIE_SKIP 1`): mientras dkmovie.x está cargado, `0x663a48 = 1` / `0x663a4c = 0` = "vídeo terminado" para el bucle de arranque del reproductor (0xf22680 vía `fn_f220a8`; el reproductor pone -1/-1 mientras espera datos). Basta para pasar del estado de arranque 12 al 13.
  2. `trapset.txt`: 16 funciones de dkmovie.x (`ov2_fn_*`) que programan la IPU (0x10002000/0x10002010) y los DMA 3/4/8/9. Sin el modelo MMIO sus escrituras caían en RAM y el reproductor esperaba para siempre el bit STR de `D3_CHCR` (0xf24178). `prepare_gen` también aplica el trap set a las unidades de overlays (trap set 139 funciones). Con ello el reproductor transmite el vídeo entero (DMA fromIPU 3674 / toIPU 1837), en negro.
  3. `movie_skip_buttons()` en `dbc_update`: con dkmovie.x cargado y estado de arranque ≥ 13, START pulsado 4 VBlank de cada 30 (el botón de salto del propio juego).
- **Resultado (420 s sin pulsaciones)**: estado 13 → 14 en 4 VBlank → estados 0/1 = **vuelve a la pantalla de título** (frame 6000 correcto); a los ~140 s de juego vuelve a cargar el vídeo (estados 11/12) y se repite el ciclo de demostración. **Sin FATAL, a tiempo real** (frame 21 002 a los 421 s).
- Pendiente: el reinicio del arranque tras confirmar NEW GAME (frame 2000 en la prueba con pulsaciones) y comprobar si NEW GAME también pasa por un vídeo (el salto con START valdría igual).

## Planificador de tareas del juego con corrutinas del host: dkmovie.x sin FATAL, juego a tiempo real (2026-11-27 11:40), log `6_logs/ppsspp/AO_2026-11-27_1140_tareas_corrutinas_dkmovie_sin_fatal.log`

- Biblioteca de tareas cooperativas del ELF (0x247d88-0x24b080) leída entera: `0x24ab00` crea una tarea (entrada = trampolín `0x24ab9c`, que lee a0-a3 de `0(t1)` y salta a `s0`; al volver va a `0x24abbc` = `+176 = 0`); `0x24abe0` = planificador (16 prioridades por `+32`, espera `+784`, carga s0-s7/ra/sp `+192` y salta; `t1` = tarea); `0x24ae78` = `yield(frames)` (guarda registros, `+784 = frames`, `+768 = 0`, sigue con la siguiente); al acabar vuelve el contexto del llamador y `v0` = tareas recorridas.
- `pack_main.c`: `HOOK(0024abe0, task_sched_run)` y `task_yield`: una corrutina del host (`hle_plat_ctx_make/swap`, pila de 64 KB) por tarea; los registros guest de la tarea y del llamador se guardan y restauran alrededor de cada cambio; primer arranque con los registros del llamador + s0-s7, sp, ra = entrada, a0 = t1 = tarea.
- `0x24ae78` no es función en la traducción (solo la llaman los overlays: 15 `jal` en dktitle.x, 4 en dkmovie.x), así que `hooks.def` no lo acepta. Cambio en el núcleo de PS2RC (**parche 7**, `2_ps2rc_cambios/PS2RC_changes_7_pack_dispatch_miss.patch`): gancho débil `hle_pack_dispatch_miss(ov, addr)` consultado por `rt_fatal("dispatch")` antes de los alias de nop (primera versión: después, y el alias de nop ejecutaba el `yield` original, que en C no cede: el reproductor quedaba en un bucle activo a ~0,5 VBlank/s).
- **Resultado (320 s sin pulsaciones)**: dkmovie.x carga (frame 3957), la tarea de vídeo arranca, lee el primer sector del vídeo (`lsn 559650 n 1 -> 013fef80`) y cede con normalidad (6024 vueltas del planificador, 12 048 yields); **sin FATAL** y el juego a **tiempo real** (vtime = tiempo real, frame 16 007 a los 321 s). Título igual (frame 1200, mismos 130 080 píxeles). Diagnóstico que queda en el log: `TASK_HLE:` cada 8 VBlank.
- **Nuevo alto**: pantalla en negro durante el vídeo y ninguna lectura de disco más. Los flags del reproductor (`0x663a48` / `0x663a4c`) quedan en `0xffffffff` y la tarea solo cede: falta la decodificación MPEG por hardware (IPU, canales DMA 3/4), que PS2RC no emula. Siguiente: decidir entre un HLE de la IPU (decodificar MPEG-2 en la PSP) o saltar los vídeos (marcar el vídeo como terminado para que el juego siga).

## dkmovie.x: causa raíz = cambio de contexto cooperativo del juego (0x24abe0) (2026-11-27 11:00), log `6_logs/ppsspp/AN_2026-11-27_1100_dkmovie_cambio_contexto_corrutinas.log`

- Trazas nuevas: `hle_pack_trace` en `pack_main.c` (flag 16 de `TRACE`/`TRACE_OV` en `hooks.def`: líneas `SPT:` con sp/s0/ra/a0-a2 a la entrada y salida). Secuencia verificada: `file_load_request` carga dkmovie.x → `file_queue_add(…, 0xf20140)` → `slot_alloc(15)` = 0x13a0000 → `ov2 0xf20140` → `gs_packet_send` (sp 0x1fffcd0, s0 0xf30000: bien) → `movie_start` 0xf27960 (s0 0xf281f8: bien) → `mark_alloc(0x20f0, 16)` = 0x700020f0 (scratchpad) → `movie_open` 0xf23160 (bien) → `jalr` a `[[0xf281e8]]` → **sale con sp 0x13b0340, s0 0, ra 0** → `movie_start` vuelve a 0 → FATAL en el segundo `jalr` (ra 0xf201e0).
- `[0xf281e8]` = objeto de `fn_248340(2, buf, 0)` (biblioteca de vídeo/tareas del ELF, 0x247d88-0x24b080); su campo 0 = `0x2480d8` → `fn_247fe8(2)` → **`fn_24abe0`: cambio de contexto cooperativo**: guarda s0-s7, ra, sp, s8, gp, k1 y f0-f31 de la tarea actual en `[0x463d30]` (`sq`), limpia 512 bytes de la pila de la nueva (`[0x463d34]`) y carga los registros de `[0x463d2c]` (sp de la tarea de vídeo en el hueco 15).
- En PS2 basta con cambiar sp; en el C de PS2RC el cambio de `sp` no cambia la pila de C del host, así que `fn_24abe0` "vuelve" al llamador con los registros de la otra tarea. No es un fallo de datos ni de la traducción instrucción a instrucción: es la limitación de la recompilación estática con corrutinas propias del juego (lo mismo que `fn_24b050`, otro cambio de pila).
- Arreglo propuesto: HOOK de la biblioteca de tareas (al menos `0x24abe0`, y el arranque de tarea / vuelta) con corrutinas del host (`hle_plat_ctx_*` de `hle_sched.c`, las mismas que usan los hilos del juego), una por tarea, con su pila guest y su propia pila de C. Hay que leer antes la biblioteca completa (creación 0x248340, cambio 0x247fe8/0x24abe0, carga del contexto nuevo tras 0x24acf4 y salida de tarea).

## dkmovie.x: el fallo es `s0` perdido en una pila del hueco 15, no la tabla (2026-11-27 10:10), log `6_logs/ppsspp/AM_2026-11-27_1010_dkmovie_s0_pila_hueco15.log`

- Sin pulsaciones, el estado de arranque 11 carga `dkmovie.x` (reproductor MPEG/IPU: tablas zigzag/cuantización en 0xf28160) y `ov2_fn_00f20140` hace `lw v0,16(s0)` / `jalr` con `s0` = 0xf281f8 (estructura con punteros a función en +12/+16; en el archivo +16 = 0xf27960). En el fallo **`s0 = 0`** y el destino varía entre ejecuciones (0x3f800000 en una, 0x00000000 en otra): se lee basura de la RAM baja.
- Descartado: (1) la tabla no cambia (vigilancia `OVW:` en `pack_main.c` desde la carga hasta el fallo: sin cambios); (2) la traducción de PS2RC de `ov2_fn_00f20140`, de su `switch` de entrada (tabla 0xf28280, comando 3 = leer un halfword) y de `fn_00110ee8` (`a0 = 3; j 0xf20000`) / `fn_00106948` es correcta; (3) `dktitle.x` no escribe en 0xf26700-0xf28400; (4) la lectura del overlay es completa (lsn 96787, 17 sectores).
- Lo que queda: `s0` se restaura desde la pila (`sp = 0x13b0360`, fuera de la pila del hilo 1, 0x1fe0000-0x2000000). 0x13b0360 está en el **hueco 15** del asignador fijo `fn_155ed8(n)` = 0xfe0000 + n·0x40000 (traza `slot_alloc`), que es justo el que pide `dkmovie.x` para su área de trabajo (`fn_f20360` → slot 15 = 0x13a0000; + `fn_248318(2)` ≈ 0x20c40 bytes de contexto, y luego hasta 5 MB de vídeo). Hipótesis: la inicialización de `dkmovie.x` escribe su área de trabajo encima de la pila en uso. Corrutinas vistas: `dktitle.x` usa pila en 0xba0000 (128 KB) y `dkmovie.x` una de 4 KB dentro de su estructura ([0xf281e4] + 4336); ninguna es 0x13b0360. La traza `coroutine_call` (0x24b050) no registró ninguna llamada, así que no se sabe quién pone `sp` en el hueco 15.
- Siguiente: averiguar quién deja `sp` en 0x13a0000-0x13e0000 (traza del hilo 1 / cambios de `sp` en los ganchos de llamada indirecta, o un `TRACE` de más funciones con salida completa) y comparar con PCSX2 dónde está `sp` cuando se carga `dkmovie.x`.

## Subidas rápidas: título a ~27 VBlank/s; nuevo alto en dkmovie.x (2026-11-27 09:40), log `6_logs/ppsspp/AL_2026-11-27_0940_subidas_rapidas_dkmovie_fatal.log`

- `hle_gs.c` (`xfer_qword`): con el direccionamiento del pack, dentro de un bloque una fila de 16 téxeles T8 o 32 téxeles T4 son 16 bytes contiguos, y los píxeles CT32 x, x+1 (x par) son palabras adyacentes. Un qword alineado se copia entero (`memcpy`) en vez de téxel a téxel con `put_pixel`; bordes y CT24/T8H/T4HL/T4HH siguen por la ruta anterior.
- **Resultado (mismas pulsaciones)**: el título pasa de ~7,3 a **~27 VBlank por segundo real** (frame 3566 a los 97,7 s; antes 1526). `image uploads` 103 s para 80 000 subidas (antes 257 s para 43 000). Imagen y secuencia NEW GAME iguales (frames 1492, 1742); sigue el reinicio del arranque en el frame 2000 tras confirmar.
- **Nuevo alto** (no causado por las subidas: el juego llega más lejos que nunca, 119 s de tiempo de juego): tras el título sin pulsaciones, estados de arranque 11 y 12 cargan **`dkmovie.x`** (overlay 2, frame 5960) y `FATAL: JALR/indirect jump to unknown guest address 3f800000` con `ra 00f201e0` (dentro del overlay; 0x3f800000 = 1.0f usado como dirección). Antes, `hot loops 00262c40 100%` (sceGsSyncPath) unos 20 s. Siguiente: revisar la llamada indirecta en dkmovie.x cerca de 0xf201d8.

## Título ~2,9 veces más rápido: sin vaciados ni redecodificaciones (2026-11-27 09:30), log `6_logs/ppsspp/AK_2026-11-27_0930_titulo_sin_vaciados_hash_gs.log`

- Medido (traza `GE: decode #`): el título usa por frame ~11 texturas declaradas 512x512 (T4 128 KB, T8 256 KB, una CT32 de 1 MB) ≈ 3,2 MB; con un pool de 2 MB la caché se vaciaba en cada frame (668 vaciados en 200 s, 1141 MB decodificados).
- Pool de texturas en su propia reserva, el mayor de 6/4/3/2 MB disponible (en PPSSPP: **4 MB**; una sola reserva de 7,5 MB fallaba con `800200d9` y la GE quedaba desactivada). Resultado: 0 vaciados.
- El juego reutiliza la misma memoria GS para texturas distintas dentro de un frame (solo 1415 de 43 280 subidas coinciden con la anterior en el mismo sitio), así que las texturas se marcaban sucias en cada frame aunque volvieran los mismos bytes. Ahora cada entrada guarda un hash de sus bloques GS crudos (téxeles + CLUT, lectura lineal): si coincide, se reutiliza sin decodificar (22 297 veces en la prueba). Además, `hle_gs.c` no marca sucia una subida idéntica a la anterior en el mismo sitio.
- **Resultado (320 s, mismas pulsaciones)**: en el título, ~7,3 VBlank por segundo real (antes ~2,5); decodificaciones 16 s (antes 207 s); 35 decodificaciones en total. Imagen y secuencia NEW GAME iguales que antes (frames 1492, 1742). Ahora el coste está en las subidas (`image uploads` 257 s de 321): siguiente objetivo.

## NEW GAME: diálogo de vibración; al confirmar el juego reinicia el arranque (2026-11-27 08:05), log `6_logs/ppsspp/AJ_2026-11-27_0805_newgame_vibracion_clut_ge.log`

- Mapeo de botones comprobado en el código del juego: el lector (`0x11f558`, tras `scePad2Read` 0x265500) hace `~(d[0] | d[1] << 8)` sin reordenar y `fn_11f388` guarda +4 mantenidos / +8 recién pulsados (estructura en 0x2c2020, 112 bytes por mando). El juego compara el orden crudo del DS2: d-pad `& 0xf0` (0x2489fc), START `& 0x8` (0x11418c). **El mapeo del pack ya era correcto** (0x0008 START, 0x0010 ARRIBA, 0x0040 ABAJO, 0x2000 CÍRCULO, 0x4000 CRUZ). Solo estaba mal el orden de las presiones (ARRIBA/ABAJO cambiados en `pm[]`): corregido.
- Nueva traza `AUTOPAD: VBlank N game pad 0 pressed X held Y` (lo que el juego lee) y volcado de frame 40 VBlank después de cada pulsación guionizada.
- Prueba (`-Autopad "1250 0040 10;1350 0010 10;1450 2000 10;1600 0008 10;1700 2000 10;1800 2000 10"`): ABAJO → cursor en LOAD (frame 1292), ARRIBA → NEW GAME, **CÍRCULO entra en NEW GAME: diálogo de vibración ON/OFF** (1492), confirmación «はい» (1742), y tras el último CÍRCULO vuelve el menú del título (1842) y en el **frame 2000 el juego reinicia el arranque** (`boot_state_step`, vuelve a leer SYSTEM.CNF, KINGDOM.IDX, dktitle.x, lsn 39234/26412/262224-262405). Esas lecturas de disco **no son nuevas**: también ocurren antes del título en el arranque normal (también en el log AI). Siguiente: averiguar qué espera la ruta de NEW GAME (probablemente otro overlay o carga) en lugar de reiniciar.
- `probar_eboot.ps1`: try/finally (también con Ctrl+C), espera a que PPSSPP termine, borra con reintentos y avisa si queda; borra también un `autopad.txt` residual al empezar. Verificado: no queda `autopad.txt` tras 3 pruebas.
- Renderer: T4/T8/T8H/T4HL/T4HH se decodifican a índices con la CLUT cargada en la GE (`sceGuClutLoad`, T8/T4); una textura sobrescrita por una subida se redecodifica y, si sale idéntica, se conserva la copia anterior. Imagen correcta, pero **la velocidad del título no mejoró** (~2,5 VBlank/s reales): el informe da 261 s de 422 en decodificaciones (11 573) con solo 2 "stale" → no es invalidación, son vaciados del pool/caché (texturas grandes 8888 de 512x512 = 1 MB en un pool de 2 MB). Siguiente: medir vaciados y no decodificar todo el TW×TH (solo el área usada) o un pool mayor.
- Aviso: `python -m ps2rc.convert` (sin `--restart`) vacía `Output\PS2RC_SLPS25105\disc`; hay que rehacer el hardlink `disc\KINGDOM.IMG` (`mklink /H ... C:\KH\king.iso`).

## Botones en el menú del título (2026-11-27 03:40), log `6_logs/ppsspp/AI_2026-11-27_0340_titulo_botones_autopad.log`

- Entrada guionizada para pruebas: `umd0:/autopad.txt` (líneas `VBlank botones_hex duración`, bits PS2 activos a nivel alto: 0x0008 START, 0x2000 CÍRCULO, 0x4000 CRUZ) combinada con `hle_plat_pad_read` en `dbc_update`. `probar_eboot.ps1 -Autopad "1300 2000 8;..."`.
- Prueba (240 s, pulsaciones CÍRCULO en 1300/1420/1660/1780 y START en 1540): el **cursor del menú se movió de NEW GAME a LOAD** (frame 1500) → los botones llegan al juego. Ninguna pulsación entró en una opción: probablemente el orden de bits de los datos de scePad2 no es el de libpad (falta el mapeo exacto). Lecturas nuevas de disco tras el título (lsn 39234, 26412, 262224-262405).
- Pendiente: (1) mapeo correcto de botones de DBCMAN/scePad2 (confirmar con PCSX2 qué bit es CÍRCULO/START) y entrar en NEW GAME; (2) velocidad del título (~7,5 fps): CLUT por hardware de la GE para T4/T8 y no decodificar texturas sin cambios; (3) `probar_eboot.ps1` no borró `autopad.txt` al terminar en esta prueba (se borró a mano): revisar.

## PANTALLA DE TÍTULO DE KINGDOM HEARTS EN PPSSPP (2026-11-27 03:10), log `6_logs/ppsspp/AH_2026-11-27_0310_pantalla_titulo.log`

- Frame 1200 (≈ 25 s de tiempo de juego, 119 s reales): **pantalla de título** completa: logo "Disney ♥ Squaresoft / KINGDOM HEARTS / キングダム ハーツ", Sora, "DEVELOPED BY SQUARESOFT" y el menú **NEW GAME / LOAD / INSTALL** (cursor en NEW GAME). Igual que PCSX2. Captura fuera del repo: `pcsx2_capturas/port/2026-11-27_pantalla_titulo.png`.
- Velocidad: perfil por partes del renderer (`GS: host time ms` en el informe, con `sceKernelGetSystemTimeLow`). La decodificación de texturas era el 60 % del tiempo (~85 ms por textura con `tex_fetch` por téxel). Nuevo `ge_decode` con un bucle por formato y la CLUT leída una vez: **~20 ms por textura**. Invalidación selectiva de la caché de texturas por rangos de bloques GS con generación (las subidas solo descartan lo que solapan).
- La pantalla de título vuelve a subir sus texturas cada frame (6491 subidas, 18,7 M qwords en 120 s): ahora el coste está en subidas (36 s) y decodificaciones (64 s) de 119 s → unos 10 fps en el título. Siguiente mejora de velocidad: no decodificar a 8888 (usar CLUT de la GE para T4/T8) y subir/decodificar solo lo que cambia.

## RENDERER EN LA GPU DE LA PSP (sceGu): ~25 fps (2026-11-27 02:15), log `6_logs/ppsspp/AG_2026-11-27_0215_ge_sceGu_25fps_copyright.log`

- `1_pack/SLPS-25105_v1.01/src/hle_gs_ge.h` (incluido por `hle_gs.c`, `GS_USE_GE 1`; el GS por software queda de respaldo):
  cada framebuffer GS (FBP) → superficie VRAM 512x272 8888 (3); escala 512x448 → 480x272; primitivas en modo 2D (sprites, triángulos, puntos, líneas); color/alfa PS2 x2; mezclas ALPHA comunes; alpha test; scissor; FBMSK → pixel mask; texturas decodificadas a 8888 desde la memoria GS (`tex_fetch`) en una caché de 2 MB que se vacía con cada subida; textura = framebuffer → su superficie VRAM. Una lista por frame, cerrada y sincronizada en VBlank, que muestra la superficie de DISPFB.
- Volcados: PPSSPP con renderer por hardware no copia el framebuffer a la VRAM emulada → leer VRAM desde la CPU da ceros. El volcado pide la copia a la GE (`sceGuCopyImage` a RAM).
- **Resultado (40 s): 993 frames (~25 fps, antes ~3,6)**, 33 033 primitivas, 215 decodificaciones de textura (1025 aciertos), 0 mezclas sin traducir, 458 subidas (1,28 M qwords). Frames: **logo Disney Interactive** (120), **logo Squaresoft** (420) y **pantalla de copyright** (900: © 2002 Disney, Tarzan, Touchstone, Square). Capturas fuera del repo: `pcsx2_capturas/port/2026-11-27_ge_frame_*.png`.
- Diferencias con PCSX2: en los logos el fondo sale blanco con un recuadro gris (PCSX2: todo gris); línea negra en el borde inferior (redondeo de escala/scissor).
- Acceso directo del Escritorio `Kingdom Hearts PSP (PPSSPP).lnk` → PPSSPP con `Output\PS2RC_SLPS25105\EBOOT.PBP` (`3_scripts/ppsspp/crear_acceso_directo.ps1`). `probar_eboot.ps1`: `-Dir`, `-MaxSeconds` temporal, restaura `ps2rc.cfg` y no cierra un PPSSPP abierto por el usuario.

## LOGOS DE DISNEY INTERACTIVE Y SQUARESOFT EN PPSSPP (2026-11-27 01:30), log `6_logs/ppsspp/AF_2026-11-27_0130_logo_disney_squaresoft.log`

- **KINGDOM.IDX** descifrado (`3_scripts/analisis/kh_idx.py`): 3584 entradas `{hash, flags, lsn, size}` ordenadas por hash; LSN físico = lsn + 282; hash del juego (`fn_0011ff40`): `h = (h << 1) ^ ((c << 16) % 0x11021)` por byte con signo. Verificado: dktitle.x → lsn 96804 (el mismo que leyó el juego).
- Overlays en el ELF: dktitle.x, dkmovie.x, gb.x, wm.x, xl_limit.x, xs_dh_break.x. Los de flag 0 son MIPS en bruto cargados en **0xF20000**; gb.x / wm.x (flag 1) parecen comprimidos: fuera por ahora.
- PS2RC: esquema de overlay **raw** (parche 6). Pack: `[overlays] scheme = "raw"`, load 0xF20000, window 0xF20000-0xF80000, files/lsn/size; `translate.overlays = true`. Traducidos: dktitle.x (ov1) 70 funciones / 1 stub, dkmovie.x (ov2) 123 / 3, xl_limit.x (ov3) 78 / 0, xs_dh_break.x (ov4) 39 / 6.
- Runtime (`pack_main.c`): registra `rc_overlay_lookup[1..4]` y la ventana; `sceCdRead` del primer sector de un overlay en 0xF20000 lo activa → `MILESTONE overlay dktitle.x loaded (id 1, translated)` (frame 9).
- **Resultado**: frames 30-330 = **logo de Disney Interactive** (fondo gris claro, logo rojo, igual que PCSX2); frame 360 = **logo de Squaresoft**. Sin FATAL. Capturas fuera del repo (contenido del juego): `Downloads/PS2_handoff_repo/pcsx2_capturas/port/2026-11-27_logo_*.png`.
- Defectos visibles: una línea gris horizontal en y≈182 (líneas sin implementar o mezcla de los dos circuitos). Rendimiento: 361 frames en 100 s (GS por software, ~3,6 fps).

## dktitle.x se carga: es un OVERLAY de código (2026-11-27 00:30), log `6_logs/ppsspp/AE_2026-11-27_0030_dktitle_x_cargado_overlay.log`

- Renderer: ruta rápida para sprites sin textura (`fill_sprite`); volcado de frames cada 30. Aun así el GS por software da ~4,6 fps (sprites texturizados de pantalla completa).
- Registro de la **máquina de estados del arranque** del juego (`fn_00109580`, `switch` sobre la palabra 0x2b8330; tabla de saltos en 0x486a20): se quedaba en el **estado 1**.
- Estado 0 encola con `fn_00120590` la carga de **`dktitle.x`** a 0xf20000 (cola de ficheros del juego). Trazas `TRACE` (hooks.def, flag 9): `file_loaded_callback` (0x1204c0) devolvía 8 ("esperando") cada frame y no había más `sceCdRead`.
- La espera: `fn_00146b18` → `fn_001ee090` lee el **contador de peticiones de sonido pendientes en 0x639880**. El juego lo incrementa al encolar comandos (`fn_001ee2d8` y otras, lista en 0x62f980, rpc 0x11 fno 30); **ningún código del EE lo decrementa**: lo pone a 0 el IOP del driver de sonido.
- Experimento 1 (limpiarlo también durante el init del sonido): **regresión**, el arranque se queda en el estado 0 con la pantalla apagada (una decisión del estado 0 depende de él).
- Experimento 2 (limpiarlo solo en VBlank y solo con estado de arranque ≥ 1): `SND_HLE: pending-request counter 2 cleared (boot state 1)` → **`sceCdRead lsn 96804 n 13 -> 00f20000`** (dktitle.x leído).
- Nuevo alto: `FATAL: JALR/indirect jump to unknown guest address 00f20000`. **dktitle.x es código** (un overlay) que el juego ejecuta en 0xf20000; PS2RC solo tradujo el ELF principal. Siguiente: declarar los overlays (`.x`) en el pack para que PS2RC los traduzca.

## DualShock 2 aceptado (2026-11-26 22:50), log `6_logs/ppsspp/AC_2026-11-26_2250_mando_ds2_ok_vu0_stub.log`

Protocolo de DBCMAN leído del código del juego (libdbc/libpad2 en 0x264858-0x265a28), implementado en el servidor RPC del pack (`pack_main.c`, `dbc_update` en cada VBlank):
- 0x904 init: `send[1]` = buffer EE (0x669f80) de una **tabla de conexión** de 64 bytes que el IOP copia por DMA: `tabla[socket] == 1` = mando (si no, `fn_00264bf8` devuelve -12).
- 0x901 CreateSocket: `send+40/+44` = dos **registros de 128 bytes** del socket; id del socket en `recv+36`.
- Registro: contador en +124 (el juego usa el más nuevo, `fn_002659a8`), **`[+0] = 1` estado conectado** (`fn_002656c8`; si no, tras 31 sondeos marca "sin mando" = bit 0 de 0x2c1eb8 → pantalla de aviso), `[+4] != 0` (si no `scePad2Read` 0x265500 devuelve -1), `[+2]` longitud, `+28` datos: **botones activos a nivel bajo en d[0..1]** (sin cabecera 0x79), 4 sticks, 12 presiones. Botones de la PSP vía `hle_plat_pad_read`.
- 0x91a perfil de botones: `recv+8` = 4, `recv+12` = 0xFFFFFFFF, `recv+140` = 0.
- Resultado: el juego pide el perfil (0x91a) y **sale de la pantalla de aviso**. Los dos circuitos de vídeo: circuito 2 = imagen principal (DISPFB2 0x9000, 640x448 CT24), circuito 1 = capa de 128 líneas.
- Nuevo alto: `unsupported (stubbed) guest function 00263bd0` = **sceVu0Normalize** (`vsqrt`/`vdiv`, 157 llamadas).

## Traductor VU0: 93 → 8 funciones sin traducir (2026-11-26 23:40), log `6_logs/ppsspp/AD_2026-11-26_2340_vu0_traducido_sin_fatal.log`

- `main: 6857 translated, 8 stubbed (2903 guest insns)`. Quedan: `vmfir.w` 2, `pdivw` 2, `bc2f`, `ppach`, `mfps`, `mtps`.
- En PPSSPP (40 s): **sin FATAL**, 893 DMA GIF, 4609 sprites, 61 M píxeles, 13 067 accesos MMIO. Pero solo 143 frames presentados: el GS por software es el cuello de botella (~3,5 fps) y el juego llega a ~3 s de tiempo de juego. El frame 120 sale negro (probablemente un fundido).

### Detalle del cambio

PS2RC no traducía DIV/SQRT/RSQRT, FTOI/ITOF, MAX/MINI, OPMULA/OPMSUB ni CLIPW: por eso 93 funciones del juego (17 720 instrucciones) quedaban como stub. Añadidas en `ps2rc/vu/macro.py` (generación de C, estado de carriles limpios, `vf_writes`) y `runtime/r5900_rt.h` (helpers `vu0_div/sqrt/rsqrt/ftoi/itof/minmax/opm/clipw`, semántica de PCSX2 sin flags). Siguen sin soporte: `bc2f/bc2t`, `mfps/mtps/mtpc` (con HLE donde hace falta) y el modo vfloc.

## PRIMERA IMAGEN REAL DEL JUEGO (2026-11-26 22:15), log `6_logs/ppsspp/AB_2026-11-26_2215_primera_imagen.log`

- Renderer: `1_pack/SLPS-25105_v1.01/src/hle_gs.c`, **GS por software** (no usa la GE de la PSP todavía):
  memoria local de 4 MB (reservada con `sceKernelAllocPartitionMemory`: el heap de newlib no da 4 MB) con el direccionamiento real de PSMCT32/24 (tablas de bloque/columna; T4HL/T4HH/T8H encima). PSMT8/PSMT4 con páginas y bloques reales pero orden lineal dentro del bloque (vale porque el juego sube y lee en el mismo formato). Parser GIF con estado entre transferencias; subidas host→local de todos los formatos que usa el juego; punto, triángulo/strip/fan y sprite con UV/STQ, CLUT CT32 CSM1, TFX/TCC, alpha test, ALPHA, scissor, XYOFFSET, FBMSK, contextos 1 y 2. Sin Z, niebla, mipmaps ni líneas.
- Presentación en cada VBlank (`hle_pack_vblank`, gancho nuevo del núcleo): lee PMODE/DISPFB/DISPLAY y escala a 480x272 en VRAM (offset 0x110000). Guarda `gs_frame_NNNN.bmp` junto al EBOOT en los frames 120/300/600/900/1200/1500.
- Antes, el analizador del GIF mostró que el feed recibía **ceros**: fallo `sadr`/`madr` en `hle_mmio.c` (parche 4).
- Resultado (35 s): 249 envíos, 449 GIFtags, 16 subidas, **1074 sprites y 4 tstrips dibujados, 14 M píxeles**, 1827 frames presentados. PMODE 0x66 → 0xff03, DISPFB `0x11b0`.
- **La imagen es una pantalla real del juego**: icono "!" y el texto japonés «コントローラ端子1にアナログコントローラ(DUALSHOCK2)が接続されていません» (no hay un DUALSHOCK 2 conectado en el puerto 1). Captura fuera del repo (contenido del juego): `Downloads/PS2_handoff_repo/pcsx2_capturas/port/`.
- Por qué sale ese aviso: el servidor DBCMAN del pack contesta "éxito" pero no informa de un DualShock 2 conectado. En PCSX2 hay mando y sale el logo de Disney. Siguiente: que el HLE del mando informe de un DS2 y entregue los botones de la PSP.

## Con trap set: el juego manda paquetes GIF (2026-11-26 21:32), log `6_logs/ppsspp/AA_2026-11-26_2132_trapset_gif_dma_activo.log`

- `prepare_gen: trap set 123 functions (2588 accesses trap, 1272 gp/sp-based stay plain)`.
- **`MMIO accesses 3323`** (antes siempre 0), **`DMA kicks: GIF 235 (4246 qw)`**, `interrupt handler calls 2021`, `AddDmacHandler(ch 1/2, 0x121fb8)`.
- Disco: 9 `sceCdRead` de KINGDOM.IMG (lsn 66070, 24800, 157681 n 129, 35080 n 105, 24798, 180727...), 327 sectores, 0 fallos.
- vtime = tiempo real (40 s, frame 2014). El 99 % en el hilo 3 (`0x10bea0`, su bucle principal esperando frame).
- **No hay imagen todavía** porque `hle_gs_gif_feed` (el traductor GS → GPU PSP) no existe en el pack: siguiente fase.

## Tarjeta de memoria OK; causa de "nunca hay imagen": sin trap set (2026-11-26 21:24), log `6_logs/ppsspp/Z_2026-11-26_2124_memcard_ok_dma_sin_mmio.log`

- `scePcStart` (0x26d3e0) HLE vacío: pasa. El driver de sonido recibe fno 0, 39, 15, 30.
- libmc (rpc 0x80000400) mapeada por el comando mcserv de cada función; enlazadas las seguras: 254 Init `0x26d468`, 1 GetInfo `0x26dfe0`, 2 Open `0x26d808`, 3 Close `0x26d978`, 4 Seek `0x26da30`, 5 Read `0x26db98`, 6 Write `0x26dcb8`, 10 Flush `0x26e6f8`, 13 GetDir `0x26e1d8`, y `0x26dea8` = sceMcSync (sin RPC). Sin enlazar (firma dudosa): fno 12, 14, 15, 16, 17, 18, 20, 21, 53. 43 hooks.
- Resultado: `memcard: slot 1 = umd0:/memcard/slot1/ (formatted, ... 8000 KB free)`, nueva lectura `sceCdRead lsn 66070 n 26 -> 01ce0000`. Ningún FATAL; el juego **ejecuta** (336 M back-edges), pero el tiempo virtual va a 1/4 y pasa el 99 % en `fn_00262150` (sceGsSyncPath: sondea D1/D2_CHCR STR) y `fn_002633c8` (sceDmaSync).
- **Causa raíz de que nunca se haya visto imagen:** en la build PSP los accesos `rt_lw/rt_sw` solo enmascaran (`ram + (a & mask)`). Solo las funciones del **trap set** (`build.trapset`) usan los accesos `rtx_*` que llegan al modelo MMIO (`hle_mmio.c`). El pack **no tenía trap set** (`prepare_gen: trap set 0 functions`, todos los logs: `MMIO accesses 0`): toda escritura a DMA/GIF/GS/INTC/timers caía en la RAM baja (0x10009000 & mask = 0x9000), y nunca se lanzaba una transferencia.
- Arreglo (en curso): `1_pack/SLPS-25105_v1.01/trapset.txt` generado por `3_scripts/analisis/make_trapset.py` (80 funciones con constante de hardware + 51 de la zona libdma/libgraph 0x262000-0x264000 = 123) y `trapset = "trapset.txt"` en `pack.toml`. `3_scripts/analisis/dis.py`: desensamblador con el decodificador de PS2RC.

## Disco duro y sonido (2026-11-26 21:00-21:12), logs V, W, X en `6_logs/ppsspp/`

- Con `max_seconds=30` + `verbose=1` en `ps2rc.cfg` (log V): tras el init de fileio, `fn_0025a810` (devctl, fio 23) hace la RPC y luego `WaitSema(13)` (semáforo creado a 0) que solo señalaría la interrupción de fin de RPC del IOP → hilo 1 bloqueado para siempre; solo corre `iReferSemaStatus(4)` del VBlank.
- Las llamadas son sondeos del **disco duro de PS2** (`hdd0:`, `pfs0:`, `hdd:`, `pfs:`, `hdd.irx` en el ELF). HLE "no hay HDD" (-1) en `pack_main.c` para `0x25a810` sceDevctl, `0x25a348` (fio 20), `0x258f10` (fio 26), `0x2590f0`. Igual que PCSX2 (`dev9: unknown dev9 hardware`, ATAD.IRX -200). Log W: `sceDevctl("hdd0:", 4807) -> -1 (no HDD)`.
- Siguiente RPC: **0x11 = driver de sonido SquareSounds (LIBSSL.IRX)**, buffers de 8 KB (send == recv). Servidor silencioso en el pack (acepta, no toca el buffer, registra cada fno). Log X: `SND_HLE: fno 0 ... [00637980 00000000 00639980 00000000]` y el juego sigue.
- Siguiente stub: `0x26d3e0` = **scePcStart** (libpc, `di`/`mtc0 sr`/`mtps`/`mtpc`/`eret`). HLE vacío (en curso).
- 33 hooks.

## Sin errores fatales: el juego queda esperando (2026-11-26 20:50), log `6_logs/ppsspp/U_2026-11-26_2050_fileio_ok_espera_sin_fatal.log`

- Hooks de fileio (28 en total): open/close/read/write/lseek/ioctl/getstat/FsReset + dopen `0x259838`, dclose `0x259900`, dread `0x259a68` (HLE de dread/dclose en el pack; el dopen del núcleo devuelve -2).
- Servidor fileio 0x80000001 en el pack para lo que aún no está enlazado: 255 (init) → 0; otros → se registran como `FIO_HLE` y devuelven -1. Visto: `fno 23` (devctl, `0x25a810`, send 2076 bytes) → -1.
- **Ya no hay ningún FATAL.** El juego corre hasta el final de la prueba (frame 2484 a los 50 s, vtime = tiempo real), pero **no ejecuta código**: los saltos hacia atrás no cambian entre muestras (203 839), así que está bloqueado esperando (semáforo / VBlank / interrupción). El "hot loop" `0x25ce5c` (`SyncDCache`) es solo la última muestra.
- Siguiente: averiguar qué espera (estado de hilos y semáforos) y comparar con PCSX2, que en este punto ya enseña el logo de Disney.
- Pruebas automáticas: `NOSPLASH=1` en `REGENERAR_C_Y_EBOOT.bat` (pasa `--no-splash`) y `3_scripts/ppsspp/probar_eboot.ps1` ya no pulsa teclas ni captura la pantalla (antes podía escribir en las ventanas del usuario).

## Primeros datos de KINGDOM.IMG (2026-11-26 20:43), log `6_logs/ppsspp/T_2026-11-26_2043_kingdom_img_leido_fileio_fatal.log`

- `0x26d448` (stub que paraba el arranque) es **scePcStop** de libpc (`mfps`/`mtps` sobre los contadores de rendimiento, no traducidos). HLE vacío en `pack_main.c` + `HOOK(0026d448, scePcStop)`.
- Resultado: `CD_HLE: sceCdRead lsn 66058 n 12 (KINGDOM.IMG)`, **primera lectura de datos del juego** (servida desde la imagen RAW). 3 lecturas, 41 sectores, 0 fallos.
- Nuevo alto: `unhandled SIF RPC: server 80000001 fno 255` (init de fileio). Las funciones de fileio se identificaron por el comando fio que mandan: 0 open `0x258050`, 1 close `0x2582d8`, 2 read `0x258690`, 3 write `0x258900`, 4 lseek `0x258458`, 5 ioctl `0x258bc0`, 12 getstat `0x259bc0`; `0x258018` = sceFsReset. Se enlazan juntas (en curso).
- Aviso: PS2RC dejó **93 funciones como stub** (17 720 instrucciones) por instrucciones que no traduce: sobre todo macro VU0 (`vitof0` 54, `vdiv` 9, `vftoi0` 8, `vopmula` 7, `vsqrt` 2...), `bc2f`, `mfps`/`mtps`. Aparecerán según el juego las llame.

## Ventana de RAM de 32 MB y KINGDOM.IDX leído (2026-11-26 20:36), log `6_logs/ppsspp/S_2026-11-26_2036_ventana32mb_kingdom_idx_leido.log`

- Servidor SCMD 0x80000593 en `pack_main.c`: `CD_HLE: scmd fno 4 ... -> 0` (GetError).
- **Fallo de memoria encontrado:** la pila del hilo principal está en 0x1FE0000-0x2000000, pero la ventana de RAM en PSP medía 28 MB (0x1BC0000). Las escrituras rápidas en la pila caían fuera de la ventana sobre memoria de la PSP (pudo afectar a todas las pruebas anteriores). Lo destapó `bad guest pointer 01fffce8 (+24)` en el HLE de SearchFile (log R).
- Dos causas: `pack.toml` tenía `ram_end_psp = 0x01C00000` (el valor por defecto de PS2RC es 0x02000000) **y** `hle_psp.c` ignoraba ese valor sin `heap_extra_kb`. Arreglados ambos (`PS2RC_changes_3_window_size.patch`).
- Resultado: `allocate the guest RAM window (32768 KiB ...)`, `free_kb_after_window=12172`. `disc: KINGDOM.IDX served from the raw image (lsn 2428)`, `sceCdRead lsn 2428 n 28 (KINGDOM.IDX)`: 57 344 bytes, **igual que PCSX2** (`KINGDOM.IDX;1 len = 57344`).
- Nuevo alto: `unsupported (stubbed) guest function 0026d448` (PS2RC no tradujo sus instrucciones VU0/COP0/MMI), llamada desde 0x11fb88.

## Primera lectura real del disco (2026-11-26 20:22), log `6_logs/ppsspp/Q_2026-11-26_2022_cdread_ok_scmd4_fatal.log`

- Pasos previos verificados (logs O, P): `HOOK(00266cd8, sceCdDiskReady)` y `HOOK(00266270, sceCdLayerSearchFile)` (es sceCdSearchFile(fp, name); el HLE ignora la capa).
- **PS2RC no tiene HLE de `sceCdRead`** (su ruta de disco es fileio). Nuevo en `pack_main.c`: `HLE_SCE(sceCdRead)` síncrono con `hle_disc_read_lsn`, + `HOOK(00266f98, sceCdRead)`, `HOOK(00266778, sceCdSync)`, `HOOK(00257228, sceSifCheckStatRpc)`, y servidor NCMD 0x80000595 (contesta 0).
- El conversor no extrae archivos sueltos a `disc/` (solo el hardlink KINGDOM.IMG), así que la primera lectura fallaba. Arreglo en `hle_disc.c` (parche incremental `2_ps2rc_cambios/PS2RC_changes_2_disc_raw.patch`): `disc: raw image ... added at lsn 0`, `disc: SYSTEM.CNF served from the raw image (lsn 282)`, `CD_HLE: sceCdRead lsn 282 n 1 (SYSTEM.CNF)`, `0 failed`.
- Nuevo alto: `server 80000593 fno 4` (S-command GetError). En curso: servidor SCMD en el pack (3 GetDiskType → 0x14, 4 GetError → 0, resto → 1).
- 16 hooks en `hooks.def`.

## libpad2/DBCMAN superado (2026-11-26 20:05), log `6_logs/ppsspp/N_2026-11-26_2005_dbc_ok_diskready_fatal.log`

- **Corrección importante:** el `src/` del pack (`pack_main.c`, `hle_gs.c`) estaba en `games/src` y no en `games/SLPS-25105_v1.01/src`, así que **nunca se compiló en ningún build**. `hle_gs_gif_feed` (símbolo débil en hle_mmio.c) siempre fue nulo: el envío GIF→GS que se daba por "compilado" **nunca se ejecutó**. Esos dos archivos además no servían: `pack_main.c` no compilaba (`hle_ok` sin declarar, sin includes) y `hle_gs.c` escribía en 0x88000, que no es VRAM de PSP.
- `1_pack/SLPS-25105_v1.01/src/pack_main.c` nuevo: servidor RPC para DBCMAN (0x80000900 y 0x8000091b) que contesta éxito y versión 0x200 a fno 0x963 (`sceDbcInit` 0x2648b0 exige `(v >> 8) == 2`). Registra cada comando nuevo como `DBC_HLE:`. `hle_gs.c` se retira hasta la fase gráfica.
- Resultado: `DBC_HLE: fno 80000963`, `80000904`, `80000901` (CreateSocket 3, 1). El juego crea su hilo del mando (entrada 0x24a188, prio 1).
- Nuevo alto: `unhandled SIF RPC: server 8000059a fno 0` (cdvdfsv DiskReady) en `fn_00266cd8(1)` → se enlaza `HOOK(00266cd8, sceCdDiskReady)`.
- Límite: el servidor DBC no lee el mando real; habrá que conectar las lecturas (0x91a/0x91b) a los botones de PSP.

## Carga de IRX igual que en PCSX2 (2026-11-26 19:59), log `6_logs/ppsspp/M_2026-11-26_1959_irx_cargados_pad2_fatal.log`

- `HLE_SCE(sceCdInitEeCB)` nuevo (PS2RC_changes.patch, `2_ps2rc_cambios/actual/hle/core/hle_sce.c`) + `HOOK(00265ec8)`: el hilo 4 ya no se crea.
- `HOOK(0025b5c8, _sceSifLoadModule)`: el cargador del juego `fn_00120820` → `0025b7f0` (sceSifLoadModule) → `0025b5c8(path, argc, argv, &res, mode)`. (Primero se probó `0025afb8` y era incorrecto: solo tiene 4 argumentos.)
- Resultado: `IOP module load:` SIO2MAN, SIO2D, DBCMAN, DS2O, DS2O, **en el mismo orden que PCSX2** (`6_logs/pcsx2/...`, t≈11.1 s).
- Nuevo alto (limpio): `sceSifBindRpc` 0x80000900 y 0x8000091b, luego `unhandled SIF RPC: server 80000900 fno 0x80000963` (ra 0x264898). Son los servidores de **DBCMAN/DS2O (libpad2, DualShock 2)**. PS2RC solo trae HLE de libpad (`scePad*`), no de libpad2: hay que identificar `scePad2Init`/`sceDbcInit` etc. o añadir un servidor RPC en el pack.
- 11 hooks en `1_pack/SLPS-25105_v1.01/hooks.def`.

## Arranque de E/S: hooks SIF/CDVD (2026-11-26 19:40-19:48), logs I, J, K en `6_logs/ppsspp/`

Rutina de arranque `fn_00120958`: `InitRpc; fn_00258018; CdInit(0); CdMmode(2); while(!RebootIop("cdrom0:\IOPRP243.IMG")); while(!SyncIop()); InitRpc; CdInit; CdMmode; sceCdInitEeCB(0, 0x4eccf0, 4096)`.

| Build | hooks | Resultado verificado en `session.log` |
|---|---:|---|
| 19:38 (+BindRpc 00256e68, CallRpc 00257038) | 5 | sale del bucle 0x266b00; para limpio con `unhandled SIF RPC: server 80000592` (cdvdfsv init) → `fn_002669f8` = sceCdInit |
| 19:42 (+sceCdInit 002669f8) | 6 | CdInit OK; para en `server 80000593 fno 34` (MMODE) → `fn_00266ed0` = sceCdMmode |
| 19:47 (+CdMmode 00266ed0, RebootIop 0025bcf0, SyncIop 0025bcb8) | 9 | `MILESTONE IOP reboot (HLE)` con IOPRP243.IMG. Luego `fn_00265ec8` crea el hilo 4 (0x265e08, prio 0) que gira en `WaitSema` (syscall 68) → 37 M syscalls, bucle `00265e58` |

- Causa del último bucle: el semáforo lo creaba el sceCdInit del juego, que ahora es HLE. Arreglo en curso: `HLE_SCE(sceCdInitEeCB)` nuevo en `hle/core/hle_sce.c` (devuelve 1 sin crear el hilo; los callbacks van por `cd_callback`) + `HOOK(00265ec8, sceCdInitEeCB)`.
- Sin identificar todavía: `fn_00258018` (entre InitRpc y CdInit; corre como código del juego sin problemas).

## Hito 2026-11-26 19:34: el bucle 0x256950 CEDIÓ (log `6_logs/ppsspp/H_2026-11-26_1934_hooks_sif_initrpc.log`)

- Causa de fondo: `hooks.def` del pack estaba **vacío** (`prepare_gen: 0 hooks applied`, `bind: 0 hook names bound`), así que ninguna función Sony usaba el HLE de PS2RC (`hle_sce.c`) y el código SIF del juego esperaba a un IOP inexistente.
- `1_pack/SLPS-25105_v1.01/hooks.def` ahora enlaza (identificadas a mano en el C): `002567f8 sceSifInitRpc`, `0025cad0 sceSifAddCmdHandler`, `0025cc60 sceSifSendCmd`. Build: `3 hooks applied`, `3 hook names bound`.
- PPSSPP (BUILD_ID 19:32:47): ya no aparece `00256950`. El juego sigue: `AddIntcHandler(cause 2 = VBlank start, 0x110038)`, `CreateThread(0x10be60, prio 40) = 3`. El vtime avanza ~50 frames/s.
- **Nuevo atasco: bucle en `00266b00` al 100 %** desde el frame ~130.

## Bucle 0x256950 destrabado (2026-11-26 19:34), log `6_logs/ppsspp/H_2026-11-26_1934_hooks_sif_initrpc.log`

- Causa raíz: el `hooks.def` del pack estaba **vacío** (`prepare_gen: 0 hooks applied`, `bind: 0 hook names bound`). Ninguna función de librería Sony se sustituía por su HLE, así que el código SIF del juego esperaba a un IOP que PS2RC no emula.
- Arreglo (sin bypass): `1_pack/SLPS-25105_v1.01/hooks.def` enlaza `002567f8 sceSifInitRpc`, `0025cad0 sceSifAddCmdHandler` y `0025cc60 sceSifSendCmd`, identificadas a mano por sus argumentos en el C. Build: `3 hooks applied`, BUILD_ID 19:32:47.
- Resultado: `00256950` ya no aparece. El juego llega al frame 1485 (antes 445) y se para en un nuevo bucle **`00266b00`** (100 %), dentro de `fn_002669f8`: es el reintento de `sceSifBindRpc` (`fn_00256e68`, rpc 0x80000592) mientras `cd->server == 0`.
- Siguiente paso (en curso): enlazar `00256e68 sceSifBindRpc` y `00257038 sceSifCallRpc` (95 llamadas, firma de 9 argumentos verificada).

## Prueba en PPSSPP del build limpio (2026-11-26 19:27), log `6_logs/ppsspp/G_2026-11-26_1927_build_limpio_sin_bypass.log`

- `TRACE: BUILD_ID=Nov 26 2026 19:18:41`: **corre el build nuevo**. Splash cerrado con botón a los 5.6 s.
- `SIF_HLE: sreg0 set`: **no aparece**. El juego nunca llama al syscall 122 con reg 0, así que el fix H-SREG de `hle_syscall.c` no influye.
- El bucle **no cedió**: `00256950` ocupa el 86 % en el frame 20 y el 100 % desde el frame 44 hasta el final (frame 445, 64 s).
- Último evento HLE antes del bucle: `AddDmacHandler(ch 5 = SIF0, 0x25cce0)`.

### Diagnóstico (del C regenerado, `main_042.c`)

- La función que contiene 0x256950 es **sceSifInitRpc**: registra los handlers de comandos SIF 0x80000008/9/A/C (`fn_0025cad0`) y envía `0x80000002` (SIF_CMD_INIT) al IOP con `fn_0025cc60` (sceSifSendCmd). Luego hace `while (fn_0025c7a0(0) == 0);`.
- `fn_0025c7a0(n)` **no es un syscall**: lee `*(u32*)(0x668800 + 4*n)`, la tabla de *software registers* SIF del EE. Esa tabla solo la escribe el handler de **SIF_CMD_SET_SREG (0x80000001)** cuando llega un paquete del IOP por SIF0 (DMA ch 5, handler 0x25cce0).
- Por lo tanto falta la **respuesta del IOP HLE**: al recibir SIF_CMD_INIT, debe escribir el paquete SET_SREG(0, ≠0) en el buffer de recepción del EE y disparar la interrupción DMAC del canal 5. Esa es la forma limpia de destrabarlo, sin tocar el flujo del juego.
- En PCSX2 (`6_logs/pcsx2/emulog_kh_fastboot_20261126.txt`), justo después de este punto el juego carga los IRX (`loadmodule cdrom0:SIO2MAN.IRX` … `ATAD.IRX`, t≈11.1 s) y lee `KINGDOM.IDX`. El port no llega a ninguno de esos pasos.

## Build limpio 2026-11-26 19:19 (C regenerado desde C:\KH\king.iso)

- Caché `workuild\obj` apartada como `obj_old_20261126_184218`. `steps/compile.json`: **units 83**, prebuilt 0, 2161 s, 1 job, psp-gcc 15.2.0.
- `Output\PS2RC_SLPS25105\EBOOT.PBP` y `test\EBOOT.PBP`: 8,919,216 bytes, 26/11/2026 19:19:41.
- Entraron en el build: `SIF_HLE: sreg0 set` (hle_syscall.c) y `TRACE: BUILD_ID` (hle_splash.c). En `trans\*.c` no queda `if (1) goto L_00256980` (bypass retirado).
- Sin psp-g++: el EBOOT no trae el menú interno (L+R+X+Abajo).
- discmap.txt: 16 entradas, sigue **sin** entrada RAW de KINGDOM.IMG. Hardlink `disc\KINGDOM.IMG` creado.
- Falta: probarlo en PPSSPP y buscar `BUILD_ID` en el log.

## El último EBOOT NO contiene los últimos cambios

- Último build del conversor: `%LOCALAPPDATA%\PS2RC\work\EBOOT.PBP` y `result.json` del **2026-11-26 00:57**
  (fechas de archivo). `test\EBOOT.PBP` también es de las 00:57 y `Output\...\EBOOT.PBP` de las 00:29.
- Las fuentes HLE que el conversor copió para ese build (`work\build\hle\`) se compararon byte a byte con
  PS2RC v0.2.1 original y con lo que hay ahora en `C:\PS2_Workspace\PS2RC`:

| Archivo | Original v0.2.1 | Compilado 00:57 | Actual | Conclusión |
|---|---:|---:|---:|---|
| hle_syscall.c | 15,991 | 15,991 (= original) | 16,114 | el fix H-SREG (`case 122`, log `SIF_HLE: sreg0 set`) **nunca se compiló** |
| hle_mmio.c | 25,511 | 27,446 | 27,832 | se compiló el envío GIF→`hle_gs_gif_feed`; **no** los registros SIF 0xF200–0xF240 |
| hle_splash.c | 55,180 | 57,350 | 57,406 | se compiló el patrón visual; **no** el log `TRACE: BUILD_ID=` |
| hle_disc.c | 11,748 | 12,255 | 12,255 | entrada RAW KINGDOM.IMG compilada |
| hle_psp.c | 83,559 | 84,149 | 84,149 | búsqueda de PT_LOAD compilada |

  Las dos versiones intermedias están en `2_ps2rc_cambios/compilado_en_ultimo_eboot/`.
- La conversión de las 00:57 tardó 54 s y **compiló 0 unidades** (`steps/compile.json`: `"units": 0`): reutilizó
  los `.o` en caché. Fechas de los objetos: hle_syscall.o y hle_psp.o 25/11 21:27, hle_splash.o 22:50,
  hle_mmio.o y hle_disc.o 23:19, main_042.o 23:57. `trans\main_042.c` se tocó a mano el 26/11 07:55 y nunca
  se recompiló. **Fuerza la recompilación** (en una PC nueva no hay caché; en esta, renombra
  `%LOCALAPPDATA%\PS2RC\work\build\obj`; no está comprobado que `--restart` baste) y comprueba en `steps/compile.json` que `units` > 0.
- Por eso en los logs de PPSSPP no aparecen `BUILD_ID`, `TRACE` ni `SIF_HLE` (HANDOFF §3 tenía razón).

## translate.py / build.py: RESUELTO 2026-11-26

- Se eliminaron los dos bloques de bypass (translate.py y build.py vuelven a v0.2.1, compilan con `ast`, sin `00256950` en `ps2rc/`). El parche ya no los incluye y `git apply --check` pasa.

### Estado anterior (histórico)

- `ps2rc/pipeline/translate.py` (modificado a las 15:23, después del último build) tiene un `for` comentado
  con su cuerpo aún indentado. `ast.parse` da **IndentationError: unexpected indent**.
- `ps2rc/convert/build.py` dice "Bypass replacement disabled" pero **sigue** cambiando
  `if (t_) goto L_00256950;` por `if (1) goto L_00256980;` en el C generado (en `build/gen`).
- `textpatch.tsv` del pack tiene una sola regla vacía para `fn_002567f8` ("Bypass disabled").

## Comportamiento en PPSSPP (de los logs en 6_logs/ppsspp)

- Log A (2026-11-25 23:02): el splash de PS2RC estuvo **781 frames (13 s) hasta que se pulsó un botón**
  (HANDOFF §4 lo interpreta como "el juego avanza 781 frames": no es eso). Ya en el frame 20 del juego el bucle
  `00256950` ocupa el 86 % y desde el frame 44 el **100 %**. El juego se atasca casi al arrancar, en sceSifInitRpc.
- Logs del 26/11 15:26 y 15:28 (E, F): crash handler sin armar (`ps2rc_exc.prx` no está junto al EBOOT de `test\`).
  PPSSPP avisa "ISO looks bogus" porque carga un EBOOT suelto; ese aviso no afecta.

## Pack y disco

- `pack.toml`: ELF `SLPS_251.05`, 3,778,176 bytes, sha256 `c896293b…f45c`; código 0x100000–0x275000,
  datos hasta 0x48DB18, bss hasta 0x66F018.
- `discmap.txt` generado: 16 entradas (SYSTEM.CNF, SLPS_251.05, IOPRP243.IMG, 12 IRX, KINGDOM.IDX), **sin**
  entrada RAW de KINGDOM.IMG. El HANDOFF hablaba de "15 archivos + catch-all": compruébalo tras regenerar.
- PS2RC en la PC original **no tenía .git** (se instaló desde zip). El parche se hizo comparando con el zip
  v0.2.1 y se comprobó con `git apply --check`.

## 2026-11-28 · Comparación con PCSX2 (referencia real) y correcciones del GS

Método: PCSX2 2.x (BIOS japonesa) con el mismo disco, llevado a la escena de la plataforma; volcado del GS de un
frame (`.gs`, leído con `3_scripts/analisis/pcsx2_gsdump.py`) y comparado con una traza del mismo frame del pack.

Diferencias encontradas y corregidas en el pack:

1. **CLAMP REGION_REPEAT / REGION_CLAMP** (wms/wmt 3 y 2). El suelo (6586 primitivas, `CLAMP 0x3f0003ff`) repite
   baldosas de 64x64 de un atlas. Antes se repetía la textura entera → mosaico multicolor. Ahora: `tex_fetch`
   aplica `(u & MINU) | MAXU` y el recorte `[MIN, MAX]`; la GPU decodifica solo la región (cache con la región en
   la clave) y desplaza la UV en REGION_CLAMP. Verificado en PPSSPP: la vidriera sale con sus colores reales.
2. **Z16S**. La figura central se pinta en el búfer 256x256 de 14848 con ZTST GEQUAL contra un Z16S en 14336
   (`ZBUF 0x3a0001c0`); el rasterizador por software solo hacía Z32/Z24. Añadidos los órdenes de memoria
   CT16/CT16S/Z16/Z16S (`addr16`) y la prueba Z16.
3. **Filtrado** (`TEX1` MMAG/MMIN): bilineal cuando el juego lo pide (las baldosas usan `TEX1 0x60`).
4. **Caché de texturas y dibujo por software**: los dibujos en búferes pequeños (software) no marcaban la memoria
   como escrita; el texto del diálogo lee 13824/14848 en el mismo frame en que se reutilizan. Ahora se marca una
   vez por destino entre dos consultas a la caché.
5. Rendimiento: un búfer estático de diagnóstico de 768 KB reducía la reserva de texturas de 3 MB a 2,5 MB y el
   título descodificaba 1177 MB (18x más lento). Eliminado.

Herramienta nueva: `3_scripts/build/build_incremental.py` (15 s por cambio en vez de una conversión completa).
Resultado en PPSSPP (capturas 3100–3600): el texto del diálogo sigue con cajas y la figura no cambia; el suelo
sale verde-cian. Las correcciones 2–4 no han producido una mejora visible.

### Hallazgo pendiente: la vidriera no se dibuja
- Con el volcado de PCSX2 bien alineado (la memoria del GS empieza 361 bytes después del inicio del estado; el
  analizador usaba 372), las baldosas del suelo son **grises neutras**: el color de la vidriera viene de los
  colores de vértice (verdes / verde-amarillos en la referencia).
- En el port, el juego fija `TEX0_1` con tbp 9984 (textura del suelo), pero **ninguna primitiva** se dibuja con
  ella en el frame trazado; en PCSX2 hay ~1650 por frame (`PRIM 0x2bc`, tira de triángulos, CTXT 1, niebla).
  El suelo cian que se ve es otra geometría. El fallo está **antes del GS**: en la generación o el envío de esa
  geometría por VU1 (programa VU1 traducido o cadena VIF1).
- Siguiente paso: traza de todas las primitivas del frame (ya en `hle_gs.c`, líneas `FT: P`) contra
  `3_scripts/analisis/pcsx2_gsdump.py`, para ver qué programa VU1 debería emitir esas tiras.

## 2026-12-01 · Escena con texto, tutorial y figura correctos

Verificado en PPSSPP (capturas 3100–3550, comparadas con PCSX2):
- **Texto del diálogo y cuadro de tutorial**: se leen perfectos (antes: cajas cian).
- **Figura central**: completa, con colores y texturas.
- **Suelo**: vidriera amarilla/verde en la zona iluminada; la zona cercana a la cámara sigue oscura con puntos.

Causas corregidas:
1. **Cadenas DMA con CALL/RET** (núcleo de PS2RC, `hle_mmio.c`, parche 13): VIF1 y GIF trataban `call`/`ret` como
   fin de cadena y no devolvían el TADR; la escena solo daba 1–2 de sus 11 vueltas de subida+dibujo por frame.
2. **Cabecera GIF falsa del vídeo omitido** (`hle_gs.c`): en el frame 2751 el reproductor de vídeo envía su búfer
   sin rellenar; contiene un GIFtag PACKED de 8148 x 16 registros (~2 MB) que desincronizaba el GS, pintaba basura
   sobre la textura/paletas del suelo y se tragaba las subidas reales. Un PACKED/REGLIST de más de 32768 qwords se
   descarta con el resto de su transferencia.
3. Grabadora de la escena (`gs_rec.khgs`) solo con `gs_rec.on` (escribir a disco paquete a paquete frenaba el juego);
   `log_sync=0` en `ps2rc.cfg` y log de PPSSPP desactivado: +12 % de frames en el mismo tiempo.

Herramientas: banco del GS en el PC (`3_scripts/gsbench/`, < 1 s por frame), modo repetición en PPSSPP
(`gs_rec.khgs`, ~70 s por prueba) y parser GIF con estado (`gifparse.py`).

## 2026-12-01 · Rótulos del título y textos de 4 bits

Verificado en PPSSPP (frame 1500): el menú del título se lee limpio ("NEW GAME", "LOAD", "INSTALL"), antes era una
rejilla de puntos; el mismo fallo afectaba a la pantalla de aviso inicial.

- Rastreo: los rótulos se suben cada frame desde la RAM del juego (0xA84600, 0xA8AAC0, 0xA90F80) como T4 512x32. En
  RAM el búfer es correcto (leído como 4 bpp lineal muestra "NEW GAME"): no era una instrucción MMI de PS2RC.
- Causa: el atajo de `xfer_qword` para subidas T4 copiaba los 32 texels de una fila de bloque como 16 bytes
  contiguos, válido solo para el orden lineal antiguo; con el orden real del GS (`column4`) quedaban descolocados.
- Corrección: el atajo coloca cada nibble en su sitio con `column4` (copia texel a texel era correcta pero frenaba
  el título: 22 s de CPU por las resubidas de cada frame). Verificado en el banco y en PPSSPP.
- Pendiente: el atajo de T8 tiene el mismo defecto; el arranque va algo más lento que con la copia en bloque.

## 2026-12-01/02 · Título, primeros planos, VU0 y rendimiento

- **Menú del título** (NEW GAME / LOAD / INSTALL y su texto japonés): legible. Los atajos de subida T4 y T8 de
  `xfer_qword` copiaban filas de bloque como bytes contiguos (orden lineal antiguo); ahora cada texel va a su sitio
  con `column4` / `column8`. La fuente estaba bien en RAM (0xA84600…): no era una instrucción MMI.
- **Primeros planos de la figura**: se dibujan. El microprograma VU1 `ee1ea522` tenía su entrada 0x30 sin traducir
  (`micro_gen` no seguía un `jr vi09` de vuelta de subrutina); ahora toma como destinos las constantes que el
  programa carga en ese registro (`iaddiu vi, vi00, imm`). Quedan polígonos rotos en esos planos.
- **Indicadores MAC del VU0 en modo macro (`vi17`)**: el runtime no los calculaba; ahora `vu0_fmac` / `vu0_opm`
  ponen cero / signo por componente como el hardware.
- **Capa del brillo del suelo cercano**: aparcada. La montan `fn_1B59C0` / `fn_1B8AA0` en el scratchpad y salen con
  0 vértices (solo la preparación de 5 qwords). Descartados DMA, VIF, GS, scratchpad, trapset, cara trasera y VCLIP.
- **Pruebas más cortas**: `probar_eboot.ps1 -StopOn` cierra PPSSPP al ver una marca en el log, al terminar el juego o
  si no avanza en 180 s: una prueba hasta la escena tarda ~5 min (antes 17).
- **Rendimiento** (escena, frames 1800–2400, tiempo real del GS): 75,2 s -> 60,4 s. Rasterizado por software
  34,0 s -> 17,8 s con dos rutas rápidas verificadas byte a byte en el banco: triángulos sin textura con Z16
  (las ~1050 tiras de la figura; tramo por fila, sin divisiones) y sprites sin mezcla con Z ALWAYS (borrado y copia
  de los búferes de 256x256). Velocidad del juego 23 % -> 25 %. Siguiente: el envío a la GPU (22 s para
  1,2 millones de primitivas: ~19 µs cada una, estado completo de sceGu en cada dibujo).

### Caché del estado de la GPU (GE)
`ge_setup` reconfiguraba en cada dibujo todo el estado de sceGu (máscara, profundidad, recorte, mezcla, alfa, textura,
CLUT, envoltura, filtro, TexFlush) y buscaba la textura (hash de la CLUT de 256 entradas). Ahora, si el estado del GS
(FRAME, TEST, ZBUF, SCISSOR, ALPHA, TEX0, CLAMP, TEX1, TEXA, ABE/TME) y el destino coinciden con el dibujo anterior y no
hubo escrituras en la memoria del GS ni cargas de CLUT, se salta todo. Se invalida al abrir cada lista.
Verificado con el modo repetición de la escena en PPSSPP: frames idénticos byte a byte a los de antes; velocidad de la
repetición 2,70 -> 2,93 frames/s (+8,7 %).

### Primeros planos (pendiente)
El salto de vuelta `jr vi09` traducido para la entrada 0x30 del VU1 es correcto (switch sobre 0x21/0x25/0x29/0x2D).
Falta una referencia de PCSX2 de un primer plano para comparar la geometría que produce el VU1.
