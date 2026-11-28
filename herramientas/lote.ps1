# Lanza la prueba de grabación cuando no haya otra prueba en marcha.
Set-Location (Split-Path $PSScriptRoot)
Remove-Item pruebas/media -Recurse -Force -ErrorAction SilentlyContinue
& herramientas/probar.ps1 -Mision 3 -Segundos 300 -HastaVuelo 70 -Capturas 5 -ComoUsuario -FueraDePantalla -Rendimiento -Extra '--ac6_skip_intro=false','--ac6_fsr3_output=2560x1440','--ac6_media_dir=E:/AC6/AC6Recomp-vulkan/pruebas/media','--ac6_cvar_script=100:ac6_media_action=video1;115:ac6_media_action=captura1;130:ac6_media_action=video2;140:ac6_media_action=video3' *> pruebas/grabacion.log
& herramientas/matriz.ps1 -Nombre x15
