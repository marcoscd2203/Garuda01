<#
  Junta en un zip todo lo que hace falta para compilar el motor Vulkan (lo incluye AC6 Vulkan.exe):
  Source (lo que sigue git), FidelityFX, herramientas, textos y la parte usada de los SDK.
  Sin contenido del juego y sin la receta de shaders ni los pipelines de D3D12.
    empaquetar.ps1 -Salida <zip> [-Base <carpeta con herramientas, localizacion, remaster y sdk>]
#>
param([Parameter(Mandatory)][string]$Salida,
      [string]$Base = (Join-Path $PSScriptRoot '..\..\..\..\paquete'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$src = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..'))
$Base = [IO.Path]::GetFullPath($Base)
$lista = [Collections.Generic.SortedDictionary[string, string]]::new([StringComparer]::Ordinal)

# Código: lo que sigue git, menos el propio launcher y la documentación.
$fuera = '^(\.github/|docs/|packaging/ac6/config/|thirdparty/fidelityfx-sdk$|thirdparty/rexglue-sdk/\.github/)'
# Lo que la compilación no lee (comprobado con «ninja -t deps/inputs» el 28/11/2026; ~70 MB menos en el paquete):
# pruebas y documentación del SDK (REXGLUE_BUILD_TESTS está en OFF; las binutils de PowerPC solo las usan las
# pruebas), las bibliotecas de FFmpeg que no se compilan (solo libavutil y libavcodec, más 5 cabeceras de
# libavformat) y las pruebas y ejemplos de SDL3, glslang y SPIRV-Tools.
$fuera += '|^thirdparty/rexglue-sdk/(tools/binutils|tests|docs)/' +
          '|^thirdparty/rexglue-sdk/thirdparty/(catch2/|FFmpeg/(doc|tests|fftools|libavdevice|libavfilter|libpostproc|libswscale|libavresample|libswresample)/' +
          '|sdl3/(test|examples|docs|VisualC[^/]*|Xcode|android-project)/|glslang/Test/|spirv-tools/test/)'
# También los archivos nuevos aún sin «git add» (sin ellos el paquete no compila: faltó src/ac6_cutscene.cpp).
foreach ($f in (& git -C $src -c core.quotepath=off ls-files)) {
    if ($f -notmatch $fuera -and [IO.File]::Exists("$src\$f")) { $lista["Source/$f"] = "$src\$f" }
}
foreach ($f in (& git -C $src -c core.quotepath=off ls-files --others --exclude-standard)) {
    # Solo código (no las salidas de pruebas que queden sueltas en el árbol).
    if ($f -notmatch $fuera -and $f -match '\.(cpp|c|cc|h|hpp|inl|inc|cmake|txt|toml|json|py|rc|hlsl|glsl)$' -and
        [IO.File]::Exists("$src\$f")) { $lista["Source/$f"] = "$src\$f" }
}
# Cada fuente que nombra el CMakeLists.txt del port tiene que ir en el paquete.
$faltan = [regex]::Matches((Get-Content "$src\CMakeLists.txt" -Raw), '(?<![\w/$])src/[\w/.-]+\.(?:cpp|c|h|hpp|rc)\b') |
    ForEach-Object { $_.Value } | Sort-Object -Unique | Where-Object { -not $lista.ContainsKey("Source/$_") }
if ($faltan) { throw "Faltan en el paquete (¿borrados o ignorados?): $($faltan -join ', ')" }
function Agregar([string]$de, [string]$a, [string]$excepto = '^$') {
    if (-not (Test-Path -LiteralPath $de)) { throw "Falta $de" }
    $it = Get-Item -LiteralPath $de -Force
    if (-not $it.PSIsContainer) { $lista[$a] = $it.FullName; return }
    foreach ($x in Get-ChildItem -LiteralPath $de -Recurse -File -Force) {
        $r = $x.FullName.Substring($it.FullName.Length).TrimStart('\').Replace('\', '/')
        if ($r -notmatch $excepto) { $lista["$a/$r"] = $x.FullName }
    }
}
$ffx = "$src\thirdparty\fidelityfx-sdk"
Agregar "$ffx\ffx-api\include" 'Source/thirdparty/fidelityfx-sdk/ffx-api/include'
foreach ($n in 'amd_fidelityfx_dx12.dll', 'amd_fidelityfx_dx12.lib', 'amd_fidelityfx_vk.dll') {
    Agregar "$ffx\PrebuiltSignedDLL\$n" "Source/thirdparty/fidelityfx-sdk/PrebuiltSignedDLL/$n"
}
if (Test-Path "$ffx\sdk\include") { Agregar "$ffx\sdk\include" 'Source/thirdparty/fidelityfx-sdk/sdk/include' }
Agregar "$ffx\LICENSE.txt" 'Source/thirdparty/fidelityfx-sdk/LICENSE.txt'
Agregar "$src\thirdparty\xenosrecomp\LICENSE.md" 'Source/thirdparty/xenosrecomp/LICENSE.md'

# D3D12 fuera: receta de shaders, pipelines y la herramienta que los junta.
Agregar "$Base\herramientas" 'herramientas' '(^|/)__pycache__/|receta-shaders\.json$|\.xpso$|\.xsh$|^pack_pipelines\.py$|^stfs\.py$'
Agregar "$Base\localizacion" 'localizacion'
Agregar "$Base\remaster" 'remaster' '^(texturas|volcado[^/]*)/'
foreach ($n in 'DLSS/LICENSE.txt', 'DLSS/include', 'DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib',
               'DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll', 'XeSS/LICENSE.txt', 'XeSS/inc', 'XeSS/bin/libxess.dll',
               'FSR/license.md', 'FSR/amd_fidelityfx_loader_dx12.dll', 'FSR/amd_fidelityfx_upscaler_dx12.dll',
               # FSR 3.1.6 y su generación de cuadros (motor Vulkan): sin ellas el launcher instalaba el juego sin FSR 3.
               'FSR/amd_fidelityfx_loader_vk.dll', 'FSR/amd_fidelityfx_upscaler_vk.dll',
               'FSR/amd_fidelityfx_framegeneration_vk.dll') {
    Agregar "$Base\sdk\$n" "sdk/$n"
}

$prohibido = $lista.Keys | Where-Object { $_ -match '\.(xex|iso|xsh|xpso|pac|tbl|pak)$|^Source/(assets|generated|out)/|textos-en\.json$' }
if ($prohibido) { throw "No debe ir en el paquete: $($prohibido -join ', ')" }
# Virus Mofksys: ningún ejecutable infectado puede entrar.
foreach ($f in $lista.Values) {
    if ($f -match '\.(exe|dll)$' -and [Diagnostics.FileVersionInfo]::GetVersionInfo($f).OriginalFilename -match 'TJproj') { throw "INFECTADO: $f" }
}

# Huella del contenido: el launcher avisa de recompilar solo cuando cambia de verdad.
$h = [Security.Cryptography.IncrementalHash]::CreateHash('SHA256')
foreach ($k in $lista.Keys) {
    $h.AppendData([Text.Encoding]::UTF8.GetBytes("$k`n"))
    $h.AppendData([Security.Cryptography.SHA256]::HashData([IO.File]::ReadAllBytes($lista[$k])))
}
$id = [Convert]::ToHexString($h.GetHashAndReset()).ToLowerInvariant().Substring(0, 24)

New-Item -ItemType Directory -Force (Split-Path $Salida) | Out-Null
if (Test-Path -LiteralPath $Salida) { Remove-Item -LiteralPath $Salida }
$z = [IO.Compression.ZipFile]::Open($Salida, 'Create')
try {
    foreach ($k in $lista.Keys) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $lista[$k], $k, 'Optimal')
    }
} finally { $z.Dispose() }
[IO.File]::WriteAllText("$Salida.id", $id)
"Paquete: $($lista.Count) archivos, $([math]::Round((Get-Item -LiteralPath $Salida).Length / 1MB, 1)) MB, $id"
