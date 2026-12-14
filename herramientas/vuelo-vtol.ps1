<#
  Prueba del modo VTOL del Harrier (avión 16 del mod «Aviones adicionales»): misión 1 con el Harrier (hangar 7) y el
  paquete de aviones adicionales. En vuelo (desde ~107 s):
    112 s  LT a fondo + L3: activa el VTOL          118 s  RT 10 s: sube       130 s  LT 60 % 5 s: baja
    137 s  stick adelante 5 s                       143 s  stick a la derecha 4 s                148 s  LB 3 s: gira
    153 s  LT a fondo + L3: transición al vuelo normal  (hasta el final: vuelo normal)
  Ventana minimizada por defecto; -FueraDePantalla da capturas sin mostrar nada.
    herramientas\vuelo-vtol.ps1
    herramientas\vuelo-vtol.ps1 -FueraDePantalla -Escala 2 -Capturas 3
#>
param([int]$Segundos = 185, [string]$Paquete = 'E:/AC6/mods-locales/aviones-adicionales/aviones.pak',
      [string[]]$Extra = @(), [switch]$Visible, [switch]$FueraDePantalla, [int]$Escala = 1, [double]$Capturas = 4,
      [string[]]$Guion = @())
$ErrorActionPreference = 'Stop'
$g = @('^6s-36s/2s:START', '^10s-43.6s/1.5s:A', '^9.6s-43.6s/1.5s:LEFT*0.2s', '^54s:A',
       '^58s:DOWN*0.15s', '^59s:DOWN*0.15s', '^60s:DOWN*0.15s', '^62s:A', '^67s:A',
       '^74s-600s/1.2s:A', '^99s-600s/4s:START')
$g += if ($Guion) { $Guion } else {
    '!112s:LT=100+LS*0.4s', '!118s:RT=100*10s', '!130s:LT=60*5s', '!137s:LY=100*5s', '!143s:LX=100*4s',
    '!148s:LB*3s', '!153s:LT=100+LS*0.4s', '!160s:RT=100*8s' }
$ventana = if ($Visible) { @{ Visible = $true } } elseif ($FueraDePantalla) { @{ FueraDePantalla = $true } } else { @{ Minimizada = $true } }
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos @ventana `
    -Capturas $Capturas -Escala $Escala -Extra (@('--ac6_flight_probe=true', '--ac6_flight_stability=true',
    '--ac6_pad_hangar=7', "--ac6_aviones_adicionales_file=$Paquete") + $Extra)
