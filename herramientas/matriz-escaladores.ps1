# Prueba los escaladores en vuelo, uno tras otro: herramientas\matriz-escaladores.ps1 -Nombre base -Mision 1
# Cada caso: 'etiqueta|efecto|escala interna|salida|opciones extra separadas por espacios'.
param([string]$Nombre = 'base', [int]$Mision = 1, [int]$Vuelo = 25, [int]$Segundos = 220, [double]$Cada = 5,
      [string[]]$Casos = @('sin|bilinear|1.5|1920x1080|', 'fsr3|fsr3|1.5|1920x1080|', 'fsr3q|fsr3|1|1920x1080|', 'dlss|dlss|1.5|1920x1080|',
                           'dlssq|dlss|1|1920x1080|', 'xess|xess|1|1920x1080|', 'nis|nis|1|1920x1080|'),
      [string]$Guion = '')
$raiz = Split-Path $PSScriptRoot -Parent
$destino = Join-Path $raiz "pruebas\matriz-$Nombre"
New-Item -ItemType Directory -Force $destino | Out-Null
foreach ($caso in $Casos) {
    $c = $caso -split '\|'
    $extra = @("--present_effect=$($c[1])", "--ac6_vk_scale=$($c[2])", '--ac6_upscale_quality=manual', '--ac6_vk_renderer=todo',
               '--ac6_graphics_backend=d3d12', '--ac6_fsr3_log=true', '--ac6_skip_intro=false')
    if ($c[3]) { $extra += "--ac6_fsr3_output=$($c[3])" }
    if ($c[4]) { $extra += ($c[4] -split ' ') }
    $p = @{ Mision = $Mision; HastaVuelo = $Vuelo; Segundos = $Segundos; Rendimiento = $true; Capturas = $Cada; Extra = $extra }
    if ($Guion) { $p.Guion = $Guion }
    & "$PSScriptRoot\probar.ps1" @p *> "$destino\$($c[0]).txt"
    $d = Get-ChildItem "$raiz\registros" -Directory -Filter 'prueba-*' | Sort-Object Name | Select-Object -Last 1
    Set-Content "$destino\$($c[0]).ruta" $d.FullName
    "$($c[0]): $($d.Name)"
    Select-String "$destino\$($c[0]).txt" -Pattern '^Rendimiento en vuelo|^Vuelo estable|CRASH|terminó solo' | ForEach-Object { '  ' + $_.Line }
}
