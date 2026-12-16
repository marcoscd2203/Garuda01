<#
  Vuela la misión 1 (FREE MISSION, EASY, partida de pruebas 'misiones') con el avión elegido y
  registra el modelo de vuelo del jugador (ac6_flight_probe, líneas [AC6-FLY]).
  En la elección de avión el guion se detiene (ac6_pad_hangar) y mueve el cursor. El hangar parte del F-15E (9.º de la lista): -Pasos negativo = ARRIBA, positivo = ABAJO.
    F-16C -8, Mirage -7, A-10A -6, Tornado -5, F/A-18F -4, F-2A -3, F-14D -2, Su-33 -1, F-15E 0,
    Rafale M 1, F-117A 2, Typhoon 3, Su-47 4, F-22A 5, CFA-44 6, Harrier 7 (avión 16 del mod), S/MTD 8 (avión 17).
  En vuelo: piloto de crucero a -Crucero metros (3000 por defecto; no se estrella). Con -Maniobras, lo de antes: tirones
  suaves hasta el segundo 100 y luego, cada 25 s, giro de alta G (LB+RB y LY=-100) y piloto automático del juego.
    herramientas\vuelo-avion.ps1 -Pasos -3          (F-2A)
    herramientas\vuelo-avion.ps1 -Pasos 6 -Extra @('--ac6_flight_stability=true')
#>
param([int]$Pasos = 0, [int]$Crucero = 3000, [switch]$Maniobras, [int]$Pintura = 0, [int]$Segundos = 245, [string[]]$Extra = @(), [switch]$Visible, [switch]$FueraDePantalla, [int]$Escala = 1, [string[]]$Mas = @(), [double]$Capturas = 4,
      [string]$Paquete = 'E:/AC6/mods-locales/aviones-adicionales/aviones.pak')
$ErrorActionPreference = 'Stop'
# Paquete local del mod Aviones adicionales (el avión 16 no existe sin él).
if ($Paquete -and (Test-Path $Paquete)) { $Extra = @("--ac6_aviones_adicionales_file=$Paquete") + $Extra }
# Tiempos para el arranque sin intro (probar.ps1 pone ac6_skip_intro, 14/12): «Pulsa Start» y la carga de la
# partida enseguida; antes, con la intro, el menú llegaba 24 s más tarde.
$g = @('^6s-13s/2s:START', '^10s-13.5s/1.5s:A', '^9.6s-13.5s/1.5s:LEFT*0.2s', '^30s:A',
       '^34s:DOWN*0.15s', '^35s:DOWN*0.15s', '^36s:DOWN*0.15s', '^38s:A', '^43s:A',
       '^50s-600s/1.2s:A')
# Ciclo de 25 s desde el segundo 102: 8 s con el acelerador a fondo para ganar velocidad, giro de alta G de 5 s
# (LB+RB+stick atrás) y, tras soltar 0,5 s, piloto automático del juego (LB+RB sin stick) 4 s para sacar el avión
# de la pérdida y nivelarlo antes del giro siguiente. Antes, solo los tirones suaves que lo mantienen en el aire.
# Por defecto (15/12): piloto de crucero de lazo cerrado (ac6_autotest_crucero, -Crucero metros): mantiene la altura
# con un viraje de 60° tirando del stick (vuelve si se aleja 6 km) y acelerador (RB) a fondo 20 s de cada 40; con los tirones y los giros de abajo el avión acababa
# en picado y los más rápidos (S/MTD) chocaban hacia los 105 s. -Maniobras vuelve al ciclo de antes (medir giros);
# ojo: ahí 'RT' es el timón, no el acelerador.
$g += '^75s-600s/4s:START'
if ($Maniobras) {
    $Crucero = 0
    $g += '!0s-100s/12s:LY=-40*1s', '!102s-3600s/25s:RT=100*8s', '!110s-3600s/25s:LB+RB+LY=-100*5s', '!115.5s-3600s/25s:LB+RB*4s'
} else {
    $Extra = @("--ac6_autotest_crucero=$Crucero") + $Extra
}
# -Pintura N: en el hangar baja N pinturas (ac6_pad_hangar_paint) antes de confirmar el avión.
if ($Pintura -gt 0) { $Extra = @("--ac6_pad_hangar_paint=$Pintura") + $Extra }
# Por defecto con la ventana minimizada (pedido del usuario, 13/12); -Visible la muestra. Minimizada desde
# el arranque no hay capturas (la composición Vulkan no empieza sin superficie): -FueraDePantalla las da sin mostrar nada.
$g += $Mas    # pasos añadidos al guion (p. ej. -Mas '!125s:RS*0.2s' para cambiar de vista)
$ventana = if ($Visible) { @{ Visible = $true } } elseif ($FueraDePantalla) { @{ FueraDePantalla = $true } } else { @{ Minimizada = $true } }
& (Join-Path $PSScriptRoot 'probar.ps1') -Partida misiones -Guion ($g -join '; ') -Segundos $Segundos @ventana `
    -Capturas $Capturas -Escala $Escala -Extra (@('--ac6_flight_probe=true', "--ac6_pad_hangar=$Pasos") + $Extra)
