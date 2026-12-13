<#
  Vuela la misión 1 (FREE MISSION, EASY, partida de pruebas 'misiones') con el avión elegido y
  registra el modelo de vuelo del jugador (ac6_flight_probe, líneas [AC6-FLY]).
  En la elección de avión el guion se detiene (ac6_pad_hangar) y mueve el cursor. El hangar parte del F-15E (9.º de la lista): -Pasos negativo = ARRIBA, positivo = ABAJO.
    F-16C -8, Mirage -7, A-10A -6, Tornado -5, F/A-18F -4, F-2A -3, F-14D -2, Su-33 -1, F-15E 0,
    Rafale M 1, F-117A 2, Typhoon 3, Su-47 4, F-22A 5, CFA-44 6.
  En vuelo: el tirón suave del autopiloto de pruebas y, desde el segundo 110, tirones a fondo
  (LB+RB y LY=-100 durante 5 s cada 20 s: giro de alta G) para medir la pérdida en giros de alta G.
    herramientas\vuelo-avion.ps1 -Pasos -3          (F-2A)
    herramientas\vuelo-avion.ps1 -Pasos 6 -Extra @('--ac6_flight_stability=true')
#>
param([int]$Pasos = 0, [int]$Segundos = 200, [string[]]$Extra = @())
$ErrorActionPreference = 'Stop'
$g = @('^6s-36s/2s:START', '^10s-43.6s/1.5s:A', '^9.6s-43.6s/1.5s:LEFT*0.2s', '^54s:A',
       '^58s:DOWN*0.15s', '^59s:DOWN*0.15s', '^60s:DOWN*0.15s', '^62s:A', '^67s:A',
       '^74s-600s/1.2s:A')
$g += '^99s-600s/4s:START', '!0s-3600s/12s:LY=-40*1s', '!100s-3600s/20s:RT=100*3s', '!110s-3600s/20s:LB+RB+LY=-100*5s'
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos -Visible `
    -Capturas 4 -Extra (@('--ac6_flight_probe=true', "--ac6_pad_hangar=$Pasos") + $Extra)
