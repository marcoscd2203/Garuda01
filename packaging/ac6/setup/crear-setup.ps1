<#
  Crea el instalador sin datos del juego (como Blaze-Setup-...-sin-datos.exe del port de AC5):
    crear-setup.ps1 [-Salida <carpeta>] [-Kit <herramientas-compilador>] [-Zip] [-SinInternet] [-Nombre <nombre>]
  Lleva el launcher (AC6 Vulkan.exe de build-config.ps1 -Vulkan, instalado como Garuda01.exe) con el código, las herramientas para compilar (con
  herramientas-compilador\mingw, llvm-mingw libre: sin bibliotecas de Microsoft ni internet; preparar-mingw.ps1)
  y Desinstalar.exe. Nada del juego: el launcher
  compila y genera el contenido desde la ISO del jugador.
  -Zip: también la versión portátil en zip.
  -SinInternet: incluye las bibliotecas de C++ y del Windows SDK de Microsoft de este PC (herramientas-compilador\
  microsoft): se compila y se juega sin conexión. SOLO PARA USO PERSONAL: Microsoft no permite redistribuirlas,
  así que estos archivos ("-sin-internet-uso-personal") no se suben a GitHub.
#>
param([string]$Salida = (Join-Path $PSScriptRoot '..\..\..\..\..\instaladores'),
      [string]$Kit = (Join-Path $PSScriptRoot '..\..\..\..\herramientas-compilador'),
      [switch]$Zip,
      [switch]$SinInternet,
      [string]$Nombre = '')   # nombre del instalador sin «.exe» (p. ej. 'Ace Combat 6 Port Setup'); vacío = Garuda01-Setup-<fecha>-<sufijo>
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$cfg = (Resolve-Path (Join-Path $PSScriptRoot '..\config')).Path
$Kit = (Resolve-Path $Kit).Path
$Salida = [IO.Path]::GetFullPath($Salida)
$tmp = Join-Path ([IO.Path]::GetTempPath()) 'ac6-setup'
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
New-Item -ItemType Directory -Force $tmp, $Salida | Out-Null
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$refs = '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.Core.dll', '/r:System.IO.Compression.dll', '/r:System.Web.Extensions.dll'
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
if ($SinInternet) {
    $ms = Join-Path $Kit 'microsoft'
    foreach ($f in 'msvc\include\vector', 'msvc\lib\x64\msvcrt.lib', 'sdk\include\ucrt\stdio.h', 'sdk\lib\um\x64\kernel32.lib',
                   'sdk\lib\ucrt\x64\ucrt.lib', 'sdk\include\shared\winapifamily.h', 'sdk\include\um\windows.h') {
        if (-not (Test-Path (Join-Path $ms $f))) { throw "Faltan las bibliotecas de Microsoft en $ms ($f)" }
    }
    $fuera = '^llvm\\bin\\(clang\+\+|llvm-lib|llvm-ranlib)\.exe$|\\__pycache__\\'
}
# Con llvm-mingw en el kit (mingw\) se compila sin las bibliotecas de Microsoft ni internet: el clang de MSVC
# (llvm\) no hace falta en el paquete.
if (-not $SinInternet -and (Test-Path (Join-Path $Kit 'mingw\bin\x86_64-w64-mingw32-clang++.exe'))) {
    $fuera = '^(microsoft|llvm)\\|\\__pycache__\\'
    Write-Host 'Kit libre: llvm-mingw (sin bibliotecas de Microsoft, compila sin internet)'
}
$sufijo = if ($SinInternet) { 'sin-internet-uso-personal' } else { 'sin-datos' }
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
$src = @((Join-Path $PSScriptRoot 'Setup.cs'), (Join-Path $cfg 'Theme.cs'), (Join-Path $cfg 'Idioma.cs'), (Join-Path $cfg 'Unzip.cs'), "$tmp\Version.cs")
$comun += "/resource:$cfg\ingles.json,AC6.Ingles.json"
& $csc @comun /define:DESINSTALADOR "/out:$tmp\Desinstalar.exe" @src
if ($LASTEXITCODE) { throw 'No se pudo compilar Desinstalar.exe' }
$out = Join-Path $Salida $(if ($Nombre) { "$Nombre.exe" } else { "Garuda01-Setup-$fecha-$sufijo.exe" })
& $csc @comun "/resource:$launcher,AC6.Launcher" "/resource:$kitZip,AC6.Kit" "/resource:$tmp\Desinstalar.exe,AC6.Desinstalar" `
    "/resource:$cfg\fondo-config.png,AC6.Background.png" "/resource:$ico,AC6.Icono" "/out:$out" @src
if ($LASTEXITCODE) { throw 'No se pudo compilar el instalador' }
'Instalador: {0} ({1:n0} MB)' -f $out, ((Get-Item $out).Length / 1MB)

# 4. Versión portátil en zip: el launcher y las herramientas en juego\herramientas-compilador (donde las deja el
#    instalador). Sin accesos, entrada en Programas ni desinstalador: se borra la carpeta y listo.
if ($Zip) {
    $zipOut = Join-Path $Salida "Garuda01-$fecha-portable-$sufijo.zip"
    if (Test-Path $zipOut) { Remove-Item $zipOut -Force }
    $leeme = @"
Garuda01 (Ace Combat 6 para PC) - versión portátil, sin datos del juego
https://github.com/marcoscd2203/Garuda01

1. Descomprime esta carpeta donde quieras (hacen falta unos 9 GB libres).
2. Abre "Garuda01.exe". La primera vez pide tu ISO de Ace Combat 6 (EE. UU.), compila el juego para tu
   procesador (unos 10 minutos) y genera desde el disco las texturas HD y la traducción.
3. JUGAR. F4 abre los ajustes dentro del juego.

Avión adicional (Harrier, opcional): si tienes Project Wingman instalado, se crea solo al compilar a partir de tu
copia (Steam, o la carpeta que elijas en Juego > Project Wingman). Sin él, el juego es el mismo sin ese avión.

Idioma: el de Windows la primera vez (español = el texto en español de la ISO; inglés = el de la ISO). Se cambia
en el launcher (Juego > Idioma del juego) o en el menú F4; el launcher y el menú F4 se ven en ese idioma.
Requisitos: Windows 10/11 de 64 bits, procesador con AVX2, tarjeta gráfica NVIDIA GTX 600, AMD
           Radeon HD 7000, Intel HD 500 o posteriores (con los controladores al día) y tu propia copia del juego.
No hace falta internet ni Visual Studio: el compilador libre (llvm-mingw) y todo lo necesario vienen en la carpeta.
Las partidas se guardan en Documentos\ac6recomp. Para quitarlo, borra la carpeta.

----------------------------------------------------------------------------------------------------------
Garuda01 (Ace Combat 6 for PC) - portable version, no game data

1. Unzip this folder anywhere (about 9 GB of free space is needed).
2. Open "Garuda01.exe". The first time it asks for your Ace Combat 6 ISO (USA), builds the game for your
   processor (about 10 minutes) and generates the HD textures from the disc.
3. PLAY. F4 opens the settings in game.

Extra aircraft (Harrier, optional): if Project Wingman is installed, it is created from your own copy when
compiling (Steam, or the folder chosen in Game > Project Wingman). Without it, the game is the same minus that aircraft.

Language: Windows' language the first time (English = the ISO's English; Spanish = the ISO's Spanish text).
Change it in the launcher (Game > Game language) or in the F4 menu; the launcher and the F4 menu follow it.
Requirements: 64-bit Windows 10/11, a CPU with AVX2, an NVIDIA GTX 600, AMD Radeon HD 7000,
              Intel HD 500 or newer graphics card (with up-to-date drivers) and your own copy of the game.
No internet or Visual Studio needed: the free compiler (llvm-mingw) and everything else come in this folder.
Saves go to Documents\ac6recomp. To remove it, delete the folder.
"@
    $z = [IO.Compression.ZipFile]::Open($zipOut, 'Create')
    try {
        $e = $z.CreateEntry('Garuda01/LEEME.txt')
        $w = New-Object IO.StreamWriter($e.Open(), (New-Object Text.UTF8Encoding($true)))
        $w.Write($leeme.Replace("`r`n", "`n").Replace("`n", "`r`n")); $w.Dispose()
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $launcher, 'Garuda01/Garuda01.exe', 'Optimal')
        foreach ($f in Get-ChildItem $Kit -Recurse -File) {
            $rel = $f.FullName.Substring($Kit.Length + 1)
            if ($rel -match $fuera) { continue }
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $f.FullName,
                'Garuda01/juego/herramientas-compilador/' + $rel.Replace('\', '/'), 'Optimal')
        }
    } finally { $z.Dispose() }
    'Portátil: {0} ({1:n0} MB)' -f $zipOut, ((Get-Item $zipOut).Length / 1MB)
}
Remove-Item $tmp -Recurse -Force
