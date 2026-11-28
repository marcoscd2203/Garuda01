# Brillo y exposición en vuelo con maniobras (giros, subidas, postcombustión, cañón) en una misión.
param([string]$Nombre='giro',[int]$Mision=1,[int]$Vuelo=75,[string[]]$Extra=@(),[string]$Burst='',[string]$Exe='')
Set-Location (Split-Path $PSScriptRoot)
$r=(Get-Location).Path.Replace([char]92,'/')
$pasos=@('?6s-36s/2s:START','?10s-43.6s/1.5s:A','?9.6s-43.6s/1.5s:LEFT*0.2s','54s:A','58s:DOWN*0.15s','59s:DOWN*0.15s','60s:DOWN*0.15s','62s:A','67s:A')
for($i=0;$i -lt $Mision-1;$i++){ $pasos+=('{0}s:RIGHT*0.15s' -f (71+0.8*$i)).Replace(',','.') }
$a=[math]::Ceiling(71+0.8*($Mision-1)+3)
$pasos+="?${a}s-600s/1.2s:A",("?{0}s-600s/4s:START" -f ($a+2))
# ciclo de 20 s: subir, virar a un lado con subida, recto con gas, virar al otro, bajar un poco
for($c=0;$c -lt 12;$c++){ $b=96+20*$c
  $pasos+="!${b}s-$($b+3)s:RT=100+LY=-50","!$($b+3)s-$($b+5)s:LX=70","!$($b+5)s-$($b+9)s:LY=-80","!$($b+9)s-$($b+11)s:LX=-70","!$($b+11)s-$($b+13)s:RT=100","!$($b+13)s-$($b+15)s:LX=-70","!$($b+15)s-$($b+18)s:LY=-80","!$($b+18)s-$($b+20)s:LX=70" }
$c=@('--ac6_skip_intro=false',"--ac6_brightness_log=$r/registros/$Nombre.csv","--ac6_vk_exposure_log=$r/registros/$Nombre-exp.csv")+$Extra
$ex=@{}; if($Exe){$ex=@{Exe=$Exe}}
if($Burst){$c+="--ac6_screenshot_burst=$Burst"}
& herramientas/probar.ps1 -Segundos 420 -HastaVuelo $Vuelo -Capturas 1 -ComoUsuario -Partida misiones @ex -Guion ($pasos -join '; ') -Extra $c *> pruebas/$Nombre.log
gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 1 | % FullName

