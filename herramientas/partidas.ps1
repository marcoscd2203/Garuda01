<#
  Partidas reales de AC6Recomp (por defecto D:\Documentos\ac6recomp, la carpeta de usuario
  del runtime; la de las pruebas es aparte y nunca se toca aquí).

    herramientas\partidas.ps1 respaldar            # zip con fecha en partidas\respaldos
    herramientas\partidas.ps1 listar
    herramientas\partidas.ps1 restaurar <zip>      # respalda las actuales antes de reemplazarlas
    herramientas\partidas.ps1 a-prueba <nombre>    # copia tus partidas como partida de prueba

  Se guardan los últimos 30 respaldos automáticos; los manuales (-Nombre) se conservan.
#>
param(
    [Parameter(Position = 0)][ValidateSet('respaldar', 'listar', 'restaurar', 'a-prueba')][string]$Accion = 'respaldar',
    [Parameter(Position = 1)][string]$Archivo = '',
    [string]$Nombre = '',
    [string]$Carpeta = '',
    [switch]$Confirmar
)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
if (-not $Carpeta) {
    # user_data_root del toml instalado, si lo hay; si no, Documentos\ac6recomp.
    $toml = Join-Path (Split-Path $raiz -Parent) 'AC6Recomp\ac6recomp.toml'
    $linea = if (Test-Path $toml) { Get-Content $toml | Where-Object { $_ -match '^\s*user_data_root\s*=' } }
    $Carpeta = if ($linea) { (($linea -split '=', 2)[1].Trim().Trim('"')) -replace '/', '\' }
               else { Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'ac6recomp' }
}
$dir = Join-Path $raiz 'partidas\respaldos'
New-Item -ItemType Directory -Force $dir | Out-Null

function Respaldar([string]$etiqueta) {
    if (-not (Test-Path (Join-Path $Carpeta '*'))) { "No hay partidas en $Carpeta"; return }
    $zip = Join-Path $dir ('partidas-{0:yyyyMMdd-HHmmss}{1}.zip' -f (Get-Date), $(if ($etiqueta) { "-$etiqueta" } else { '' }))
    Compress-Archive -Path (Join-Path $Carpeta '*') -DestinationPath $zip -CompressionLevel Optimal -Force
    'Partidas respaldadas: {0} ({1:n0} KB)' -f $zip, ((Get-Item $zip).Length / 1KB)
    # Limpieza: solo los automáticos (sin etiqueta), deja los 30 más nuevos.
    Get-ChildItem $dir -Filter 'partidas-*.zip' | Where-Object { $_.BaseName -match '^partidas-\d{8}-\d{6}$' } |
        Sort-Object LastWriteTime -Descending | Select-Object -Skip 30 | Remove-Item -Force
}

switch ($Accion) {
    'respaldar' { Respaldar $Nombre }
    'listar' {
        "Partidas actuales: $Carpeta"
        Get-ChildItem $Carpeta -Recurse -File -ErrorAction SilentlyContinue |
            ForEach-Object { '  {0:yyyy-MM-dd HH:mm}  {1,9:n0}  {2}' -f $_.LastWriteTime, $_.Length, $_.FullName.Substring($Carpeta.Length + 1) }
        "Respaldos: $dir"
        Get-ChildItem $dir -Filter *.zip | Sort-Object LastWriteTime -Descending |
            ForEach-Object { '  {0:yyyy-MM-dd HH:mm}  {1}' -f $_.LastWriteTime, $_.Name }
    }
    'restaurar' {
        # Sobrescribe tus partidas personales: solo cuando lo pides tú, con -Confirmar.
        if (-not $Confirmar) { throw 'restaurar reemplaza tus partidas personales: añade -Confirmar si es lo que quieres' }
        if (-not $Archivo) { throw 'Indica el zip a restaurar (partidas.ps1 listar)' }
        $zip = if (Test-Path $Archivo) { $Archivo } else { Join-Path $dir $Archivo }
        if (Get-Process Garuda, ac6recomp -ErrorAction SilentlyContinue) { throw 'Cierra el juego antes de restaurar' }
        Respaldar 'antes-de-restaurar'
        if (Test-Path $Carpeta) { Remove-Item (Join-Path $Carpeta '*') -Recurse -Force }
        New-Item -ItemType Directory -Force $Carpeta | Out-Null
        Expand-Archive $zip -DestinationPath $Carpeta -Force
        "Restaurado $zip en $Carpeta"
    }
    'a-prueba' {
        if (-not $Archivo) { throw 'Indica el nombre de la partida de prueba' }
        $dest = Join-Path $raiz "pruebas\partidas\$Archivo"
        if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
        New-Item -ItemType Directory -Force $dest | Out-Null
        Copy-Item (Join-Path $Carpeta '*') $dest -Recurse
        "Copiadas tus partidas a la partida de prueba '$Archivo' ($dest)"
    }
}
