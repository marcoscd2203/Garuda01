# Tras cada bloque de cambios en el port:
#   1. compilar.ps1
#   2. (opcional) prueba rápida: probar.ps1 -Segundos 45; si hay crash, no publica
#   3. respaldo de la versión instalada: respaldos\version-<fecha>.zip
#   4. instalar.ps1 (E:\AC6\AC6Recomp)
#   5. zip en el Escritorio: AC6Recomp-<fecha>.zip (exe, licencias, LEEME; sin pdb ni datos)
#   6. respaldar.ps1 (conversación, PENDIENTES.md y memoria)
# El zip lleva código del juego recompilado: es para uso personal, no para publicarlo.
# Uso: publicar_version.ps1 [-SinZip] [-SinPrueba]
param([switch]$SinZip, [switch]$SinPrueba)
$ErrorActionPreference = 'Stop'
$dev   = Split-Path $PSScriptRoot -Parent
$game  = Join-Path (Split-Path $dev -Parent) 'AC6Recomp'
$stamp = '{0:yyyyMMdd-HHmm}' -f (Get-Date)
if (Get-Process Garuda, ac6recomp, 'Configurar AC6' -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$game*" }) {
    throw 'El juego o un lanzador está abierto desde AC6Recomp: ciérralo primero'
}

# 1. compilar
& (Join-Path $PSScriptRoot 'compilar.ps1') | Select-Object -Last 1

# 2. prueba de arranque
if (-not $SinPrueba) {
    $r = & (Join-Path $PSScriptRoot 'probar.ps1') -Segundos 45
    $r | Select-Object -First 3
    if ($r -match '^CRASH') { throw 'La prueba de arranque falló: no se publica' }
}

# 3. respaldo de la versión instalada
$bkDir = Join-Path $dev 'respaldos'
New-Item -ItemType Directory -Force $bkDir | Out-Null
# Con el .pdb: sin él no se pueden leer los informes de crash de esa versión.
$items = @("$game\Garuda.exe", "$game\Garuda.pdb", "$game\ac6recomp.toml") | Where-Object { Test-Path $_ }
# Informes de crash de la instalación: al historial, con la versión que los produjo.
$crashes = Get-ChildItem $game -Filter 'crash-*.txt' -ErrorAction SilentlyContinue
if ($crashes) {
    $cd = Join-Path $dev "registros\crashes-instalacion"
    New-Item -ItemType Directory -Force $cd | Out-Null
    $crashes | Move-Item -Destination $cd -Force
    "Informes de crash de la instalación movidos a $cd ($($crashes.Count))"
}
if ($items) {
    $bk = Join-Path $bkDir "version-$stamp.zip"
    Compress-Archive -Path $items -DestinationPath $bk -CompressionLevel Optimal -Force
    'Respaldo de la versión anterior: {0} ({1:N1} MB)' -f $bk, ((Get-Item $bk).Length / 1MB)
}

# 4. instalar (juego y configurador)
& (Join-Path $PSScriptRoot 'instalar.ps1') -Destino $game | Select-Object -Last 1
& (Join-Path $dev 'Source\packaging\ac6\config\build-config.ps1') -Destino $game

# 5. zip
if (-not $SinZip) {
    $tmp = Join-Path $env:TEMP "AC6Recomp-paquete-$stamp"
    New-Item -ItemType Directory -Force "$tmp\AC6Recomp" | Out-Null
    Copy-Item "$game\Garuda.exe", "$game\Configurar AC6.exe" "$tmp\AC6Recomp"
    Copy-Item "$game\licencias" "$tmp\AC6Recomp" -Recurse
    if (Test-Path -LiteralPath "$game\glifos" -PathType Container) {   # iconos de botones propios
        Copy-Item -LiteralPath "$game\glifos" -Destination "$tmp\AC6Recomp" -Recurse
    }
    if (Test-Path -LiteralPath "$game\cache-seed" -PathType Container) {
        Copy-Item -LiteralPath "$game\cache-seed" -Destination "$tmp\AC6Recomp" -Recurse
    }
    @(
        'AC6Recomp — Ace Combat 6: Fires of Liberation (Xbox 360, USA), port nativo'
        ''
        'Pon junto a Garuda.exe la ISO de tu disco (o la carpeta assets con sus archivos)'
        'y abre Garuda.exe (o Configurar AC6.exe para gráficos, pantalla y controles).'
        'La configuración se guarda en ac6recomp.toml.'
        'F3: FPS · F4: opciones · F11: pantalla completa'
        ''
        'Uso personal. No incluye datos del juego. Créditos en licencias\.'
    ) | Set-Content "$tmp\AC6Recomp\LEEME.txt" -Encoding utf8
    $zip = Join-Path ([Environment]::GetFolderPath('Desktop')) "AC6Recomp-$stamp.zip"
    Compress-Archive -Path "$tmp\AC6Recomp" -DestinationPath $zip -CompressionLevel Optimal -Force
    Remove-Item $tmp -Recurse -Force
    'Paquete: {0} ({1:N1} MB)' -f $zip, ((Get-Item $zip).Length / 1MB)
}

# 6. respaldo de la conversación y de tus partidas reales
& (Join-Path $PSScriptRoot 'respaldar.ps1')
& (Join-Path $PSScriptRoot 'partidas.ps1') respaldar
