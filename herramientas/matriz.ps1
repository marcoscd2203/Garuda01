# Pasada de escaladores, escalas, generación de cuadros, pantalla ancha y sesión larga (motor Vulkan).
# Deja pruebas/matriz-<Nombre>.txt con la carpeta de registro y el rendimiento de cada caso.
param([string]$Nombre='x',[string[]]$Solo=@(),[int]$Mision=3,[int]$Vuelo=25,[int]$Larga=20)
Set-Location (Split-Path $PSScriptRoot)
$lista="pruebas/matriz-$Nombre.txt"
Remove-Item $lista -ErrorAction SilentlyContinue
$qhd='--ac6_fsr3_output=2560x1440'; $uhd='--ac6_fsr3_output=3840x2160'
function E($ef,$calidad,$salida){ @("--present_effect=$ef","--ac6_upscale_quality=$calidad",$salida) }
$casos=[ordered]@{
 'fsr3-calidad'     = E fsr3 quality $qhd
 'fsr3-equilibrado' = E fsr3 balanced $qhd
 'fsr3-rendimiento' = E fsr3 performance $qhd
 'dlss-nativo'      = E dlss native $qhd
 'dlss-calidad'     = E dlss quality $qhd
 'dlss-equilibrado' = E dlss balanced $qhd
 'dlss-rendimiento' = E dlss performance $qhd
 'xess-nativo'      = E xess native $qhd
 'xess-calidad'     = E xess quality $qhd
 'xess-equilibrado' = E xess balanced $qhd
 'bilineal-x2'      = @('--present_effect=bilinear','--ac6_upscale_quality=manual','--ac6_vk_scale=2')
 'escala-2.5'       = @('--present_effect=bilinear','--ac6_upscale_quality=manual','--ac6_vk_scale=2.5')
 'escala-3'         = @('--present_effect=bilinear','--ac6_upscale_quality=manual','--ac6_vk_scale=3')
 'fsr3-4k-calidad'  = E fsr3 quality $uhd
 'dlss-4k-rend'     = E dlss performance $uhd
 'fsr3-4k-nativo'   = E fsr3 native $uhd
 'V:lanczos'        = @('--present_effect=lanczos','--ac6_upscale_quality=manual','--ac6_vk_scale=1')
 'V:cas'            = @('--present_effect=cas','--ac6_upscale_quality=manual','--ac6_vk_scale=1')
 'V:fsr1'           = @('--present_effect=fsr','--ac6_upscale_quality=manual','--ac6_vk_scale=1')
 'V:nis'            = @('--present_effect=nis','--ac6_upscale_quality=manual','--ac6_vk_scale=1')
 'V:gc-fsr3-30'     = (E fsr3 quality $qhd)+@('--ac6_frame_generation=true','--ac6_fps_target=30')
 'V:gc-dlss-30'     = (E dlss quality $qhd)+@('--ac6_frame_generation=true','--ac6_fps_target=30')
 'V:gc-fsr3-60'     = (E fsr3 quality $qhd)+@('--ac6_frame_generation=true')
 'ancha-21x9'       = (E fsr3 native '--ac6_fsr3_output=2560x1080')+@('--ac6_widescreen=true','--ac6_widescreen_test_aspect=2.37')
 'ancha-32x9'       = (E fsr3 native '--ac6_fsr3_output=3840x1080')+@('--ac6_widescreen=true','--ac6_widescreen_test_aspect=3.56')
 'L:larga'          = E fsr3 quality $qhd
}
foreach($k in $casos.Keys){
  $n=$k -replace '^.:',''
  if($Solo.Count -and $Solo -notcontains $n){ continue }
  $a=@{ Mision=$Mision; Segundos=400; HastaVuelo=$Vuelo; Capturas=5; ComoUsuario=$true; Extra=(@('--ac6_skip_intro=false','--ac6_fsr3_log=true',"--ac6_media_dir=E:/AC6/AC6Recomp-vulkan/pruebas/media/$n",'--ac6_cvar_script=112:ac6_media_action=captura1')+$casos[$k]) }
  if($k.StartsWith('V:')){ $a.FueraDePantalla=$true; $a.CapturaVentana=15; $a.Capturas=0 }
  if($k.StartsWith('L:')){ $a.HastaVuelo=60*$Larga; $a.Segundos=60*$Larga+400; $a.Capturas=60 }
  & herramientas/probar.ps1 @a *> "pruebas/matriz-$n-$Nombre.log"
  $d=(Get-ChildItem registros -Directory -Filter 'prueba-*' | Sort-Object LastWriteTime | Select-Object -Last 1).Name
  $r=(Get-Content "pruebas/matriz-$n-$Nombre.log" | Select-String 'en vuelo' | Select-Object -First 1)
  $c=(Get-Content "pruebas/matriz-$n-$Nombre.log" | Select-String -Pattern 'crash|cierre inesperado|excepci' | Select-Object -First 1)
  Add-Content $lista "$n $d $r $c"
}
