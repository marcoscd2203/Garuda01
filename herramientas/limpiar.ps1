<#
  Limpieza del proyecto (acordada con el usuario el 03/12/2026). Borrado definitivo, sin papelera.
    limpiar.ps1            # solo muestra lo que borraría
    limpiar.ps1 -Borrar    # lo borra y ordena pruebas\
  Conserva: Source, extraido, kit, pack-*, historial (respaldo-conversacion, bundle de GitHub, PENDIENTES-historial),
  lo citado en los PENDIENTES, registros/pruebas de las últimas -Dias, las 2 últimas versiones de respaldos y
  problemas.csv. No toca el port D3D12 congelado ni Gracemeria.
#>
param([switch]$Borrar, [int]$Dias = 1)
$ErrorActionPreference = 'Stop'
$V = 'E:\AC6\AC6Recomp-vulkan'
if ($Borrar -and (Get-Process Garuda, ninja, clang++ -ErrorAction SilentlyContinue)) { throw 'Hay una prueba o compilación en marcha' }

$corte = (Get-Date).Date.AddDays(-$Dias)
$pend = (Get-Content -Raw "$V\PENDIENTES.md", 'E:\AC6\AC6Recomp-desarrollo\PENDIENTES.md') -join "`n"
function Citado($i) { $pend -match [regex]::Escape($i.Name) }
function Viejo($i) { $i.LastWriteTime -lt $corte -and -not (Citado $i) }
function Hijos($p, $f = '*') { if (Test-Path -LiteralPath $p) { @(Get-ChildItem -LiteralPath $p -Force -Filter $f) } else { @() } }

$lista = [ordered]@{}
$lista['Instalación de prueba (E:\T\sp)'] = @(Get-Item -LiteralPath 'E:\T\sp' -Force -ErrorAction SilentlyContinue)
$ver = Hijos "$V\respaldos" 'version-*' | Where-Object PSIsContainer | Sort-Object Name
$lista['Respaldos de versiones (quedan las 2 últimas)'] = @($ver | Select-Object -SkipLast 2) +
    @(Hijos "$V\respaldos" 'AC6 Vulkan.anterior.exe')
$lista['Registros viejos'] = @(Hijos "$V\registros" | Where-Object { (Viejo $_) -and $_.Name -notmatch '\.csv$|ultimo' })
$cap = "$V\pruebas\capturas"
$lista['Capturas de pruebas'] = @(Hijos $cap | Where-Object {
    -not (Citado $_) -and ($_.Name -match '^(franja|sierra2?)\.ac6vk' -or $_.Name -match '^(rep-|rep2$|bis-|vol-)' -or $_.Name -like 'vivo-*.png') -and
    $_.Name -notlike 'franja2*' })
$lista['Copias del juego para medir'] = @('medir', 'precarga', 'bin', 'disco-limpio' | ForEach-Object { Hijos "$V\pruebas" $_ })
$lista['Pruebas antiguas y notas sueltas'] = @(Hijos "$V\pruebas" | Where-Object {
    ($_.PSIsContainer -and $_.Name -like 'prueba-2026*' -and $_.LastWriteTime -lt $corte) -or
    (-not $_.PSIsContainer -and $_.Extension -in '.log', '.txt' -and -not (Citado $_)) })
$lista['Restos sin uso'] = @(Hijos $V 'd3d12-separado') + @(Hijos $V 'juego') + @(Hijos "$V\herramientas" '__pycache__') +
    @(Get-Item -LiteralPath 'E:\AC6\Garuda-Vulkan\AC6 Vulkan.exe,' -Force -ErrorAction SilentlyContinue)

function Tam($i) { if ($i.PSIsContainer) { (Get-ChildItem -LiteralPath $i.FullName -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum } else { $i.Length } }
$total = 0
foreach ($g in $lista.Keys) {
    $items = @($lista[$g] | Where-Object { $_ })
    $t = ($items | ForEach-Object { Tam $_ } | Measure-Object -Sum).Sum; $total += $t
    '{0,8:n0} MB  {1} ({2})' -f ($t / 1MB), $g, $items.Count
    $items | Select-Object -First 8 | ForEach-Object { '              ' + $_.FullName }
    if ($items.Count -gt 8) { '              …' }
}
'{0,8:n0} MB  TOTAL' -f ($total / 1MB)
if (-not $Borrar) { 'Nada borrado. Para borrarlo: -Borrar'; return }

foreach ($g in $lista.Keys) { foreach ($i in $lista[$g]) { if ($i) { Remove-Item -LiteralPath $i.FullName -Recurse -Force -Confirm:$false } } }
if ((Test-Path 'E:\T') -and -not (Get-ChildItem 'E:\T' -Force)) { Remove-Item 'E:\T' -Force }
# pruebas\ solo con carpetas: las notas sueltas que quedan (citadas) van a pruebas\notas.
$notas = Hijos "$V\pruebas" | Where-Object { -not $_.PSIsContainer }
if ($notas) { New-Item -ItemType Directory -Force "$V\pruebas\notas" | Out-Null; $notas | Move-Item -Destination "$V\pruebas\notas" }
'Borrado. Libre en E: {0:n1} GB' -f ((Get-PSDrive E).Free / 1GB)
