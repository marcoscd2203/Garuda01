<#
  Prueba del modo VTOL del Harrier (avión 16 del mod «Aviones adicionales»): misión 1 con el Harrier (hangar 7) y el
  paquete de aviones adicionales. En vuelo (desde ~107 s):
    112 s  LT a fondo + L3: activa el VTOL     118 s  RB 5 s: sube           125 s  stick adelante 6 s
    133 s  stick atrás 6 s                     141 s  stick a la derecha 5 s  148 s  stick a la izquierda 5 s
    155 s  RT 3 s: gira                        160 s  LB 2 s: baja
    164 s  LT a fondo + L3: transición al vuelo normal   167 s RB 8 s (hasta el final: vuelo normal)
  Ventana minimizada por defecto; -FueraDePantalla da capturas sin mostrar nada.
    herramientas\vuelo-vtol.ps1
    herramientas\vuelo-vtol.ps1 -FueraDePantalla -Escala 2 -Capturas 3
#>
param([int]$Segundos = 185, [string]$Paquete = 'E:/AC6/mods-locales/aviones-adicionales/aviones.pak',
      [string[]]$Extra = @(), [switch]$Visible, [switch]$FueraDePantalla, [int]$Escala = 1, [double]$Capturas = 4,
      [string[]]$Guion = @())
$ErrorActionPreference = 'Stop'
# Tiempos para el arranque sin intro (probar.ps1 pone ac6_skip_intro, 14/12): «Pulsa Start» y la carga de la
# partida enseguida; antes, con la intro, el menú llegaba 24 s más tarde.
. (Join-Path $PSScriptRoot 'guion-menus.ps1')   # por pantallas del menú (17/12), misión 1 en EASY
$g = @(Get-PasosMenus)
$g += if ($Guion) { $Guion } else {
    # Desde el despegue ('!+', 17/12); antes, segundos desde el arranque (112 s = despegue + 25 s).
    '!+25s:LT=100+LS*0.4s', '!+31s:RB*5s', '!+38s:LY=100*6s', '!+46s:LY=-100*6s', '!+54s:LX=100*5s',
    '!+61s:LX=-100*5s', '!+68s:RT=100*3s', '!+73s:LB*2s', '!+77s:LT=100+LS*0.4s', '!+80s:RB*8s' }
$ventana = if ($Visible) { @{ Visible = $true } } elseif ($FueraDePantalla) { @{ FueraDePantalla = $true } } else { @{ Minimizada = $true } }
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos @ventana `
    -Capturas $Capturas -Escala $Escala -Extra (@('--ac6_flight_probe=true', '--ac6_flight_stability=true',
    '--ac6_pad_hangar=7', "--ac6_aviones_adicionales_file=$Paquete") + $Extra)
