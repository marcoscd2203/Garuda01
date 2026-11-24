<#
  Compila "Configurar AC6.exe" con el compilador de C# que trae Windows
  (.NET Framework 4.x). Por defecto los deja en E:\AC6\AC6Recomp.
    build-config.ps1 [-Destino <carpeta>]
#>
param([string]$Destino = (Join-Path $PSScriptRoot '..\..\..\..\..\AC6Recomp'), [switch]$Vulkan)
$ErrorActionPreference = 'Stop'
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$src = @((Join-Path $PSScriptRoot 'Config.cs'), (Join-Path $PSScriptRoot 'Tabs.cs'), (Join-Path $PSScriptRoot 'Theme.cs'), (Join-Path $PSScriptRoot 'Builder.cs'))
$refs = '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.Core.dll'
$Destino = [IO.Path]::GetFullPath($Destino)
New-Item -ItemType Directory -Force $Destino | Out-Null
$comun = @('/nologo', '/target:winexe', '/optimize+', '/codepage:65001', '/nowarn:169,414,649')
if ($Vulkan) { $comun += '/define:AC6_VULKAN' }
$icono = Join-Path $PSScriptRoot $(if ($Vulkan) { '..\garuda.ico' } else { 'config.ico' })

$nombre = if ($Vulkan) { 'AC6 Vulkan.exe' } else { 'Configurar AC6.exe' }
$fondo = Join-Path $PSScriptRoot 'fondo-config-4k.png'
& $csc @comun @refs "/win32icon:$icono" "/resource:$icono,AC6.Config.Icon.ico" "/resource:$fondo,AC6.Config.Background.png" "/out:$Destino\$nombre" @src
if ($LASTEXITCODE) { throw 'No se pudo compilar el launcher' }
"Listo: $Destino\$nombre"
