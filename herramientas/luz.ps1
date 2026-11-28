# Brillo en hangar y vuelo con los ajustes del usuario: CSV de brillo (imagen) y de exposición (luminancias 1x1).
param([string]$Nombre='luz',[int]$Mision=1,[int]$Vuelo=90,[string[]]$Extra=@(),[hashtable]$ex=@{})
Set-Location (Split-Path $PSScriptRoot)
$r=(Get-Location).Path.Replace([char]92,'/')
$arr='?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 54s:A; 58s:DOWN*0.15s; 59s:DOWN*0.15s; 60s:DOWN*0.15s; '
$p=@(); for($i=0;$i -lt 10;$i++){ $p+="$(110+5*$i)s:DOWN*0.15s" }
$g=$arr+'62s:A; 67s:A; 71s:RIGHT*0.15s; 71.8s:RIGHT*0.15s; ?76s-95s/1.5s:A; ?78s-90s/4s:START; '+($p -join '; ')
$c=@('--ac6_skip_intro=false',"--ac6_brightness_log=$r/registros/$Nombre-hangar.csv","--ac6_vk_exposure_log=$r/registros/$Nombre-hangar-exp.csv")+$Extra
& herramientas/probar.ps1 -Segundos 165 -Capturas 2 -ComoUsuario -Partida misiones @ex -Guion $g -Extra $c *> pruebas/$Nombre-hangar.log
$c=@('--ac6_skip_intro=false',"--ac6_brightness_log=$r/registros/$Nombre-vuelo.csv","--ac6_vk_exposure_log=$r/registros/$Nombre-vuelo-exp.csv")+$Extra
if($Vuelo){& herramientas/probar.ps1 -Mision $Mision -Segundos 420 -HastaVuelo $Vuelo -Capturas 5 -ComoUsuario -Extra $c *> pruebas/$Nombre-vuelo.log}
gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 2 | % FullName


