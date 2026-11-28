# Misión real con los ajustes del usuario a 1080p (sin ventana ni sonido); resumen del hilo de grabación.
#   herramientas\m1.ps1 -Mision 3 -Vuelo 60 -Extra '--ac6_vk_pass_times=true'
param([string]$Nombre='m1',[int]$Mision=1,[int]$Vuelo=30,[string[]]$Extra=@(),[double]$Capturas=0,[string]$Patron='hilo por partes|por tramos|sombra:|VK pase |lote lento')
Set-Location (Split-Path $PSScriptRoot)
& herramientas/probar.ps1 -Mision $Mision -ComoUsuario -Rendimiento -Capturas $Capturas -HastaVuelo $Vuelo -Segundos 300 -Extra (@('--ac6_skip_intro=false','--ac6_fsr3_output=1920x1080')+$Extra) *> pruebas/$Nombre.log
$d=gci registros -dir -filter prueba-*|sort LastWriteTime|select -last 1
"$($d.FullName)"
sls -Path "$($d.FullName)\ac6recomp.log" -Pattern $Patron|select -last 9|select -first 8|%{$_.Line.Substring(48)}
sls pruebas/$Nombre.log -Pattern 'en vuelo:|Prueba de|estable'|% Line
