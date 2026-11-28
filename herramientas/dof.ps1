Set-Location (Split-Path $PSScriptRoot)
$g='?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 54s:A; 58s:DOWN*0.15s; 60s:A; 63s:LEFT*0.15s; 64s:A; ?67s-76s/3s:A'
$casos=[ordered]@{'e15'=@('--ac6_vk_scale=1.5');'e2'=@('--ac6_vk_scale=2')}
foreach($k in $casos.Keys){
 & herramientas/probar.ps1 -Segundos 106 -Capturas 2 -ComoUsuario -Partida misiones -Guion $g -Extra (@('--ac6_skip_intro=false','--ac6_screenshot_full=true','--ac6_vk_dump_seconds=2','--ac6_upscale_quality=manual')+$casos[$k]) *> pruebas\dof-$k.log
 $d=(gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 1).FullName; "$k $d"; (gci $d\capturas | ? Name -match '10[0-4]').Name -join ' '
}




