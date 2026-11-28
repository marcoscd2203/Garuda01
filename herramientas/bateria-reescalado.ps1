# Batería de pruebas de reescaladores, generación de cuadros y pausa (sin ventana ni sonido, partidas de prueba).
#   herramientas\bateria-reescalado.ps1            # todas
#   herramientas\bateria-reescalado.ps1 -Solo dlss # las que contienen 'dlss' en el nombre
# Resumen en pruebas\bateria\resumen.txt (una línea por prueba: FPS en vuelo, tirones, errores, cierre).
# Por defecto con la ventana real fuera de la pantalla: desde E2 el reescalado se hace al presentar (composición
# Vulkan), y con la ventana oculta no se presenta nada. -Oculta: como antes.
param([string]$Solo = '', [switch]$Oculta)
Set-Location (Split-Path $PSScriptRoot)
$out = 'pruebas\bateria'
New-Item -ItemType Directory -Force $out | Out-Null
$pausa = '125s:START; 128s:START'
$pruebas = @(
    @{ n = 'fsr3-m9';      m = 9;  e = @('--present_effect=fsr3') },
    @{ n = 'fsr3-m11';     m = 11; e = @('--present_effect=fsr3') },
    @{ n = 'fsr3-m12';     m = 12; e = @('--present_effect=fsr3') },
    @{ n = 'fsr3-pausa';   m = 1;  e = @('--present_effect=fsr3'); g = $pausa },
    @{ n = 'dlss-m1';      m = 1;  e = @('--present_effect=dlss'); g = $pausa },
    @{ n = 'xess-m1';      m = 1;  e = @('--present_effect=xess'); g = $pausa },
    @{ n = 'nis-m1';       m = 1;  e = @('--present_effect=nis');  g = $pausa },
    @{ n = 'fsr3-fg';      m = 1;  e = @('--present_effect=fsr3', '--ac6_frame_generation=true'); g = $pausa },
    @{ n = 'dlss-fg';      m = 1;  e = @('--present_effect=dlss', '--ac6_frame_generation=true') },
    @{ n = 'xess-fg';      m = 1;  e = @('--present_effect=xess', '--ac6_frame_generation=true') },
    @{ n = 'fsr3-fg-4k-reflex'; m = 1; e = @('--present_effect=fsr3', '--ac6_frame_generation=true', '--ac6_reflex=boost', '--ac6_fsr3_output=3840x2160') },
    @{ n = 'fsr3-sinprehud'; m = 1; e = @('--present_effect=fsr3', '--ac6_fsr_prehud=false') }
)
$patron = 'RINGBUFFER|formato \d+ \(.*\) sin soportar|crash|excepci|exception|device lost|pérdida del dispositivo|DEVICE_REMOVED|ffx.*(error|fall)|NGX.*(error|fail)|XeSS.*(error|fail)|FSR.*(error|fall)|DLSS.*(error|fall)'
foreach ($p in $pruebas) {
    if ($Solo -and $p.n -notlike "*$Solo*") { continue }
    $extra = @('--ac6_skip_intro=false') + $p.e
    if ($p.e -notmatch 'fsr3_output') { $extra += '--ac6_fsr3_output=1920x1080' }
    $args = @{ Mision = $p.m; ComoUsuario = $true; Rendimiento = $true; HastaVuelo = 45; Segundos = 320; Extra = $extra }
    if (-not $Oculta) { $args.FueraDePantalla = $true; $args.CapturaVentana = 20 }
    if ($p.g) { $args.Guion = $p.g }
    $t0 = Get-Date
    & herramientas/probar.ps1 @args *> "$out\$($p.n).log"
    $d = Get-ChildItem registros -Directory -Filter prueba-* | Sort-Object LastWriteTime | Select-Object -Last 1
    $juego = Join-Path $d.FullName 'ac6recomp.log'
    $errores = @(Select-String $juego -Pattern $patron -ErrorAction SilentlyContinue | Where-Object { $_.Line -notmatch 'estado por draw|may fall back' } | ForEach-Object { $_.Line.Substring([math]::Min(48, $_.Line.Length)) } | Select-Object -Unique -First 4)
    if (Test-Path (Join-Path $d.FullName 'ventana.png')) { Copy-Item (Join-Path $d.FullName 'ventana.png') "$out\$($p.n).png" -Force }
    $modo = @(Select-String $juego -Pattern 'reescalado activo|generaci|frame gen|Reflex|DLSS|XeSS|NIS' -ErrorAction SilentlyContinue | Where-Object { $_.Line -notmatch 'estado por draw' } | ForEach-Object { $_.Line.Substring([math]::Min(48, $_.Line.Length)) } | Select-Object -Unique -Last 4)
    $vuelo = (Select-String "$out\$($p.n).log" -Pattern 'Rendimiento en vuelo' | Select-Object -Last 1).Line
    $cierre = (Select-String "$out\$($p.n).log" -Pattern 'Prueba de' | Select-Object -Last 1).Line
    $vuelos = @(Select-String $juego -Pattern 'flight started').Count
    $linea = "== $($p.n) ({0:N0} s) $($d.Name)`n  $cierre`n  $vuelo`n  vuelos: $vuelos`n  modo: $($modo -join ' | ')`n  errores: $(if ($errores) { $errores -join ' | ' } else { 'ninguno' })" -f ((Get-Date) - $t0).TotalSeconds
    $linea | Tee-Object -FilePath "$out\resumen.txt" -Append
}
