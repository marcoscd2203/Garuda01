<#
  Copia recortada de llvm-mingw (clang + libc++ + mingw-w64, todo libre) en herramientas-compilador\mingw.
    herramientas\preparar-mingw.ps1 [-Origen <carpeta de llvm-mingw descomprimido>]
  Con ella el launcher compila sin las bibliotecas de Microsoft, es decir, sin internet. Solo x86-64 y las
  herramientas que usa la compilación (clang, lld, llvm-ar/ranlib/rc/windres, y sus DLL y archivos .cfg).
  Origen: https://github.com/mstorsjo/llvm-mingw (versión ucrt-x86_64).
#>
param([string]$Origen = (Join-Path $PSScriptRoot '..\herramientas-mingw\extraido\llvm-mingw-20261117-ucrt-x86_64'))
$ErrorActionPreference = 'Stop'
$Origen = (Resolve-Path $Origen).Path
$dst = Join-Path $PSScriptRoot '..\herramientas-compilador\mingw'
if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
New-Item -ItemType Directory (Join-Path $dst 'bin') | Out-Null

Get-ChildItem "$Origen\bin" -File | Where-Object {
    $n = $_.Name
    ($n -match '^(clang|clang\+\+|clang-\d+|clang-cpp)\.exe$') -or
    ($n -match '^x86_64-w64-mingw32-(clang|clang\+\+|windres|ar|ranlib|dlltool|strip|objcopy|nm)\.exe$') -or
    ($n -match '^(ld\.lld|llvm-ar|llvm-ranlib|llvm-rc|llvm-windres|llvm-dlltool|llvm-objcopy|llvm-strip|llvm-nm|llvm-readobj|llvm-cvtres)\.exe$') -or
    ($n -match '^lib.*\.dll$' -and $n -notmatch 'lldb|python|asan|omp|clang_rt') -or
    # Configuración de clang: objetivo, libc++, compiler-rt, lld (sin ella clang busca «ld» y libstdc++).
    ($n -match '^(x86_64-(w64|pc)-windows-gnu|mingw32-common)\.cfg$')
} | ForEach-Object { Copy-Item $_.FullName (Join-Path $dst 'bin') }

foreach ($par in @(@('include', @()), @('x86_64-w64-mingw32', @()), @('lib\clang', @('/XD', 'linux')))) {
    robocopy (Join-Path $Origen $par[0]) (Join-Path $dst $par[0]) /E @($par[1]) /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy falló con $($par[0])" }
}
Copy-Item (Join-Path $Origen 'LICENSE.TXT') $dst

# Comprobación: un programa de prueba compila, enlaza (estático) y se ejecuta.
$t = Join-Path ([IO.Path]::GetTempPath()) ("mingw-prueba-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $t | Out-Null
try {
    Set-Content "$t\h.cpp" '#include <string>
#include <cstdio>
int main(){ std::string s = "ok"; std::puts(s.c_str()); }'
    & (Join-Path $dst 'bin\x86_64-w64-mingw32-clang++.exe') -static "$t\h.cpp" -o "$t\h.exe"
    if ($LASTEXITCODE -ne 0) { throw 'El clang de mingw no compila el programa de prueba' }
    if ((& "$t\h.exe") -ne 'ok') { throw 'El programa de prueba no funciona' }
} finally { Remove-Item $t -Recurse -Force }
'{0}: {1:N0} MB, probado' -f (Resolve-Path $dst).Path, ((Get-ChildItem $dst -Recurse -File | Measure-Object Length -Sum).Sum / 1MB)
