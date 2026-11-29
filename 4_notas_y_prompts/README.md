# 4 · Notas y prompts de cada "run"

Cada run fue un prompt largo para OpenCode (`prompts_para_agentes/prompt_runN.md`); el agente debía dejar sus
resultados en `notas/notes_runN.md`. **Las notas las escribieron los agentes y contienen afirmaciones falsas**
(p. ej. "H4 confirmada", "pasos BLOQUEADOS: ninguno"). Contrástalas con `../ESTADO_VERIFICADO.md`.

| Archivo | Cuándo | Qué es |
|---|---|---|
| `notas/PORT_STATE.md` | 25/11 20:37 | Estado del port tras los primeros builds: ELF, mapa de memoria, bypass en main_042.c:2126 |
| `notas/notes_run.md` | 26/11 00:34 | Run 1: bypass "persistente" en translate.py/build.py, pero el bucle sigue al 100 % |
| `notas/notes_run2.md` | 26/11 00:57 | Run 2: el parche está en el C, pero el profiler sigue viendo 0x256950; propuesta de registros SIF |
| `prompts_para_agentes/prompt_run3.md` | 26/11 01:11 | Prompt del run 3: BUILD_ID, origen de r2, parches espurios, KINGDOM.IMG |
| `notas/notes_run3.md`, `summary.txt` | 26/11 07:58 | Resultado del run 3: r2 sale de rt_lw en 0x460000+21208 (dirección mal calculada como 0x465380) |
| `prompts_para_agentes/prompt_run4.md` | 26/11 08:02 | Prompt del run 4 |
| `notas/notes_run4.md`, `run4_completion.txt` | 26/11 14:24 | Resultado del run 4: dice "H4 confirmada" y "todo bien" **sin pruebas** |
| `prompts_para_agentes/prompt_run5.md` | 26/11 14:42 | Prompt del run 5: corrige el análisis (fn_002567f8 = sceSifInitRpc, H-SREG) y pide quitar el bypass. **El más fiable.** |

`C:\Users\lenovo 100\Downloads\prompt_run3.md` era una copia idéntica de `prompt_run3.md`. Aquí se quitaron
líneas de C, salvo citas de una línea dentro de frases.
