import struct
import os

idx_path = r'C:\PS2_Workspace\work\SLPS-25105\KINGDOM.IDX'
out_path = r'C:\PS2_Workspace\packs\SLPS-25105_v1.01\stage_files.txt'

with open(idx_path, 'rb') as f:
    data = f.read()

# Filtrar entradas válidas: LSN razonable (0 < lsn < 1.5M) y tamaño > 0
entries = []
for i in range(len(data)//16):
    r = struct.unpack('<4I', data[i*16:(i+1)*16])
    lsn = r[0]
    size = r[3]
    # Validación: LSN dentro del rango típico del ISO (~1.5M sectores max) y tamaño > 0
    if 0 < lsn < 1600000 and 0 < size < 1024*1024*1024:
        # Offset en bytes desde el inicio del ISO
        offset = lsn * 2048
        entries.append(f'data/F_{i:04d}.bin')  # Nombre relativo; offset/size se anotan en comentario si es necesario
    elif lsn == 0 and size == 0:
        continue  # Saltar entries nulos al final
    else:
        # Entrada fuera de rango: detener recogida (no forzamos guessing beyond valid range)
        break

with open(out_path, 'w') as out:
    for e in entries:
        out.write(e + '\n')

print(f'Generated {len(entries)} valid file entries.')