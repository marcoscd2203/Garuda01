# Todas las escenas del visor de la galería, el hangar avión por avión y una medición de brillo en vuelo.
param([switch]$SoloHangar,[int]$Escenas=17)
Set-Location (Split-Path $PSScriptRoot)
$comun=@('--ac6_skip_intro=false','--ac6_fsr3_output=2560x1440')
$arr='?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 54s:A; 58s:DOWN*0.15s; 59s:DOWN*0.15s; 60s:DOWN*0.15s; '
if(-not $SoloHangar){
  $p=@()
  for($i=0;$i -lt $Escenas;$i++){ $b=84+$i*58; if($i){$p+="${b}s:RIGHT*0.15s"}; $p+="$($b+3)s:A","$($b+11)s:A","$($b+48)s:START" }
  $g=$arr+'61s:DOWN*0.15s; 62s:DOWN*0.15s; 64s:A; 68s:DOWN*0.15s; 69.5s:DOWN*0.15s; 71s:DOWN*0.15s; 72.5s:DOWN*0.15s; 74s:DOWN*0.15s; 77s:A; '+($p -join '; ')
  & herramientas/probar.ps1 -Segundos (90+58*$Escenas) -Capturas 4 -ComoUsuario -Rendimiento -Partida misiones -Guion $g -Extra $comun *> pruebas/escenas.log
}
$p=@(); for($i=0;$i -lt 20;$i++){ $p+="$(110+4*$i)s:DOWN*0.15s" }
$g=$arr+'62s:A; 67s:A; 71s:RIGHT*0.15s; 71.8s:RIGHT*0.15s; ?76s-95s/1.5s:A; ?78s-90s/4s:START; '+($p -join '; ')
& herramientas/probar.ps1 -Segundos 200 -Capturas 2 -ComoUsuario -Rendimiento -Partida misiones -Guion $g -Extra $comun *> pruebas/hangar.log
& herramientas/probar.ps1 -Mision 1 -Segundos 400 -HastaVuelo 60 -Capturas 10 -ComoUsuario -FueraDePantalla -CapturaVentana 20 -Extra ($comun+'--ac6_brightness_log=E:/AC6/AC6Recomp-vulkan/registros/brillo-final.csv') *> pruebas/brillo.log
& herramientas/matriz.ps1 -Nombre x16 -Solo ancha-21x9,gc-fsr3-30
