# Recorre las misiones y deja pruebas/misiones-<Nombre>.txt con la carpeta de registro de cada una.
param([string]$Nombre='usuario',[int[]]$Misiones=(1..15),[int]$Vuelo=60,[string[]]$Extra=@())
Set-Location E:\AC6\AC6Recomp-vulkan
$lista="pruebas/misiones-$Nombre.txt"
Remove-Item $lista -ErrorAction SilentlyContinue
foreach($m in $Misiones){
  & herramientas/probar.ps1 -Mision $m -Segundos 400 -HastaVuelo $Vuelo -Capturas 5 -ComoUsuario -Extra (@('--ac6_skip_intro=false')+$Extra) *> "pruebas/m$m-$Nombre.log"
  $d=(Get-ChildItem registros -Directory -Filter 'prueba-*' | Sort-Object LastWriteTime | Select-Object -Last 1).Name
  $r=(Get-Content "pruebas/m$m-$Nombre.log" | Select-String 'en vuelo' | Select-Object -First 1)
  Add-Content $lista "$m $d $r"
}
