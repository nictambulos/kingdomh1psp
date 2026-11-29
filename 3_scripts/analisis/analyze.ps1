Param([string]$TargetDir = "C:\PS2_Workspace\PS2RC\ps2rc\convert")

Write-Host "=== Analizando: $TargetDir ===" -ForegroundColor Cyan

Change-Location $TargetDir

Write-Host "=== Búsqueda de identify y --pack ===" -ForegroundColor Cyan
$content = Get-Content convert.py
for $i = 1 to $content.Count {
    $line = $content[$i-1]
    $lower = $line.ToLower()
    if 'identify' -in $lower -or '--pack' -in $lower -or 'pack_name' -in $lower -or 'def main' -in $lower {
        Write-Host "$i: $line"
    }
}

Write-Host "`n=== Buscando list_packs ===" -ForegroundColor Cyan
for $i = 1 to $content.Count {
    $line = $content[$i-1]
    if 'list_packs' -in $line.ToLower() {
        Write-Host "$i: $line"
    }
}

Write-Host "`n=== Buscando repo o games ===" -ForegroundColor Cyan
for $i = 1 to $content.Count {
    $line = $content[$i-1]
    if 'repo' -in $line.ToLower() -or 'games' -in $line.ToLower() {
        Write-Host "$i: $line"
    }
}