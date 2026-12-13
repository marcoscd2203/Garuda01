<#
  Prueba del modo VTOL del Harrier (mod «Aviones adicionales», en el puesto del F-2A): misión 1 con el F-2A
  (hangar -3) y el paquete de aviones adicionales. En vuelo (desde ~107 s):
    112 s  LT a fondo + L3: activa el VTOL          120 s  RT 6 s: sube        127 s  LT 60 % 6 s: baja
    134 s  stick adelante 6 s                       141 s  stick a la derecha 4 s                146 s  LB 3 s: gira
    152 s  LT a fondo + L3: vuelve al vuelo normal  (hasta el final: vuelo normal)
    herramientas\vuelo-vtol.ps1
    herramientas\vuelo-vtol.ps1 -Paquete E:\AC6\mods-locales\aviones-adicionales\aviones.pak
#>
param([int]$Segundos = 195, [string]$Paquete = 'E:/AC6/mods-locales/aviones-adicionales/aviones.pak',
      [string[]]$Extra = @())
$ErrorActionPreference = 'Stop'
$g = @('^6s-36s/2s:START', '^10s-43.6s/1.5s:A', '^9.6s-43.6s/1.5s:LEFT*0.2s', '^54s:A',
       '^58s:DOWN*0.15s', '^59s:DOWN*0.15s', '^60s:DOWN*0.15s', '^62s:A', '^67s:A',
       '^74s-600s/1.2s:A', '^99s-600s/4s:START',
       '!100s-110s/1.5s:A', '!112s:LT=100+LS*0.4s', '!120s:RT=100*6s', '!127s:LT=60*6s', '!134s:LY=100*6s', '!141s:LX=100*4s',
       '!146s:LB*3s', '!152s:LT=100+LS*0.4s', '!153s:RT=100*6s')
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos -Visible `
    -Capturas 2 -Extra (@('--ac6_flight_probe=true', '--ac6_flight_dump=true', '--ac6_flight_stability=true',
    '--ac6_pad_hangar=-3', "--ac6_aviones_adicionales_file=$Paquete") + $Extra)
