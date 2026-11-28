# Cinemática de partida nueva grabada en video (F8 por cvar). START solo en los logos (luego la saltaría).
#   herramientas\cine-nueva.ps1 -Nombre cine-nueva -Desde 30 -Hasta 230 -Mas '--ac6_cutscene_60=false'
param([string]$Nombre='cine-nueva',[int]$Desde=30,[int]$Hasta=230,[int]$Segundos=250,[double]$Capturas=2,[string]$Guion='?6s-600s/1.2s:A; ?5.5s-60s/1.2s:LEFT*0.2s; ?6s-30s/4s:START',[string[]]$Mas=@())
Set-Location (Split-Path $PSScriptRoot)
$cv="${Desde}s:ac6_media_action=video1;${Hasta}s:ac6_media_action=video2"
$dir=(Resolve-Path pruebas).Path
& herramientas/probar.ps1 -Segundos $Segundos -Capturas $Capturas -ComoUsuario -Guion $Guion -Extra (@('--ac6_cutscene_log=true','--ac6_skip_intro=false','--ac6_fsr3_output=1920x1080',"--ac6_cvar_script=$cv","--ac6_media_dir=$dir")+$Mas) *> pruebas\$Nombre.log
$d=(gci registros -dir -filter prueba-*| sort LastWriteTime | select -last 1).FullName; $d
sls $d\ac6recomp.log -Pattern 'Cinem|AC6 video:|flight st' | select -first 30 | % {$_.Line.Substring(48,[Math]::Min(200,$_.Line.Length-48))}
