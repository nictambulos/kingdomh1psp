# Suelo de vidriera (estado 02/12)

- El port envía al GS los mismos dibujos, texturas y CLUT que PCSX2 (comparado con gs_rec.khgs del port y escena_sora.gs; desfase VRAM correcto del volcado PCSX2 = 425, no 361).
- El bench por software (3_scripts/gsbench) NO sirve de referencia: casi no rasteriza 3D; la imagen "buena" era la memoria inicial del volcado.
- Arreglo 1 (hle_gs_ge.h, ge_setup): ATST NEVER + AFAIL FB_ONLY/RGB_ONLY no escribe Z. El fondo escribía Z y tapaba la vidriera: ahora aparece a izquierda y derecha.
- Arreglo 2: Z24/Z32 >> 1 (antes se saturaba en 0xFFFF; el suelo llega a 0x11d38).
- Recorte de triángulos al área 480x272 en ge_triangle (sin efecto visible aún; inofensivo).
- Pendiente: la vidriera cercana a la cámara (GS y 280-383) no se ve ni sin textura ni sin Z. Siguiente paso: registrar si ge_setup falla para las texturas 0x2900-0x2c00 (posible caída al rasterizador por software, invisible).
- Prueba rápida: gs_rec.khgs + quitar gs_rec.off -> PPSSPP reproduce la escena en ~40 s. ge_skip.txt "prim tbp modo" (0 quitar, 1 sin alfa, 2 sin Z, 3 sin textura, 4 log GETRI, 5 solo esa capa).

## Resuelto (03/12)
- Causa real del suelo negro: hle_gs.c add_vertex. Un vértice con ADC (añadir sin dibujar) con la cola de la tira llena se escribía encima del último, y el siguiente lo machacaba. KH reenvía el centro del abanico del suelo con ADC: se perdía y la vidriera cercana no se dibujaba. Ahora el vértice ADC desplaza la cola (tira / abanico).
- Con esto el suelo de vidriera se ve completo en la reproducción.

## Rendimiento (03/12)
- Lote de triángulos en el GE (ge_bat_*): mismo estado GS -> un solo sceGuDrawArray (339k triángulos con 2.2k configuraciones cada 120 fotogramas).
- Decodificación de texturas por bloques GS (T8 16x16, T4 32x16, CT32 8x8) cuando no hay recorte de región: T8 692->237 ms, T4 1026->238 ms por 120 fotogramas.
- GS_PROFILE 0: GS_NOW era una llamada al sistema (~5 us en PPSSPP) ~6 veces por primitiva.
- Juego real (escena del suelo): de ~13 % a ~32 % de velocidad (vtime/real).
- Benchmark: la reproducción gs_rec.khgs está limitada por la lectura de disco; medir con GS_PROFILE 1 (líneas "GS: host ms" cada 120 fotogramas) o en el juego real.
