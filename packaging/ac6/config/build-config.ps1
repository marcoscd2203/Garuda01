<#
  Compila "Configurar AC6.exe" con el compilador de C# que trae Windows
  (.NET Framework 4.x). Por defecto los deja en E:\AC6\AC6Recomp.
    build-config.ps1 [-Destino <carpeta>]
#>
param([string]$Destino = (Join-Path $PSScriptRoot '..\..\..\..\..\AC6Recomp'), [switch]$Vulkan)
$ErrorActionPreference = 'Stop'
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$src = @((Join-Path $PSScriptRoot 'Config.cs'), (Join-Path $PSScriptRoot 'Tabs.cs'), (Join-Path $PSScriptRoot 'Theme.cs'), (Join-Path $PSScriptRoot 'Builder.cs'), (Join-Path $PSScriptRoot 'MsKit.cs'), (Join-Path $PSScriptRoot 'Idioma.cs'), (Join-Path $PSScriptRoot 'Steam.cs'), (Join-Path $PSScriptRoot 'Unzip.cs'))
$refs = '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.Core.dll', '/r:System.IO.Compression.dll',
        '/r:System.IO.Compression.FileSystem.dll', '/r:System.Web.Extensions.dll'
$Destino = [IO.Path]::GetFullPath($Destino)
New-Item -ItemType Directory -Force $Destino | Out-Null
$comun = @('/nologo', '/target:winexe', '/optimize+', '/codepage:65001', '/nowarn:169,414,649')
if ($Vulkan) { $comun += '/define:AC6_VULKAN' }
$icono = Join-Path $PSScriptRoot $(if ($Vulkan) { '..\garuda.ico' } else { 'config.ico' })

$nombre = if ($Vulkan) { 'AC6 Vulkan.exe' } else { 'Configurar AC6.exe' }
$fondo = Join-Path $PSScriptRoot 'fondo-config-4k.png'
$carga = Join-Path $PSScriptRoot 'carga.jpg'          # imagen de carga (3 s al abrir el juego)
$ingles = Join-Path $PSScriptRoot 'ingles.json'
# El launcher de Vulkan lleva dentro todo lo necesario para compilar (empaquetar.ps1).
$dentro = @()
if ($Vulkan) {
    $zip = Join-Path ([IO.Path]::GetTempPath()) 'ac6-fuente.zip'
    & (Join-Path $PSScriptRoot 'empaquetar.ps1') -Salida $zip
    $dentro = "/resource:$zip,AC6.Fuente", "/resource:$zip.id,AC6.Fuente.id"
}
# Página del juego en Steam (herramientas/arte-steam.py).
$steam = Get-ChildItem (Join-Path $PSScriptRoot '..\steam') -Filter *.png | ForEach-Object { "/resource:$($_.FullName),AC6.Steam.$($_.Name)" }
& $csc @comun @refs "/win32icon:$icono" "/resource:$icono,AC6.Config.Icon.ico" "/resource:$fondo,AC6.Config.Background.png" "/resource:$carga,AC6.Config.Carga.jpg" "/resource:$ingles,AC6.Ingles.json" @dentro @steam "/out:$Destino\$nombre" @src
$codigo = $LASTEXITCODE
if ($Vulkan) { Remove-Item -LiteralPath $zip, "$zip.id" }
if ($codigo) { throw 'No se pudo compilar el launcher' }
"Listo: $Destino\$nombre"
