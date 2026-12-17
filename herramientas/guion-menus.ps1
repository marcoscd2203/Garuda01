# Pasos del mando desde «Pulsa Start» hasta la misión elegida de FREE MISSION, para probar.ps1, vuelo-avion.ps1 y
# vuelo-vtol.ps1 (se carga con «. guion-menus.ps1»).
#
# Desde el 17/12/2026 cada paso cuenta desde que entra su pantalla del menú («@pantalla», ver ac6_autotest.cpp) y no
# desde el arranque: antes los tiempos fijos esperaban de más (15 s parado en el menú principal, 7 s en la elección de
# misión) y, si una pantalla llegaba tarde, los botones caían en otra y la prueba acababa en otro menú.
# Pantallas (vistas en las pruebas):
#   820654F4  «Pulsa Start»                       START
#   82063B5C  cargar FILE 01                      IZQUIERDA (= SÍ) y A, repetidos hasta que cambie
#   82064E4C  menú principal                      A (CAMPAIGN), 3 abajo (FREE MISSION), A, dificultad, A
#   82063C0C  elección de misión                  derecha hasta la misión; desde aquí A cada 1,2 s y START cada 4 s
#             (briefing, hangar y carga, hasta el vuelo)
# Todos con '^': dejan de pulsarse tras el primer vuelo de verdad.
function Get-PasosMenus([int]$Mision = 1, [int]$Nivel = 0) {
    $inv = [Globalization.CultureInfo]::InvariantCulture
    $p = @('^@820654F4+0.5s-60s/1.5s:START',
           '^@82063B5C+1s-60s/1.5s:LEFT*0.2s', '^@82063B5C+1.4s-60s/1.5s:A',
           '^@82064E4C+3s:A', '^@82064E4C+7s:DOWN*0.15s', '^@82064E4C+8s:DOWN*0.15s', '^@82064E4C+9s:DOWN*0.15s',
           '^@82064E4C+11s:A')
    for ($i = 0; $i -lt $Nivel; $i++) { $p += [string]::Format($inv, '^@82064E4C+{0}s:DOWN*0.15s', 13 + 0.5 * $i) }
    $p += [string]::Format($inv, '^@82064E4C+{0}s:A', 15 + 0.5 * $Nivel)
    for ($i = 0; $i -lt $Mision - 1; $i++) { $p += [string]::Format($inv, '^@82063C0C+{0}s:RIGHT*0.15s', 4 + 0.8 * $i) }
    $a = 4 + 0.8 * ($Mision - 1) + 2
    $p += [string]::Format($inv, '^@>82063C0C+{0}s-900s/1.2s:A', $a)
    $p += [string]::Format($inv, '^@>82063C0C+{0}s-900s/4s:START', $a + 2)
    return $p
}
