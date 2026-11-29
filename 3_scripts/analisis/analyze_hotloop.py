import struct
from ps2rc.r5900.decode import decode

b = open(r'C:\PS2_Workspace\Output\PS2RC_SLPS25105\SLPS_251.05', 'rb').read()
OFF = 0x80
VA = 0x100000

def rd(a, n):
    return b[OFF + (a - VA):OFF + (a - VA) + n]

def w(a):
    return struct.unpack('<I', rd(a, 4))[0]

def analyze_region(start, end, label):
    print(f'\n===== {label} ({hex(start)} -> {hex(end)}) =====')
    a = start
    while a < end:
        try:
            i = decode(w(a), a)
            extra = ''
            if i.mnem in ('jal', 'j', 'beq', 'bne', 'bgez', 'bltz', 'bleq', 'bgtz'):
                for k, v in i.ops:
                    if k == 'target':
                        extra = f' -> {hex(v)}'
            if i.mnem == 'syscall':
                extra = ' <<< SYSCALL'
            print(f'{hex(a):10} {i.mnem:8} {str(i.ops):40}{extra}')
            a += 4
        except Exception as e:
            print(f'{hex(a):10} ERROR {e}')
            a += 4

# Análisis de 0x256950 (hot loop)
analyze_region(0x256940, 0x256a10, '0x256950 HOT LOOP')

# Análisis de 0x25B7A0 (llamador)
analyze_region(0x25B790, 0x25B800, '0x25B7A0 FUNCTION')

# Análisis de 0x257038 (calle)
analyze_region(0x257028, 0x257090, '0x257038 FUNCTION')

# Buscar who llaman a 0x256950 (retroceder un poco)
analyze_region(0x256930, 0x256960, '0x256930-0x256960 (callers of hot loop)')