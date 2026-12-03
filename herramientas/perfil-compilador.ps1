# Perfil de la compilación del launcher (mismos argumentos que Builder.cs con llvm-mingw), en una carpeta aparte.
param([string]$Dir = 'E:\AC6\AC6Recomp-vulkan\pruebas\perfil-compilador', [int]$Jobs = 0, [string]$Extra = '')
$ErrorActionPreference = 'Stop'
$k = 'E:/AC6/Garuda-Vulkan/juego/herramientas-compilador'
$src = 'E:/AC6/AC6Recomp-vulkan/Source'
$env:PATH = "$k\mingw\bin;$k\cmake\bin;$k\ninja;$k\python;" + $env:PATH
if (-not $Jobs) { $Jobs = [Environment]::ProcessorCount + 2 }
$flags = '-march=native -mtune=native -w'
$cfg = @('-S', $src, '-B', $Dir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo',
    "-DCMAKE_MAKE_PROGRAM=$k/ninja/ninja.exe",
    "-DCMAKE_C_COMPILER=$k/mingw/bin/x86_64-w64-mingw32-clang.exe",
    "-DCMAKE_CXX_COMPILER=$k/mingw/bin/x86_64-w64-mingw32-clang++.exe",
    "-DCMAKE_C_FLAGS=$flags", "-DCMAKE_CXX_FLAGS=$flags",
    "-DPYTHON_EXECUTABLE=$k/python/python.exe", "-DREXSDK_DIR=$src/thirdparty/rexglue-sdk",
    "-DCMAKE_AR=$k/mingw/bin/llvm-ar.exe", "-DCMAKE_RANLIB=$k/mingw/bin/llvm-ranlib.exe",
    "-DCMAKE_RC_COMPILER=$k/mingw/bin/x86_64-w64-mingw32-windres.exe",
    '-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O2 -DNDEBUG', '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -DNDEBUG',
    "-DPython3_EXECUTABLE=$k/python/python.exe", '-DREXGLUE_USE_VULKAN=ON', '-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=')
if ($Extra) { $cfg += $Extra.Split('|') }
$t = [Diagnostics.Stopwatch]::StartNew()
& cmake @cfg *> "$Dir-configurar.txt"
"configurar: {0:N1} s (código $LASTEXITCODE)" -f $t.Elapsed.TotalSeconds
$t.Restart()
& cmake --build $Dir -j $Jobs *> "$Dir-compilar.txt"
"compilar ($Jobs procesos): {0:N1} s (código $LASTEXITCODE)" -f $t.Elapsed.TotalSeconds
