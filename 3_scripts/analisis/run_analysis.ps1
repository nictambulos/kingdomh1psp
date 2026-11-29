param([string]$Ps2rcDir = "C:\PS2_Workspace\PS2RC")

Write-Host "=== Analyzing hot-loops ===" -ForegroundColor Cyan

# Add ps2rc to path explicitly
$ps2rc_path = join-path $Ps2rcDir "ps2rc"
if (-not [System.IO.Directory]::Exists($ps2rc_path)) {
    Write-Error "PS2RC ps2rc directory not found at $ps2rc_path"
    return
}

# Run Python analysis with explicit path
$python_cmd = & powershell "cd '$Ps2rcDir'; python -c 'import sys; sys.path.insert(0, \"./ps2rc\"); from r5900.decode import decode; print(\"path set\")"' 2>&1
Write-Host "Python path test done" -ForegroundColor Cyan

# Now run the actual analysis
try:
    import struct
    import importlib.util
    spec = importlib.util.spec_from_file_location("r5900_decode", join-path $ps2rc_path "r5900/decode.py")
    # Actually, let's just do a simple disassembly manually
    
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
                val = w(a)
                # Simple disassembly without full decode
                mnem = f'unk{val & 0x3F:02x}'  # simplified
                extra = ''
                print(f'{hex(a):10} {mnem:8} {val:08x}')
                a += 4
            except Exception as e:
                print(f'{hex(a):10} ERROR {e}')
                a += 4
    
    # Hot loop 0x256950
    analyze_region(0x256940, 0x256a10, '0x256950 HOT LOOP')
    
    # Function 0x25B7A0
    analyze_region(0x25B790, 0x25B800, '0x25B7A0 FUNCTION')
    
    # Function 0x257038
    analyze_region(0x257028, 0x257090, '0x257038 FUNCTION')
    
    Write-Host "=== Analysis complete ===" -ForegroundColor Cyan
    
except Exception as e:
    Write-Host `=== Error: $e ===` -ForegroundColor Red