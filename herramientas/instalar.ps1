<#
  Instala la última compilación en la carpeta del juego (E:\AC6\Garuda-Vulkan\juego por defecto).
    herramientas\instalar.ps1
    herramientas\instalar.ps1 -Destino 'E:\AC6\AC6Recomp' -Preset win-amd64-relwithdebinfo
  No copia la ISO: ac6recomp.toml apunta a ella con game_iso. Las partidas siguen en la
  carpeta de usuario por defecto (Documentos\ac6recomp). Si ya hay un ac6recomp.toml se
  conserva; solo se añaden game_iso y dlc_dir si faltan.
#>
param(
    [string]$Destino = 'E:\AC6\Garuda-Vulkan\juego',   # entorno Vulkan: nunca E:\AC6\AC6Recomp
    [string]$Preset  = 'win-amd64-relwithdebinfo',
    [string]$Iso     = '',
    [string]$Dlc     = 'E:\Ace Combat 6\dlc'
)
$ErrorActionPreference = 'Stop'
$raiz   = Split-Path $PSScriptRoot -Parent
$source = Join-Path $raiz 'Source'
$build  = Join-Path $source "out\build\$Preset"
$exe    = Get-ChildItem $build -Filter Garuda.exe -Recurse | Select-Object -First 1
if (-not $exe) { throw "No hay Garuda.exe en $build (ejecuta herramientas\compilar.ps1)" }
$instalado = Join-Path ([IO.Path]::GetFullPath($Destino)) 'Garuda.exe'
$legacy = Join-Path ([IO.Path]::GetFullPath($Destino)) 'ac6recomp.exe'
if (Get-Process Garuda, ac6recomp -ErrorAction SilentlyContinue | Where-Object { $_.Path -in $instalado, $legacy }) {
    throw 'El juego está abierto desde la carpeta de destino; ciérralo antes de instalar'
}
if (-not $Iso) {
    $Iso = Get-ChildItem (Split-Path $raiz -Parent) -Filter *.iso | Select-Object -First 1 -ExpandProperty FullName
}

New-Item -ItemType Directory -Force $Destino | Out-Null
# El launcher compila solo con las herramientas incluidas (sin Visual Studio): dentro de la carpeta del juego, un
# enlace a las del proyecto (donde el setup instala las suyas), sin copiarlas. El enlace antiguo, junto al
# launcher, se quita (solo el enlace: las herramientas del proyecto no se tocan).
$kitViejo = Join-Path (Split-Path ([IO.Path]::GetFullPath($Destino)) -Parent) 'herramientas-compilador'
if ((Test-Path $kitViejo) -and ((Get-Item $kitViejo -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    [IO.Directory]::Delete($kitViejo, $false)
    "Quitado el enlace antiguo: $kitViejo"
}
$kitLanzador = Join-Path ([IO.Path]::GetFullPath($Destino)) 'herramientas-compilador'
$kitProyecto = Join-Path $raiz 'herramientas-compilador'
if (-not (Test-Path $kitLanzador) -and (Test-Path (Join-Path $kitProyecto 'llvm\bin\clang.exe'))) {
    New-Item -ItemType Junction -Path $kitLanzador -Target $kitProyecto | Out-Null
    "Herramientas para el launcher: $kitLanzador -> $kitProyecto"
}
# Respaldo del exe instalado antes de reemplazarlo.
$viejo = Join-Path $Destino 'Garuda.exe'
if (Test-Path $viejo) {
    $resp = Join-Path $raiz ("respaldos\version-{0:yyyyMMdd-HHmmss}" -f (Get-Item $viejo).LastWriteTime)
    if (-not (Test-Path $resp)) {
        New-Item -ItemType Directory -Force $resp | Out-Null
        Copy-Item $viejo $resp
    }
}
Copy-Item $exe.FullName $Destino -Force
$pdb = [IO.Path]::ChangeExtension($exe.FullName, '.pdb')
if (Test-Path $pdb) { Copy-Item $pdb $Destino -Force }
# DLL que deje la compilación junto al exe (si las hay). Las _dx12 eran del motor D3D12 (quitado el 29/11/2026):
# no se copian y se borran las de instalaciones anteriores.
Get-ChildItem $exe.DirectoryName -Filter *.dll | Where-Object Name -notlike '*_dx12.dll' | Copy-Item -Destination $Destino -Force
Get-ChildItem $Destino -Filter 'amd_fidelityfx*_dx12.dll' | Remove-Item -Force -ErrorAction SilentlyContinue
# DXC (traducción de shaders a SPIR-V del renderer Vulkan propio), del SDK de Vulkan.
if ($env:VULKAN_SDK) {
    foreach ($dll in 'dxcompiler.dll', 'dxil.dll') {
        $src = Join-Path $env:VULKAN_SDK "Bin\$dll"
        if (Test-Path $src) { Copy-Item $src $Destino -Force }
    }
}
$seed = Join-Path $exe.DirectoryName 'cache-seed'
if (Test-Path -LiteralPath $seed -PathType Container) {
    Copy-Item -LiteralPath $seed -Destination $Destino -Recurse -Force
}

# Caché de shaders: va junto al exe. La primera vez se trae la de la instalación anterior
# para no volver a compilar los shaders ya vistos (menos tirones al empezar).
$cache = Join-Path $Destino 'cache'
$cacheVieja = 'E:\Ace Combat 6\cache'
if (-not (Test-Path $cache) -and (Test-Path $cacheVieja)) {
    Copy-Item $cacheVieja $cache -Recurse
    'Caché de shaders copiada de {0} ({1:n1} MB)' -f $cacheVieja,
        ((Get-ChildItem $cache -Recurse -File | Measure-Object Length -Sum).Sum / 1MB)
}

# Traducción propia al español neutro (se usa al elegir Español en Configurar AC6).
$pak = Join-Path $raiz 'traduccion\es-419\ac6_es419.pak'
if (Test-Path $pak) {
    $dpak = Join-Path $Destino 'traduccion\es-419'
    New-Item -ItemType Directory -Force $dpak | Out-Null
    Copy-Item $pak $dpak -Force
}

# Remasterización de los menús (texturas 3x por clave de contenido; ac6_remaster). Se generan
# con herramientas\remaster\remasterizar.py a partir del juego: igual que la traducción, no van
# en el zip publicado. Se copian solo las nuevas o cambiadas y se quitan las que ya no existen.
$rem = Join-Path $raiz 'remaster\texturas'
if (Test-Path $rem) {
    $drem = Join-Path $Destino 'remaster'
    New-Item -ItemType Directory -Force $drem | Out-Null
    robocopy $rem $drem *.dds /MIR /XD videos /NJH /NJS /NDL /NFL /NP | Out-Null   # videos: abajo
    if ($LASTEXITCODE -ge 8) { throw "Falló la copia de la remasterización (robocopy $LASTEXITCODE)" }
    $global:LASTEXITCODE = 0
}

# La apertura remasterizada (herramientas\remaster\video.py, paso «videos» de generar.py): remaster\videos\*.mp4.
$vid = Join-Path $raiz 'remaster\videos'
if (Test-Path $vid) {
    $dvid = Join-Path $Destino 'remaster\videos'
    New-Item -ItemType Directory -Force $dvid | Out-Null
    robocopy $vid $dvid *.mp4 /MIR /NJH /NJS /NDL /NFL /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Falló la copia de los videos remasterizados (robocopy $LASTEXITCODE)" }
    $global:LASTEXITCODE = 0
}

# Iconos de botones de Xbox Series, PlayStation y Switch (ac6_pad_glyphs): dibujo propio, generado con
# herramientas\glifos\dibujar-glifos.py. Van también en el zip publicado.
$gli = Join-Path $raiz 'glifos'
if (Test-Path $gli) {
    $dgli = Join-Path $Destino 'glifos'
    New-Item -ItemType Directory -Force $dgli | Out-Null
    robocopy $gli $dgli *.dds /MIR /NJH /NJS /NDL /NFL /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Falló la copia de los iconos de botones (robocopy $LASTEXITCODE)" }
    $global:LASTEXITCODE = 0
}

# Licencias y créditos.
$lic = Join-Path $Destino 'licencias'
New-Item -ItemType Directory -Force $lic | Out-Null
Copy-Item (Join-Path $source 'LICENSE') (Join-Path $lic 'AC6_recomp-LICENSE.txt') -Force
Copy-Item (Join-Path $source 'thirdparty\rexglue-sdk\LICENSE') (Join-Path $lic 'rexglue-sdk-LICENSE.txt') -Force
Copy-Item (Join-Path $source 'thirdparty\plume\LICENSE') (Join-Path $lic 'plume-LICENSE.txt') -Force
Copy-Item (Join-Path $source 'thirdparty\xenosrecomp\LICENSE.md') (Join-Path $lic 'XenosRecomp-LICENSE.txt') -Force
# Asignaciones de mandos de SDL (mandos que no son XInput).
$sdl = Join-Path $source 'packaging\ac6\sdl'
if (Test-Path (Join-Path $sdl 'gamecontrollerdb.txt')) {
    Copy-Item (Join-Path $sdl 'gamecontrollerdb.txt') $Destino -Force
    Copy-Item (Join-Path $sdl 'SDL_GameControllerDB-LICENSE.txt') $lic -Force
}
Copy-Item (Join-Path $source 'packaging\ac6\licencias\ATTRIBUTION.txt') $lic -Force
# dxcompiler.dll (DirectXShaderCompiler, licencia LLVM/NCSA y MIT).
Copy-Item (Join-Path $source 'packaging\ac6\licencias\DXC-LICENSE.txt') $lic -Force
# Orden de lectura de la ISO para la precarga de la primera partida (disc_preload.cpp).
$precarga = Join-Path $source 'packaging\ac6\precarga-disco-inicial.txt'
if (Test-Path $precarga) { Copy-Item $precarga $Destino -Force }
# Bibliotecas compiladas dentro de Garuda.exe (igual que CopyLicenses en Builder.cs del launcher).
$terceros = Join-Path $lic 'terceros'
New-Item -ItemType Directory -Force $terceros | Out-Null
foreach ($d in Get-ChildItem (Join-Path $source 'thirdparty\rexglue-sdk\thirdparty') -Directory) {
    if ($d.Name -eq 'catch2') { continue }
    foreach ($f in Get-ChildItem $d.FullName -File | Where-Object { $_.Name -match '^(LICENSE|COPYING)(\.[\w.]+)?$' }) {
        if ($d.Name -eq 'FFmpeg' -and $f.Name -notmatch 'LGPL' -and $f.Name -match 'GPL') { continue }
        $ext = if ($f.Name -match '\.(txt|md)$') { '' } else { '.txt' }
        Copy-Item $f.FullName (Join-Path $terceros "$($d.Name)-$($f.Name)$ext") -Force
    }
}
# DLL de terceros junto al juego (las copia la compilación): sus licencias.
$sdk = Join-Path $raiz 'paquete\sdk'
foreach ($p in @(@('DLSS\LICENSE.txt', 'DLSS-LICENSE.txt'), @('XeSS\LICENSE.txt', 'XeSS-LICENSE.txt'), @('FSR\license.md', 'FSR-LICENSE.md'))) {
    $o = Join-Path $sdk $p[0]
    if (Test-Path $o) { Copy-Item $o (Join-Path $lic $p[1]) -Force }
}

# Configuración: crear o completar sin pisar lo que el usuario ya tenga.
$toml = Join-Path $Destino 'ac6recomp.toml'
$previo = 'E:\Ace Combat 6\ac6recomp.toml'   # instalación anterior: se toma como base la primera vez
[string[]]$lineas = if (Test-Path $toml) { Get-Content $toml }
                    elseif (Test-Path $previo) { Get-Content $previo }
                    else { '# Configuración de AC6Recomp' }
function Fijar($nombre, $valor) {
    if (-not ($script:lineas -match "^\s*$nombre\s*=")) { $script:lineas += "$nombre = $valor" }
}
if ($Iso) { Fijar 'game_iso' ('"' + ($Iso -replace '\\', '/') + '"') }
if ($Dlc -and (Test-Path $Dlc)) { Fijar 'dlc_dir' ('"' + ($Dlc -replace '\\', '/') + '"') }
# Solo se reescribe si cambia algo, en UTF-8 sin BOM y con CRLF (como lo guarda el juego).
$nuevo = ($lineas -join "`r`n") + "`r`n"
$actual = if (Test-Path $toml) { [IO.File]::ReadAllText($toml) } else { '' }
if ($nuevo -ne $actual) { [IO.File]::WriteAllText($toml, $nuevo, (New-Object Text.UTF8Encoding $false)) }

$sha = (Get-FileHash (Join-Path $Destino 'Garuda.exe')).Hash.Substring(0, 12)
if (Test-Path -LiteralPath $legacy) {
    $migration = Join-Path $raiz ('respaldos\antes-de-Garuda-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $migration | Out-Null
    $legacyPdb = [IO.Path]::ChangeExtension($legacy, '.pdb')
    if (Test-Path -LiteralPath $legacyPdb) {
        Move-Item -LiteralPath $legacyPdb -Destination $migration
    }
    Move-Item -LiteralPath $legacy -Destination $migration
    "Ejecutable anterior archivado en $migration"
}
# El launcher (AC6 Vulkan.exe) va en la carpeta de arriba y lleva las opciones nuevas: se rehace también.
$lanzador = Split-Path $Destino -Parent
& pwsh -NoProfile -File (Join-Path $PSScriptRoot '..\Source\packaging\ac6\config\build-config.ps1') -Vulkan -Destino $lanzador | Out-Null
if ($LASTEXITCODE) { throw "No se pudo compilar el launcher en $lanzador" }
"Instalado en $Destino (Garuda.exe {0:n1} MB, SHA-256 $sha…)" -f ($exe.Length / 1MB)
"Launcher: $lanzador\AC6 Vulkan.exe"
