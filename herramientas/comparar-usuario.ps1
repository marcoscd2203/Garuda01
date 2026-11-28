# Misión M con los ajustes del usuario en Vulkan (todo) y D3D12 (off): FPS y errores.
param([int]$Mision=1,[int]$Vuelo=60,[int]$Segundos=240,[string[]]$Modos=@('todo','off'),[string[]]$Mas=@(),[double]$Cada=5)
Set-Location E:\AC6\AC6Recomp-vulkan
foreach($m in $Modos){
  & herramientas/probar.ps1 -Mision $Mision -Escala 2 -Segundos $Segundos -HastaVuelo $Vuelo -Rendimiento -Capturas $Cada -ComoUsuario -Extra (@("--ac6_vk_renderer=$m",'--ac6_graphics_backend=d3d12','--ac6_skip_intro=false')+$Mas) *> "pruebas/usu$Mision-$m.log"
  $d=(Get-ChildItem registros -Directory -Filter 'prueba-*'|Sort-Object LastWriteTime|Select-Object -Last 1).Name
  "$m $d"; Select-String "pruebas/usu$Mision-$m.log" -Pattern '^Rendimiento|^Vuelo estable|destello|no se encontr|sin soportar|Errores' | ForEach-Object { $_.Line.Substring(0,[Math]::Min(260,$_.Line.Length)) }
}
