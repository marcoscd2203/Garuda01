<#
  Compila Garuda.exe solo con herramientas-compilador\ (sin Visual Studio, sin vcvars, PATH limpio).
  Sirve para comprobar que la carpeta de herramientas portátiles basta.
    herramientas\compilar-portatil.ps1 [-Build out\build\portatil]
#>
param([string]$Build = 'out\build\portatil5', [string]$Herramientas = '')
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
if (-not $Herramientas) { $Herramientas = Join-Path $raiz 'herramientas-compilador' }
$h = (Resolve-Path $Herramientas).Path
$log = Join-Path $raiz ("registros\compilar-portatil-{0:yyyyMMdd-HHmmss}.log" -f (Get-Date))
$sdk = "$h\microsoft\sdk"; $msvc = "$h\microsoft\msvc"
$env:INCLUDE = "$msvc\include;$sdk\include\ucrt;$sdk\include\um;$sdk\include\shared;$sdk\include\winrt"
$env:LIB = "$msvc\lib\x64;$sdk\lib\ucrt\x64;$sdk\lib\um\x64"
$env:PATH = "$h\llvm\bin;$h\python;$h\cmake\bin;$h\ninja;$env:SystemRoot\System32;$env:SystemRoot"
foreach ($v in 'VCINSTALLDIR', 'VCToolsInstallDir', 'WindowsSdkDir', 'VSINSTALLDIR', 'LIBPATH', 'EXTERNAL_INCLUDE', 'VULKAN_SDK', 'PYTHONHOME', 'PYTHONPATH') { Remove-Item "env:$v" -EA SilentlyContinue }
$f = { param($p) $p -replace '\\', '/' }
$cfg = @('-S', '.', '-B', $Build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo', '-DCMAKE_TRY_COMPILE_CONFIGURATION=Release',
    "-DCMAKE_MAKE_PROGRAM=$(& $f "$h\ninja\ninja.exe")",
    "-DCMAKE_C_COMPILER=$(& $f "$h\llvm\bin\clang.exe")", "-DCMAKE_CXX_COMPILER=$(& $f "$h\llvm\bin\clang++.exe")",
    "-DCMAKE_RC_COMPILER=$(& $f "$h\llvm\bin\llvm-rc.exe")", "-DCMAKE_LINKER=$(& $f "$h\llvm\bin\lld-link.exe")",
    "-DCMAKE_AR=$(& $f "$h\llvm\bin\llvm-ar.exe")", "-DCMAKE_MT=$(& $f "$h\llvm\bin\llvm-mt.exe")",
    "-DPython3_EXECUTABLE=$(& $f "$h\python\python.exe")", "-DPYTHON_EXECUTABLE=$(& $f "$h\python\python.exe")",
    '-DCMAKE_C_FLAGS=-march=x86-64-v3 -w -fms-compatibility-version=19.44', '-DCMAKE_CXX_FLAGS=-march=x86-64-v3 -w -fms-compatibility-version=19.44',
    "-DREXSDK_DIR=$(& $f (Join-Path $raiz 'Source\thirdparty\rexglue-sdk'))", '-DREXGLUE_USE_VULKAN=ON')
Push-Location (Join-Path $raiz 'Source')
try {
    $t = [Diagnostics.Stopwatch]::StartNew()
    $ErrorActionPreference = 'Continue'   # los avisos de cmake por stderr no cortan el script
    & cmake @cfg *>> $log; if ($LASTEXITCODE) { Get-Content $log -Tail 30; throw "Falló la configuración ($log)" }
    & cmake --build $Build *>> $log; if ($LASTEXITCODE) { Get-Content $log -Tail 40; throw "Falló la compilación ($log)" }
    $exe = Get-ChildItem $Build -Filter Garuda.exe -Recurse | Select-Object -First 1
    "Listo en {0:n0} s: {1} ({2:n1} MB)" -f $t.Elapsed.TotalSeconds, $exe.FullName, ($exe.Length / 1MB)
} finally { Pop-Location }
