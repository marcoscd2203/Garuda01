<#
  Prepara Garuda01 (AC6Recomp-vulkan) en una PC nueva, desde el repositorio y la ISO del juego.

    git clone -b proyecto https://github.com/marcoscd2203/Garuda01.git AC6Recomp-vulkan
    cd AC6Recomp-vulkan
    herramientas\preparar-pc.ps1 -Iso 'E:\AC6\Ace Combat 6 - Fires of Liberation (USA, Japan) (En,Fr,De,Es,It).iso'

  1. Trae el código (rama «vulkan-propio») a Source y el submódulo FidelityFX.
  2. Instala los módulos de Python que usan las herramientas (numpy, pillow, xxhash).
  3. Genera desde la ISO todo el contenido del juego que el repositorio no lleva
     (herramientas\contenido\generar.py: xex, datos del disco, texturas HD, traducción y pack).
  4. Compila (herramientas\compilar.ps1) y, con -Instalar, instala con herramientas\instalar.ps1
     (en E:\AC6\Garuda-Vulkan\juego).
  Requisitos: git, Python 3 y lo que pida compilar.ps1 (clang, CMake y Ninja).
  Para jugar sin preparar nada a mano está el setup (Garuda01-Setup-<fecha>-sin-datos.exe).
#>
param(
    [Parameter(Mandatory = $true)][string]$Iso,
    [switch]$Instalar,
    [switch]$SinCompilar
)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
if (-not (Test-Path -LiteralPath $Iso)) { throw "No existe la ISO: $Iso" }

$source = Join-Path $raiz 'Source'
if (-not (Test-Path (Join-Path $source 'CMakeLists.txt'))) {
    '== Código (rama vulkan-propio)'
    git clone -b vulkan-propio https://github.com/marcoscd2203/Garuda01.git $source
    if ($LASTEXITCODE) { throw 'Falló git clone' }
}
'== Submódulo FidelityFX'
git -C $source submodule update --init thirdparty/fidelityfx-sdk
if ($LASTEXITCODE) { throw 'Falló el submódulo FidelityFX' }

'== Módulos de Python'
python -c "import numpy, PIL, xxhash" 2>$null
if ($LASTEXITCODE) {
    python -m pip install --user numpy pillow xxhash
    if ($LASTEXITCODE) { throw 'Falló pip install' }
}

'== Contenido desde la ISO'
python -u -X utf8 (Join-Path $PSScriptRoot 'contenido\generar.py') --iso $Iso
if ($LASTEXITCODE) { throw 'Falló la generación del contenido' }

if (-not $SinCompilar) {
    & (Join-Path $PSScriptRoot 'compilar.ps1')
    if ($Instalar) { & (Join-Path $PSScriptRoot 'instalar.ps1') }
}
'Listo.'
