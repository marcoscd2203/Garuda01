<#
  Arma la carpeta de herramientas portátiles del compilador (sin instalar Visual Studio en el PC de destino):
    herramientas-compilador\
      llvm\       clang, lld-link, llvm-lib/ar/rc/mt y las cabeceras de clang       (LLVM, se puede redistribuir)
      cmake\      CMake                                                             (BSD, se puede redistribuir)
      ninja\      ninja.exe                                                         (Apache, se puede redistribuir)
      microsoft\  cabeceras y bibliotecas x64 de C/C++ (MSVC) y del Windows SDK     (licencia de Microsoft: SOLO
                  para la instalación local; no se publica. En otro PC el compilador las baja de Microsoft)
    herramientas\preparar-herramientas.ps1                # todo, desde lo instalado en este PC
    herramientas\preparar-herramientas.ps1 -SinMicrosoft  # solo lo redistribuible
#>
param([string]$Destino = '', [switch]$SinMicrosoft)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
if (-not $Destino) { $Destino = Join-Path $raiz 'herramientas-compilador' }
New-Item -ItemType Directory -Force $Destino | Out-Null

function Copiar($desde, $hasta, [string[]]$archivos) {
    New-Item -ItemType Directory -Force $hasta | Out-Null
    foreach ($a in $archivos) {
        $o = Get-Item -LiteralPath (Join-Path $desde $a); $d = Join-Path $hasta $a
        if ((Test-Path $d) -and (Get-Item $d).Length -eq $o.Length -and (Get-Item $d).LastWriteTime -eq $o.LastWriteTime) { continue }
        Copy-Item -LiteralPath $o.FullName -Destination $hasta -Force
    }
}
function Arbol($desde, $hasta) {
    New-Item -ItemType Directory -Force $hasta | Out-Null
    robocopy $desde $hasta /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy falló: $desde" }
}

# LLVM: solo lo que usa la compilación.
$llvm = 'C:\Program Files\LLVM'
if (-not (Test-Path "$llvm\bin\clang.exe")) { throw 'Falta LLVM en este PC' }
Copiar "$llvm\bin" "$Destino\llvm\bin" @('clang.exe', 'lld-link.exe', 'llvm-ar.exe', 'llvm-rc.exe', 'llvm-mt.exe')
# clang++, llvm-lib y llvm-ranlib son clang y llvm-ar con otro nombre (eligen el modo por el nombre): no se llevan
# (150 MB). compilar.ps1 y el lanzador los crean como enlaces duros al usar el kit.
foreach ($n in 'clang++.exe', 'llvm-lib.exe', 'llvm-ranlib.exe') { Remove-Item "$Destino\llvm\bin\$n" -Force -EA SilentlyContinue }
$ver = (Get-ChildItem "$llvm\lib\clang" -Directory | Select-Object -First 1).Name
Arbol "$llvm\lib\clang\$ver\include" "$Destino\llvm\lib\clang\$ver\include"
Copiar "$llvm\lib\clang\$ver\lib\windows" "$Destino\llvm\lib\clang\$ver\lib\windows" @('clang_rt.builtins-x86_64.lib')
if (Test-Path "$llvm\LICENSE.TXT") { Copy-Item "$llvm\LICENSE.TXT" "$Destino\llvm\" -Force }

# CMake y ninja.
$cm = Split-Path (Split-Path (Get-Command cmake).Source)
Arbol "$cm\bin" "$Destino\cmake\bin"
Arbol "$cm\share" "$Destino\cmake\share"
Get-ChildItem "$Destino\cmake\bin" -Filter 'cmake-gui.exe' | Remove-Item -Force
Get-ChildItem "$Destino\cmake\share" -Directory -Filter 'doc' -Recurse -EA SilentlyContinue | Remove-Item -Recurse -Force
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$ninja = (Get-Command ninja -EA SilentlyContinue).Source
if (-not $ninja -and $vs) { $ninja = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe' }
Copiar (Split-Path $ninja) "$Destino\ninja" @('ninja.exe')

# Python (glslang genera build_info.h con él): el de este PC sin pruebas, paquetes ni documentación (PSF).
$py = (& python -c 'import sys;print(sys.base_prefix)').Trim()
New-Item -ItemType Directory -Force "$Destino\python" | Out-Null
Get-ChildItem $py -File | Where-Object { $_.Extension -in '.exe', '.dll' -or $_.Name -eq 'LICENSE.txt' } | Copy-Item -Destination "$Destino\python" -Force
Arbol "$py\DLLs" "$Destino\python\DLLs"
New-Item -ItemType Directory -Force "$Destino\python\Lib" | Out-Null
robocopy "$py\Lib" "$Destino\python\Lib" /E /XD test tests idlelib tkinter turtledemo site-packages __pycache__ ensurepip /NFL /NDL /NJH /NJS /NP | Out-Null
# Módulos que usa herramientas\contenido (generar el contenido desde la ISO): numpy, Pillow y xxhash.
foreach ($mod in 'numpy', 'PIL', 'xxhash') {
    $dir = (& python -c "import $mod,os;print(os.path.dirname($mod.__file__))").Trim()
    $sp = Split-Path $dir
    Arbol $dir "$Destino\python\Lib\site-packages\$mod"
    Get-ChildItem $sp -Directory | Where-Object { $_.Name -like "$mod.libs" -or $_.Name -like "$mod-*.dist-info" -or
        ($mod -eq 'PIL' -and $_.Name -like 'pillow*') } | ForEach-Object { Arbol $_.FullName "$Destino\python\Lib\site-packages\$($_.Name)" }
}
Get-ChildItem "$Destino\python" -Recurse -Directory -Filter __pycache__ | Remove-Item -Recurse -Force

# Traductor de shaders HLSL -> SPIR-V (dxcompiler.dll del Vulkan SDK; licencia LLVM/NCSA, se puede redistribuir).
$vk = $env:VULKAN_SDK
if (-not $vk) { $vk = [Environment]::GetEnvironmentVariable('VULKAN_SDK', 'Machine') }
if ($vk -and (Test-Path "$vk\Bin\dxcompiler.dll")) { Copiar "$vk\Bin" "$Destino\dxc" @('dxcompiler.dll') }
else { Write-Warning 'No se encontró el Vulkan SDK: el kit queda sin dxcompiler.dll' }

if (-not $SinMicrosoft) {
    # MSVC: cabeceras y bibliotecas x64 de publicación (sin depuración, sin clang_rt ni pdb).
    $msvcRoot = Join-Path $vs 'VC\Tools\MSVC'
    $msvc = Join-Path $msvcRoot ((Get-ChildItem $msvcRoot -Directory | Sort-Object Name | Select-Object -Last 1).Name)
    $m = "$Destino\microsoft\msvc"
    Arbol "$msvc\include" "$m\include"
    New-Item -ItemType Directory -Force "$m\lib\x64" | Out-Null
    Get-ChildItem "$msvc\lib\x64" -File -Filter *.lib |
        # Fuera las estáticas de depuración (libcmtd, libcpmtd...); las de importación de depuración (msvcrtd...)
        # sí: sin ellas falla la prueba de LTO de CMake y el juego sale sin LTO.
        Where-Object { $_.Name -notmatch '^clang_rt' -and $_.Name -notmatch '^lib\w*d[01]?\.lib$' } |
        Copy-Item -Destination "$m\lib\x64" -Force
    # Windows SDK: cabeceras ucrt/um/shared/winrt y bibliotecas ucrt/um x64.
    $kits = "${env:ProgramFiles(x86)}\Windows Kits\10"
    $sdk = (Get-ChildItem "$kits\Lib" -Directory | Where-Object { Test-Path "$($_.FullName)\um\x64\kernel32.lib" } |
            Sort-Object Name | Select-Object -Last 1).Name
    $s = "$Destino\microsoft\sdk"
    foreach ($d in 'ucrt', 'um', 'shared', 'winrt') { Arbol "$kits\Include\$sdk\$d" "$s\include\$d" }
    foreach ($d in 'ucrt', 'um') { Arbol "$kits\Lib\$sdk\$d\x64" "$s\lib\$d\x64" }
    "msvc=$(Split-Path $msvc -Leaf)`nsdk=$sdk" | Set-Content "$Destino\microsoft\versiones.txt" -Encoding ascii
    # Lo que una compilación /MD de x64 con clang no usa (como MsKit.Prune): .idl, las proyecciones WinRT (windows.*.h)
    # que no incluyen ni las demás cabeceras de winrt (wrl, inspectable...) ni windows.gaming.input.h (mandos de SDL3),
    # las estáticas de publicación y las de C++/CLI. Las de importación de depuración (msvcrtd, ucrtd...) se quedan:
    # las pide la prueba de LTO de CMake.
    Get-ChildItem "$Destino\microsoft" -Recurse -File -Filter '*.idl' | Remove-Item -Force
    $todos = @{}
    Get-ChildItem "$s\include\winrt" -File -Filter '*.h' | ForEach-Object { $todos[$_.Name.ToLowerInvariant()] = $_.FullName }
    $pend = [Collections.Generic.Stack[string]]::new()
    foreach ($n in $todos.Keys) { if (-not $n.StartsWith('windows.')) { $pend.Push($n) } }
    $pend.Push('windows.gaming.input.h')
    $usar = @{}
    while ($pend.Count) {
        $n = $pend.Pop()
        if ($usar.ContainsKey($n) -or -not $todos.ContainsKey($n)) { continue }
        $usar[$n] = $true
        foreach ($x in [regex]::Matches([IO.File]::ReadAllText($todos[$n]), '(?m)^\s*#\s*include\s*[<"]([^>"]+)[>"]')) {
            $pend.Push([IO.Path]::GetFileName($x.Groups[1].Value).ToLowerInvariant())
        }
    }
    foreach ($n in @($todos.Keys)) { if ($n.StartsWith('windows.') -and -not $usar.ContainsKey($n)) { Remove-Item $todos[$n] -Force } }
    Get-ChildItem "$m\lib\x64" -File | Where-Object { $_.Name -match '^(libcmt|libcpmt|libconcrt|libvcruntime|msvcmrt|vccorlib|vcamp|ptrustm)' } |
        Remove-Item -Force
    Get-ChildItem "$s\lib\ucrt\x64" -File -Filter 'libucrt*' | Remove-Item -Force
}
$mb = (Get-ChildItem $Destino -Recurse -File | Measure-Object Length -Sum).Sum / 1MB
"Herramientas en $Destino ({0:n0} MB)" -f $mb
