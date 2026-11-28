<#
  Crea el instalador sin datos del juego (como Blaze-Setup-...-sin-datos.exe del port de AC5):
    crear-setup.ps1 [-Salida <carpeta>] [-Kit <herramientas-compilador>]
  Lleva AC6 Vulkan.exe (con el código, build-config.ps1 -Vulkan), las herramientas para compilar sin las
  bibliotecas de Microsoft (el launcher las baja al compilar) y Desinstalar.exe. Nada del juego: el launcher
  compila y genera el contenido desde la ISO del jugador.
#>
param([string]$Salida = (Join-Path $PSScriptRoot '..\..\..\..\..\instaladores'),
      [string]$Kit = (Join-Path $PSScriptRoot '..\..\..\..\herramientas-compilador'),
      [switch]$Zip)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$cfg = (Resolve-Path (Join-Path $PSScriptRoot '..\config')).Path
$Kit = (Resolve-Path $Kit).Path
$Salida = [IO.Path]::GetFullPath($Salida)
$tmp = Join-Path ([IO.Path]::GetTempPath()) 'ac6-setup'
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
New-Item -ItemType Directory -Force $tmp, $Salida | Out-Null
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$refs = '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.Core.dll', '/r:System.IO.Compression.dll'
$ico = Join-Path $PSScriptRoot '..\garuda.ico'
$fecha = Get-Date -Format 'yyyyMMdd'
$version = Get-Date -Format 'yyyy.M.d'
"[assembly: System.Reflection.AssemblyVersion(`"$version`")]" | Set-Content "$tmp\Version.cs"

# 1. Launcher con el código dentro.
& (Join-Path $cfg 'build-config.ps1') -Vulkan -Destino $tmp | Select-Object -Last 1
$launcher = Join-Path $tmp 'AC6 Vulkan.exe'

# 2. Herramientas: sin las bibliotecas de Microsoft (se bajan al compilar), sin los alias de clang/llvm-ar (el
#    launcher los crea) y sin cachés de Python.
$kitZip = Join-Path $tmp 'kit.zip'
$fuera = '^(microsoft\\|llvm\\bin\\(clang\+\+|llvm-lib|llvm-ranlib)\.exe$)|\\__pycache__\\'
$z = [IO.Compression.ZipFile]::Open($kitZip, 'Create')
$n = 0
try {
    foreach ($f in Get-ChildItem $Kit -Recurse -File) {
        $rel = $f.FullName.Substring($Kit.Length + 1)
        if ($rel -match $fuera) { continue }
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $f.FullName, $rel.Replace('\', '/'), 'Optimal')
        $n++
    }
} finally { $z.Dispose() }
'Herramientas: {0} archivos, {1:n0} MB comprimidas' -f $n, ((Get-Item $kitZip).Length / 1MB)

# 3. Desinstalador y asistente.
$comun = @('/nologo', '/target:winexe', '/optimize+', '/platform:x64', '/codepage:65001', "/win32icon:$ico") + $refs
$src = @((Join-Path $PSScriptRoot 'Setup.cs'), (Join-Path $cfg 'Theme.cs'), "$tmp\Version.cs")
& $csc @comun /define:DESINSTALADOR "/out:$tmp\Desinstalar.exe" @src
if ($LASTEXITCODE) { throw 'No se pudo compilar Desinstalar.exe' }
$out = Join-Path $Salida "Garuda-Vulkan-Setup-$fecha-sin-datos.exe"
& $csc @comun "/resource:$launcher,AC6.Launcher" "/resource:$kitZip,AC6.Kit" "/resource:$tmp\Desinstalar.exe,AC6.Desinstalar" `
    "/resource:$cfg\fondo-config.png,AC6.Background.png" "/out:$out" @src
if ($LASTEXITCODE) { throw 'No se pudo compilar el instalador' }
'Instalador: {0} ({1:n0} MB)' -f $out, ((Get-Item $out).Length / 1MB)

# 4. Versión portátil en zip: el launcher y las herramientas en herramientas-compilador (donde las deja el
#    instalador). Sin accesos, entrada en Programas ni desinstalador: se borra la carpeta y listo.
if ($Zip) {
    $zipOut = Join-Path $Salida "Garuda-Vulkan-$fecha-portable-sin-datos.zip"
    if (Test-Path $zipOut) { Remove-Item $zipOut -Force }
    $leeme = @"
Garuda01 (Ace Combat 6 con motor Vulkan) - versión portátil, sin datos del juego
https://github.com/marcoscd2203/Garuda01

1. Descomprime esta carpeta donde quieras (hacen falta unos 9 GB libres).
2. Abre "AC6 Vulkan.exe". La primera vez pide tu ISO de Ace Combat 6 (EE. UU.), compila el juego para tu
   procesador (unos 10 minutos) y genera desde el disco las texturas HD y la traducción.
3. JUGAR. F4 abre los ajustes dentro del juego.

Requisitos: Windows 10/11 de 64 bits, procesador con AVX2, tarjeta con Vulkan 1.2 y tu propia copia del juego.
Las partidas se guardan en Documentos\ac6recomp. Para quitarlo, borra la carpeta.
"@
    $z = [IO.Compression.ZipFile]::Open($zipOut, 'Create')
    try {
        $e = $z.CreateEntry('Garuda01/LEEME.txt')
        $w = New-Object IO.StreamWriter($e.Open(), (New-Object Text.UTF8Encoding($true)))
        $w.Write($leeme.Replace("`r`n", "`n").Replace("`n", "`r`n")); $w.Dispose()
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $launcher, 'Garuda01/AC6 Vulkan.exe', 'Optimal')
        foreach ($f in Get-ChildItem $Kit -Recurse -File) {
            $rel = $f.FullName.Substring($Kit.Length + 1)
            if ($rel -match $fuera) { continue }
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $f.FullName,
                'Garuda01/herramientas-compilador/' + $rel.Replace('\', '/'), 'Optimal')
        }
    } finally { $z.Dispose() }
    'Portátil: {0} ({1:n0} MB)' -f $zipOut, ((Get-Item $zipOut).Length / 1MB)
}
Remove-Item $tmp -Recurse -Force
