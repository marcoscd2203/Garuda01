<#
  Compara el coste de GPU de varias variantes en vuelo (misión 1, autopiloto, oculto, sin sonido).
  Para cada variante: probar.ps1 -Ruta mision1 -ComoUsuario -HastaVuelo N con nvidia-smi
  muestreando cada segundo; promedia uso, reloj y consumo de la GPU en los últimos N-15 s de vuelo.
    herramientas\comparar_gpu.ps1 -Variantes @{ base = @(); sin_terreno = @('--ac6_terrain_hd=false') }
#>
param([System.Collections.IDictionary]$Variantes, [int]$HastaVuelo = 60, [string]$Exe = '', [int]$Escala = 0)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
$res = @()
foreach ($nombre in $Variantes.Keys) {
    $csv = Join-Path $env:TEMP "ac6-gpu-$nombre.csv"
    $smi = Start-Process nvidia-smi -ArgumentList '--query-gpu=timestamp,utilization.gpu,clocks.gr,power.draw,memory.used','--format=csv,noheader,nounits','-lms','1000','-f',$csv -WindowStyle Hidden -PassThru
    $extra = @($Variantes[$nombre]); $exeV = $Exe
    if ($extra.Count -and $extra[0] -like 'exe=*') { $exeV = $extra[0].Substring(4); $extra = @($extra | Select-Object -Skip 1) }
    $a = @{ Ruta = 'mision1'; ComoUsuario = $true; Rendimiento = $true; HastaVuelo = $HastaVuelo; Segundos = 400; Capturas = 20 }
    if ($extra.Count) { $a.Extra = [string[]]$extra }
    if ($exeV) { $a.Exe = $exeV }
    if ($Escala) { $a.Escala = $Escala }
    $out = & (Join-Path $PSScriptRoot 'probar.ps1') @a 2>&1 | Out-String
    Stop-Process -Id $smi.Id -Force -ErrorAction SilentlyContinue
    $fin = Get-Date
    $filas = Get-Content $csv | Where-Object { $_ -match '^\d{4}/\d\d/\d\d \d\d:\d\d:\d\d\.\d{3}, \d+, \d+, [\d.]+, \d+' } | ForEach-Object { $c = $_ -split ',\s*'; [pscustomobject]@{ t = [datetime]::ParseExact($c[0].Trim(), "yyyy/MM/dd HH:mm:ss.fff", [Globalization.CultureInfo]::InvariantCulture); u = [double]$c[1]; mhz = [double]$c[2]; w = [double]$c[3]; mem = [double]$c[4] } }
    $ult = $filas | Where-Object { $_.t -gt $fin.AddSeconds(-($HastaVuelo - 10)) -and $_.t -lt $fin.AddSeconds(-5) }
    $vuelo = ($out -split "`n" | Where-Object { $_ -match 'Rendimiento en vuelo' }) -join ''
    $cpuL = ($out -split "`n" | Where-Object { $_ -match 'RAM .* CPU' }) -join ''
    if ($cpuL -match 'CPU ([0-9.,]+)') { $nucleos = [double]($Matches[1] -replace ',', '.') } else { $nucleos = 0 }
    $res += [pscustomobject]@{ variante = $nombre; uso = [math]::Round(($ult | Measure-Object u -Average).Average, 1)
        mhz = [math]::Round(($ult | Measure-Object mhz -Average).Average); w = [math]::Round(($ult | Measure-Object w -Average).Average, 1)
        mem = [math]::Round(($ult | Measure-Object mem -Maximum).Maximum)
        cpu_pct = [math]::Round(100 * $nucleos / [Environment]::ProcessorCount, 1); vuelo = $vuelo.Trim() }
    $res[-1] | Format-List | Out-String | Write-Host
}
$res | Format-Table -AutoSize | Out-String -Width 300
