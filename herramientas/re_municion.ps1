<#
  Ingeniería inversa de la munición: lanza una prueba oculta que dispara un misil (B)
  cada 15 s a partir del segundo 100, y escanea la memoria del juego entre disparos
  (99 -> 98 -> 97 -> 96 en el F-16C de la misión 1). Resultado en registros\re-municion-<fecha>\.
#>
param([int]$Inicial = 99, [string]$Tipo = 'u16')
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
$esc = Join-Path $PSScriptRoot 'perfil\Escaner.exe'
$out = Join-Path $raiz ('registros\re-municion-{0:yyyyMMdd-HHmmss}' -f (Get-Date))
New-Item -ItemType Directory -Force $out | Out-Null
$guion = '?6s-600s/1.2s:A; ?5.5s-600s/1.2s:LEFT*0.2s; ?6s-600s/4s:START; !0s-3600s:LB+RB; !100s-3600s/15s:B*0.3s'
$job = Start-Job -ScriptBlock { param($p, $g) & $p -Guion $g -Segundos 260 -Capturas 5 } -ArgumentList (Join-Path $PSScriptRoot 'probar.ps1'), $guion

# esperar al juego y a su primer cuadro
$p = $null
for ($i = 0; $i -lt 60 -and -not $p; $i++) { Start-Sleep 1; $p = Get-Process Garuda -ErrorAction SilentlyContinue | ? Path -like '*pruebas\bin*' }
if (-not $p) { throw 'la prueba no arrancó' }
$log = Join-Path (Get-ChildItem (Join-Path $raiz 'pruebas') -Directory -Filter 'prueba-*' | Sort LastWriteTime | Select -Last 1).FullName 'ac6recomp.log'
$t0 = $null
for ($i = 0; $i -lt 60 -and -not $t0; $i++) {
    Start-Sleep 1
    $m = Select-String -Path $log -Pattern '^\[(.{23})\].*AC6 autotest: guion de mando' -ErrorAction SilentlyContinue | Select -First 1
    if ($m) { $t0 = [datetime]::ParseExact($m.Matches[0].Groups[1].Value, 'yyyy-MM-dd HH:mm:ss.fff', $null) }
}
"t0 = $t0 (pid $($p.Id))" | Tee-Object "$out\re.log" -Append
function Esperar($seg) { $w = ($t0.AddSeconds($seg) - (Get-Date)).TotalSeconds; if ($w -gt 0) { Start-Sleep -Milliseconds ([int]($w * 1000)) } }
function Paso($nombre, [string[]]$argv) { $r = & $esc $p.Id @argv; "$nombre : $r" | Tee-Object "$out\re.log" -Append }

$vuelo = $false
for ($i = 0; $i -lt 100 -and -not $vuelo; $i++) { Start-Sleep 1; $vuelo = [bool](Select-String -Path $log -Pattern 'botones=0x0300' -Quiet) }
"en vuelo: $vuelo" | Tee-Object "$out\re.log" -Append
Esperar 96
Paso "t96 = $Inicial" @('nuevo', $Tipo, $Inicial, "$out\c0.bin")
$v = $Inicial
foreach ($k in 1..4) {
    Esperar (96 + 15 * $k)
    $v--
    Paso "t$(96 + 15 * $k) = $v" @('filtrar', $Tipo, "$v", "$out\c$($k-1).bin", "$out\c$k.bin")
}
& $esc $p.Id mostrar "$out\c4.bin" 40 | Tee-Object "$out\re.log" -Append
Receive-Job $job -Wait | Select -First 8 | Tee-Object "$out\re.log" -Append
