<#
  Borra lo elegido por el usuario el 24/11/2026 (definitivo, sin papelera).
    limpiar.ps1            # solo muestra lo que borraría
    limpiar.ps1 -Borrar    # lo borra
  Conserva: registros y CSV, las dos últimas versiones de respaldos y la copia limpia.
#>
param([switch]$Borrar)
$ErrorActionPreference = 'Stop'
$D = 'E:\AC6\AC6Recomp-desarrollo'
$V = 'E:\AC6\AC6Recomp-vulkan'
if ($Borrar -and (Get-Process Garuda, ninja, clang++ -ErrorAction SilentlyContinue)) { throw 'Hay una prueba o compilación en marcha' }

function Capturas($r) {
    Get-ChildItem -LiteralPath $r -Recurse -File |
        Where-Object { $_.Extension -in '.png', '.bmp', '.jpg' -and $_.DirectoryName -match '\\capturas(\\|$)' }
}
$grupos = [ordered]@{
    'Capturas de pruebas (desarrollo)' = @(Capturas "$D\registros")
    'Capturas de pruebas (Vulkan)'     = @(Capturas "$V\registros")
    'Datos sin uso del disco'          = @(Get-ChildItem "$D\extraido\disco\*" -Include demopack_eng.bin, voicepack_eng.bin)
    'Capturas .ac6vk (Vulkan)'         = @(Get-ChildItem "$V\pruebas\capturas" -Filter *.ac6vk)
}
$carpetas = @("$D\remaster\volcado\sessions", "$D\remaster\volcado-hangar", "$D\remaster\volcado-vuelo")
$carpetas += '024255', '045713', '071452', '080914', '145131', '150714' | ForEach-Object { "$D\respaldos\version-20261123-$_" }
# Lista fija: los respaldos de Vulkan que había el 24/11 (los nuevos no se tocan).
$carpetas += '20261123-140034', '20261123-140635', '20261123-143127', '20261123-150820', '20261123-165042',
    '20261123-201157', '20261123-215854', '20261123-221510', '20261123-223912', '20261123-224741',
    '20261123-230236', '20261124-000753', '20261124-015157', '20261124-025655' | ForEach-Object { "$V\respaldos\version-$_" }
$carpetas = @($carpetas | Where-Object { Test-Path -LiteralPath $_ })

$total = 0
foreach ($g in $grupos.Keys) {
    $t = ($grupos[$g] | Measure-Object Length -Sum).Sum; $total += $t
    '{0,8:n0} MB  {1} ({2} archivos)' -f ($t / 1MB), $g, $grupos[$g].Count
}
foreach ($c in $carpetas) {
    $t = (Get-ChildItem -LiteralPath $c -Recurse -File -Force | Measure-Object Length -Sum).Sum; $total += $t
    '{0,8:n0} MB  {1}' -f ($t / 1MB), $c
}
'{0,8:n0} MB  TOTAL' -f ($total / 1MB)
if (-not $Borrar) { 'Nada borrado. Para borrarlo: -Borrar'; return }
foreach ($g in $grupos.Keys) { if ($grupos[$g].Count) { $grupos[$g] | Remove-Item -Force -Confirm:$false } }
foreach ($c in $carpetas) { Remove-Item -LiteralPath $c -Recurse -Force -Confirm:$false }
'Borrado. Libre en E: {0:n1} GB' -f ((Get-PSDrive E).Free / 1GB)
