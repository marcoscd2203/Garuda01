# Compila el configurador del motor Vulkan (en juego) y sus accesos de E:\AC6.
param([string]$Destino = (Join-Path $PSScriptRoot '..\..\..\..\..'))
$ErrorActionPreference = 'Stop'
$Destino = [IO.Path]::GetFullPath($Destino)
& (Join-Path $PSScriptRoot 'build-config.ps1') -Destino (Join-Path $Destino 'AC6Recomp-vulkan\juego') -Vulkan
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$src = Join-Path $PSScriptRoot 'Acceso.cs'
$comun = '/nologo', '/target:winexe', '/optimize+', '/codepage:65001', '/r:System.Windows.Forms.dll'
& $csc @comun "/win32icon:$(Join-Path $PSScriptRoot '..\garuda.ico')" "/out:$Destino\Garuda Vulkan.exe" $src
if ($LASTEXITCODE) { throw 'No se pudo compilar Garuda Vulkan.exe' }
& $csc @comun /define:CONFIG "/win32icon:$(Join-Path $PSScriptRoot 'config.ico')" "/out:$Destino\Configurar Vulkan.exe" $src
if ($LASTEXITCODE) { throw 'No se pudo compilar Configurar Vulkan.exe' }
"Listos: $Destino\Garuda Vulkan.exe y $Destino\Configurar Vulkan.exe"
