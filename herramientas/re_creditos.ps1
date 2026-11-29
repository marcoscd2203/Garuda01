<#
  Ingeniería inversa de los créditos: con la partida de pruebas 'misiones' entra en CAMPAIGN > CONTINUE > HANGAR
  (cuenta 16.702.730; en save.dat, u32 big-endian en 0x61B0) y busca ese valor en la memoria del juego, el
  bloque del save alrededor y los punteros a ese bloque. Resultado en registros\re-creditos-<fecha>\.
#>
param([long]$Creditos = 16702730, [int]$EnHangar = 110)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
$esc = Join-Path $PSScriptRoot 'perfil\Escaner.exe'
$out = Join-Path $raiz ('registros\re-creditos-{0:yyyyMMdd-HHmmss}' -f (Get-Date))
New-Item -ItemType Directory -Force $out | Out-Null
$guion = '?6s-36s/2s:START; ?10s-43.6s/1.5s:A; ?9.6s-43.6s/1.5s:LEFT*0.2s; 49s:A; 53s:A; ?58s-86s/4s:A; 94s:DOWN*0.15s; 97s:A'
$job = Start-Job -ScriptBlock { param($p, $g) & $p -Partida misiones -Guion $g -Segundos 200 -Capturas 10 } -ArgumentList (Join-Path $PSScriptRoot 'probar.ps1'), $guion
$p = $null
for ($i = 0; $i -lt 90 -and -not $p; $i++) { Start-Sleep 1; $p = Get-Process Garuda -ErrorAction SilentlyContinue | ? Path -like '*pruebas\bin*' }
if (-not $p) { throw 'la prueba no arrancó' }
$log = Join-Path (Get-ChildItem (Join-Path $raiz 'pruebas') -Directory -Filter 'prueba-*' | Sort LastWriteTime | Select -Last 1).FullName 'ac6recomp.log'
$t0 = $null
for ($i = 0; $i -lt 90 -and -not $t0; $i++) {
    Start-Sleep 1
    $m = Select-String -Path $log -Pattern '^\[(.{23})\].*AC6 autotest: guion de mando' -ErrorAction SilentlyContinue | Select -First 1
    if ($m) { $t0 = [datetime]::ParseExact($m.Matches[0].Groups[1].Value, 'yyyy-MM-dd HH:mm:ss.fff', $null) }
}
"t0 = $t0 (pid $($p.Id))" | Tee-Object "$out\re.log" -Append
$w = ($t0.AddSeconds($EnHangar) - (Get-Date)).TotalSeconds; if ($w -gt 0) { Start-Sleep -Milliseconds ([int]($w * 1000)) }
"valor: " + (& $esc $p.Id nuevo u32 $Creditos "$out\c.bin") | Tee-Object "$out\re.log" -Append
& $esc $p.Id mostrar "$out\c.bin" 50 | Tee-Object "$out\re.log" -Append
"sistema (0x826E4E54):" | Tee-Object "$out\re.log" -Append
& $esc $p.Id leer 826E4E50 16 2>&1 | Tee-Object "$out\re.log" -Append
# Bloque de 0x8000 bytes alrededor de cada candidato (para compararlo con save.dat)
foreach ($l in (& $esc $p.Id mostrar "$out\c.bin" 50)) {
    if ($l -match '^\s*([0-9A-Fa-f]{8})') {
        $a = [Convert]::ToUInt32($Matches[1], 16)
        $ini = $a - 0x61B0
        (& $esc $p.Id leer ('{0:X8}' -f $ini) 28672) | Set-Content "$out\bloque-$($Matches[1]).txt"
        "punteros a [$('{0:X8}' -f ($a - 0x8000)), $($Matches[1])]:" | Tee-Object "$out\re.log" -Append
        & $esc $p.Id punteros ('{0:X8}' -f ($a - 0x8000)) $Matches[1] | Select -First 60 | Tee-Object "$out\re.log" -Append
    }
}
Wait-Job $job -Timeout 200 | Out-Null; Receive-Job $job | Select -Last 3
Get-Process Garuda -ErrorAction SilentlyContinue | ? Path -like '*pruebas\bin*' | Stop-Process -Force
"listo: $out"
