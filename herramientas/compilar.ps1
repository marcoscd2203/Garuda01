<#
  Compila Garuda.exe desde Source (AC6_recomp de sal063 + ReXGlue).
    herramientas\compilar.ps1           # incremental; genera el código si falta Source\generated
    herramientas\compilar.ps1 -Limpio   # borra Source\out y Source\generated y empieza de cero
    herramientas\compilar.ps1 -Preset win-amd64-release
  El registro queda en registros\compilar-<fecha>.log
#>
param(
    [switch]$Limpio,
    [switch]$Codegen,  # regenera el código recompilado (tras cambiar ac6recomp_config.toml)
    [string]$Preset = 'win-amd64-relwithdebinfo',
    [string]$Fuente = ''   # otra carpeta de código (p. ej. el worktree Source-mingw); por defecto Source
)
$ErrorActionPreference = 'Stop'
$raiz   = Split-Path $PSScriptRoot -Parent
$source = if ($Fuente) { (Resolve-Path $Fuente).Path } else { Join-Path $raiz 'Source' }
$log    = Join-Path $raiz ("registros\compilar-{0:yyyyMMdd-HHmmss}.log" -f (Get-Date))

# Entorno x64 de Visual Studio (enlazador, Windows SDK) + LLVM + ninja. Sin Visual Studio (o con
# AC6_HERRAMIENTAS_INCLUIDAS=1) se usa el kit portátil herramientas-compilador\ (como compilar-portatil.ps1).
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$kit = Join-Path $raiz 'herramientas-compilador'
$usarKit = (Test-Path (Join-Path $kit 'llvm\bin\clang.exe')) -and
    ($env:AC6_HERRAMIENTAS_INCLUIDAS -eq '1' -or (-not $env:VCINSTALLDIR -and -not (Test-Path $vswhere)))
$kitCmake = @()
if ($usarKit) {
    $h = (Resolve-Path $kit).Path
    $sdk = "$h\microsoft\sdk"; $msvc = "$h\microsoft\msvc"
    $env:INCLUDE = "$msvc\include;$sdk\include\ucrt;$sdk\include\um;$sdk\include\shared;$sdk\include\winrt"
    $env:LIB = "$msvc\lib\x64;$sdk\lib\ucrt\x64;$sdk\lib\um\x64"
    $env:PATH = "$h\llvm\bin;$h\python;$h\cmake\bin;$h\ninja;$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
    foreach ($v in 'VCINSTALLDIR', 'VCToolsInstallDir', 'WindowsSdkDir', 'VSINSTALLDIR', 'LIBPATH', 'EXTERNAL_INCLUDE', 'VULKAN_SDK', 'PYTHONHOME', 'PYTHONPATH') { Remove-Item "env:$v" -EA SilentlyContinue }
    $f = { param($p) $p -replace '\\', '/' }
    # clang++, llvm-lib y llvm-ranlib no van en el kit (son clang y llvm-ar con otro nombre): enlaces duros.
    foreach ($par in @(('clang.exe', 'clang++.exe'), ('llvm-ar.exe', 'llvm-lib.exe'), ('llvm-ar.exe', 'llvm-ranlib.exe'))) {
        $d = "$h\llvm\bin\$($par[1])"
        if (Test-Path $d) { continue }
        try { New-Item -ItemType HardLink -Path $d -Target "$h\llvm\bin\$($par[0])" -EA Stop | Out-Null }
        catch { Copy-Item "$h\llvm\bin\$($par[0])" $d }  # disco sin enlaces duros (FAT/exFAT)
    }
    $kitCmake = @("-DCMAKE_MAKE_PROGRAM=$(& $f "$h\ninja\ninja.exe")",
        "-DCMAKE_C_COMPILER=$(& $f "$h\llvm\bin\clang.exe")", "-DCMAKE_CXX_COMPILER=$(& $f "$h\llvm\bin\clang++.exe")",
        "-DCMAKE_RC_COMPILER=$(& $f "$h\llvm\bin\llvm-rc.exe")", "-DCMAKE_LINKER=$(& $f "$h\llvm\bin\lld-link.exe")",
        "-DCMAKE_AR=$(& $f "$h\llvm\bin\llvm-ar.exe")", "-DCMAKE_MT=$(& $f "$h\llvm\bin\llvm-mt.exe")",
        "-DPython3_EXECUTABLE=$(& $f "$h\python\python.exe")", "-DPYTHON_EXECUTABLE=$(& $f "$h\python\python.exe")",
        '-DCMAKE_C_FLAGS=-march=x86-64-v3 -w -fms-compatibility-version=19.44',
        '-DCMAKE_CXX_FLAGS=-march=x86-64-v3 -w -fms-compatibility-version=19.44')
    # Una caché configurada con otras herramientas (rutas que ya no existen) se rehace.
    $cache = Join-Path $source "out\build\$Preset\CMakeCache.txt"
    if (Test-Path $cache) {
        $m = Select-String $cache -Pattern '^CMAKE_LINKER:[A-Z]+=(.*)$' | Select-Object -First 1
        $linker = if ($m) { $m.Matches[0].Groups[1].Value } else { '' }
        if ($linker -and $linker -ne (& $f "$h\llvm\bin\lld-link.exe")) {
            Write-Warning "Caché de CMake hecha con otras herramientas ($linker): se rehace con el kit"
            Remove-Item $cache -Force
            Remove-Item (Join-Path $source "out\build\$Preset\CMakeFiles") -Recurse -Force -EA SilentlyContinue
        }
    }
    "Usando el kit portátil: $h"
} elseif (-not $env:VCINSTALLDIR) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No se encontró Visual Studio con las herramientas de C++ x64' }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    $env:PATH = "$(Split-Path $vswhere);$env:PATH"   # vcvars64 llama a vswhere
    cmd /c "`"$vcvars`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
    }
    $ninjaDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
    if (Test-Path $ninjaDir) { $env:PATH = "$ninjaDir;$env:PATH" }
}
if (-not $usarKit -and (Test-Path 'C:\Program Files\LLVM\bin')) { $env:PATH = "C:\Program Files\LLVM\bin;$env:PATH" }
# Python ya no hace falta para compilar (sin el backend Vulkan de Xenia: REXGLUE_XENIA_VULKAN=OFF).
foreach ($t in 'cmake', 'ninja', 'clang', 'clang++') {
    if (-not (Get-Command $t -ErrorAction SilentlyContinue)) { throw "Falta $t en el PATH" }
}

# El código se genera desde el default.xex del disco del usuario.
$xex = Join-Path $source 'assets\default.xex'
if (-not (Test-Path $xex)) {
    $copia = Join-Path $raiz 'disco\default.xex'
    if (-not (Test-Path $copia)) { throw 'Falta disco\default.xex (sácalo con herramientas\xiso.py sacar <iso> default.xex disco\default.xex)' }
    New-Item -ItemType Directory -Force (Split-Path $xex) | Out-Null
    Copy-Item $copia $xex
}

Push-Location $source
try {
    if ($Limpio) {
        foreach ($d in 'out', 'generated') { if (Test-Path $d) { Remove-Item $d -Recurse -Force } }
    }
    function Paso($nombre, [scriptblock]$cmd) {
        "== $nombre" | Tee-Object -FilePath $log -Append
        $t = [Diagnostics.Stopwatch]::StartNew()
        & $cmd 2>&1 | Out-File $log -Append -Encoding utf8
        if ($LASTEXITCODE -ne 0) {
            Get-Content $log -Tail 40
            throw "Falló: $nombre (registro: $log)"
        }
        "   {0:n0} s" -f $t.Elapsed.TotalSeconds | Tee-Object -FilePath $log -Append
    }
    # Caché de ThinLTO: al recompilar solo se reoptimiza lo que cambió (enlace de ~40 s a ~10 s).
    $lto = ((Join-Path $source "out\build\$Preset\lto-cache") -replace '\\', '/')
    $kitCmake += "-DCMAKE_EXE_LINKER_FLAGS=-Xlinker /lldltocache:$lto"
    Paso 'Configurar' { cmake --preset $Preset @kitCmake }
    if ($Codegen -or -not (Test-Path 'generated\sources.cmake')) {
        Paso 'Generar código recompilado' { cmake --build --preset $Preset --target ac6recomp_codegen }
        Paso 'Reconfigurar' { cmake --preset $Preset @kitCmake }
    }
    Paso 'Compilar' { cmake --build --preset $Preset }
    $exe = Get-ChildItem "out\build\$Preset" -Filter Garuda.exe -Recurse | Select-Object -First 1
    $seedSource = Join-Path $raiz 'pruebas\bin\cache\shaders\shareable'
    $seedNames = @('4E4D07D1.xsh', '4E4D07D1.rtv.d3d12.xpso')
    $seedFiles = @($seedNames | ForEach-Object { Get-Item -LiteralPath (Join-Path $seedSource $_) -ErrorAction SilentlyContinue })
    if ($seedFiles.Count -eq $seedNames.Count) {
        $seed = Join-Path $exe.DirectoryName 'cache-seed'
        New-Item -ItemType Directory -Path $seed -Force | Out-Null
        $seedFiles | Copy-Item -Destination $seed -Force
        "Caché inicial D3D12: $seed" | Tee-Object -FilePath $log -Append
    } else {
        Write-Warning 'No hay un par de shaders/pipelines de prueba para preparar la caché inicial.'
    }
    # Pipelines del renderer Vulkan vistos en las pruebas (solo claves de estado, sin datos del juego).
    $vkSeed = Join-Path $exe.DirectoryName 'cache-seed'
    $vkPipes = Join-Path $raiz 'pruebas\bin\cache\vk-shaders\pipelines.bin'
    if (Test-Path -LiteralPath $vkPipes) {
        New-Item -ItemType Directory -Path $vkSeed -Force | Out-Null
        Copy-Item -LiteralPath $vkPipes -Destination (Join-Path $vkSeed 'vk-pipelines.bin') -Force
    }
    # Pack local de shaders traducidos y pipelines (herramientas\pack_vk_shaders.py -> pack-vulkan): con él
    # los pipelines se crean al arrancar sin esperar al juego. Sale del juego: solo para instalar aquí.
    $vkPack = Join-Path $raiz 'pack-vulkan'
    # El pack sirve solo si es de la versión actual del traductor (kTranslatorVersion): si no, el juego lo descarta
    # y la precarga del compilador no crea ningún pipeline (pasó del 25/11 al 02/12: pack v14 con el traductor v23).
    # Se rehace solo con los shaders ya traducidos de las cachés locales (pruebas e instalación).
    $fuenteShaders = Get-Content (Join-Path $source 'src\vk\ac6_vk_shaders.cpp') -Raw
    $version = if ($fuenteShaders -match 'kTranslatorVersion\s*=\s*(\d+)') { [int]$Matches[1] } else { 0 }
    $pak = Join-Path $vkPack 'vk-shaders.pak'
    $versionPack = 0
    if (Test-Path -LiteralPath $pak) {
        $fs = [IO.File]::OpenRead($pak)
        try { $b = New-Object byte[] 12; [void]$fs.Read($b, 0, 12); $versionPack = [BitConverter]::ToInt32($b, 8) } finally { $fs.Dispose() }
    }
    if ($version -and $versionPack -ne $version) {
        $caches = @((Join-Path (Split-Path $raiz -Parent) 'Garuda-Vulkan\juego\cache\vk-shaders'),
                    (Join-Path $raiz 'pruebas\bin\cache\vk-shaders')) | Where-Object { Test-Path -LiteralPath $_ }
        $hay = @($caches | ForEach-Object { Get-ChildItem -LiteralPath $_ -Filter "*-v$version*.spv" -ErrorAction SilentlyContinue } | Select-Object -First 1)
        if ($hay.Count) {
            Paso "Pack de shaders v$version (era v$versionPack)" { python (Join-Path $PSScriptRoot 'pack_vk_shaders.py') $vkPack $version @caches }
        } else {
            Write-Warning "El pack de shaders es v$versionPack y el traductor v${version}: sin shaders v$version en las cachés para rehacerlo; no se copia"
            $pak = $null
        }
    }
    if ($pak -and (Test-Path -LiteralPath $pak)) {
        New-Item -ItemType Directory -Path $vkSeed -Force | Out-Null
        foreach ($n in 'vk-shaders.pak', 'vk-pipelines.bin') {
            Copy-Item -LiteralPath (Join-Path $vkPack $n) -Destination (Join-Path $vkSeed $n) -Force
        }
        "Pack de shaders y pipelines Vulkan: $vkSeed" | Tee-Object -FilePath $log -Append
    }
    "Listo: $($exe.FullName) ({0:n1} MB)" -f ($exe.Length / 1MB) | Tee-Object -FilePath $log -Append
} finally {
    Pop-Location
}
