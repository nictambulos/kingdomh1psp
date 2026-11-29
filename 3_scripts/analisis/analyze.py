import os
import sys

# Cambiar al directoro correcto absolutamente
target_dir = r'C:\PS2_Workspace\PS2RC\ps2rc\convert'
os.chdir(target_dir)

with open('convert.py', 'r') as f:
    content = f.read()

print("=== Búsqueda de 'identify' y '--pack' ===")
for i, line in enumerate(content.split('\n'), 1):
    lower = line.lower()
    if 'identify' in lower or '--pack' in lower or 'pack_name' in lower or 'def main' in lower:
        print(f'{i}: {line}')

print("\n=== Buscando 'list_packs' ===")
for i, line in enumerate(content.split('\n'), 1):
    if 'list_packs' in line.lower():
        print(f'{i}: {line}')

print("\n=== Buscando 'repo' o 'games' ===")
for i, line in enumerate(content.split('\n'), 1):
    if 'repo' in line.lower() or 'games' in line.lower():
        print(f'{i}: {line}')