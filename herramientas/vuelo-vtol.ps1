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
$g = @('^6s-13s/2s:START', '^10s-13.5s/1.5s:A', '^9.6s-13.5s/1.5s:LEFT*0.2s', '^30s:A',
       '^34s:DOWN*0.15s', '^35s:DOWN*0.15s', '^36s:DOWN*0.15s', '^38s:A', '^43s:A',
       '^50s-600s/1.2s:A', '^75s-600s/4s:START')
$g += if ($Guion) { $Guion } else {
    '!112s:LT=100+LS*0.4s', '!118s:RB*5s', '!125s:LY=100*6s', '!133s:LY=-100*6s', '!141s:LX=100*5s',
    '!148s:LX=-100*5s', '!155s:RT=100*3s', '!160s:LB*2s', '!164s:LT=100+LS*0.4s', '!167s:RB*8s' }
$ventana = if ($Visible) { @{ Visible = $true } } elseif ($FueraDePantalla) { @{ FueraDePantalla = $true } } else { @{ Minimizada = $true } }
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos @ventana `
    -Capturas $Capturas -Escala $Escala -Extra (@('--ac6_flight_probe=true', '--ac6_flight_stability=true',
    '--ac6_pad_hangar=7', "--ac6_aviones_adicionales_file=$Paquete") + $Extra)
