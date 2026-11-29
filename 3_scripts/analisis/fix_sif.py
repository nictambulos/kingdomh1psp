with open(r'C:\PS2_Workspace\PS2RC\hle\core\hle_syscall.c', 'r') as f:
    content = f.read()

# Exact string from the file - note: comment ends with */ then newline then break
old = """    case 122:
        r = (int32_t)sif_reg[a0 & 31];
        if ((a0 & 31) == 4) r |= 0x70000;                    /* SMFLG: IOP-side SIF/RPC initialised */;
        break;"""

# Check what the actual content looks like
idx = content.find('case 122:')
actual = content[idx:idx+130]
print('Actual case 122:')
print(repr(actual))
print()

# Try to find the exact pattern
if 'SMFLG' in content:
    print('SMFLG found in content')
    
# Let me just do a regex-based replacement
import re
# Pattern for case 122
pattern = r'case 122:\n\s+r = \(int32_t\)sif_reg\[a0 & 31\];\n\s+if \(\(a0 & 31\) == 4\) r \|= 0x70000;.*?\n\s+break;'
replacement = """    case 122:
        if ((a0 & 31) == 0) {
            VLOG("SIF_HLE: sreg0 set\n");
            r = 1;
        } else {
            r = (int32_t)sif_reg[a0 & 31];
            if ((a0 & 31) == 4) r |= 0x70000;                    /* SMFLG: IOP-side SIF/RPC initialised */;
        }
        break;"""

match = re.search(pattern, content, re.DOTALL)
if match:
    print('Pattern matched!')
    print('Match:', match.group())
else:
    print('Pattern did not match')
"