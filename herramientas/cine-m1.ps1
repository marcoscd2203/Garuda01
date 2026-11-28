# Cinemática previa de la misión 1 grabada en video (F8 por cvar), sin saltarla: solo A en los menús.
#   herramientas\cine-m1.ps1 -Nombre cine-m1 -Desde 72 -Hasta 240 -Mas '--ac6_cutscene_60=false'
param([string]$Nombre='cine-m1',[int]$Desde=72,[int]$Hasta=240,[int]$Segundos=260,[double]$Capturas=2,[string]$PulsarA='?74s-90s/1.2s:A',[string[]]$Mas=@())
Set-Location (Split-Path $PSScriptRoot)
$g="?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 54s:A; 58s:DOWN*0.15s; 59s:DOWN*0.15s; 60s:DOWN*0.15s; 62s:A; 67s:A; $PulsarA; !0s-3600s:LB+RB"
$cv="${Desde}s:ac6_media_action=video1;${Hasta}s:ac6_media_action=video2"
$dir=(Resolve-Path pruebas).Path
& herramientas/probar.ps1 -Segundos $Segundos -Capturas $Capturas -ComoUsuario -Rendimiento -Partida misiones -Guion $g -Extra (@('--ac6_cutscene_log=true','--ac6_skip_intro=false','--ac6_fsr3_output=1920x1080',"--ac6_cvar_script=$cv","--ac6_media_dir=$dir")+$Mas) *> pruebas\$Nombre.log
$d=(gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 1).FullName; $d
sls $d\ac6recomp.log -Pattern 'Cinem|AC6 video|flight st|autotest: .* cvar' | % {$_.Line.Substring(48,[Math]::Min(200,$_.Line.Length-48))}
