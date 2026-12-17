<#
  Perfil de CPU del juego en marcha: qué hilos gastan CPU y en qué funciones.
    herramientas\perfilar.ps1 -Segundos 30                 # el ac6recomp de pruebas\bin
    herramientas\perfilar.ps1 -Proceso 1234 -Segundos 20
  Deja en registros\perfil-<fecha>\ :
    hilos.csv      CPU por hilo (núcleos) y muestras
    funciones.csv  funciones más vistas por hilo (símbolos del .pdb vía llvm-symbolizer)
#>
param([int]$Proceso = 0, [double]$Segundos = 30, [int]$Hz = 250, [int]$Top = 40,
      [int]$Niveles = 1)  # con más de 1: también quién llamó a quien llamó a la DLL (pila aproximada)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
$src = Join-Path $PSScriptRoot 'perfil\Perfil.cs'
$exeP = Join-Path $PSScriptRoot 'perfil\Perfil.exe'
if (-not (Test-Path $exeP) -or (Get-Item $src).LastWriteTime -gt (Get-Item $exeP).LastWriteTime) {
    $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    & $csc /nologo /optimize+ /platform:x64 "/out:$exeP" $src | Out-Null
    if ($LASTEXITCODE) { throw 'No se pudo compilar Perfil.exe' }
}
if (-not $Proceso) {
    $p = Get-Process Garuda -ErrorAction SilentlyContinue | Where-Object { $_.Path -like (Join-Path $raiz 'pruebas\bin\*') } | Select-Object -First 1
    if (-not $p) { throw 'No hay ninguna prueba corriendo (pruebas\bin\Garuda.exe); usa -Proceso' }
    $Proceso = $p.Id
}
$proc = Get-Process -Id $Proceso
$game = $proc.Path
$dir = Join-Path $raiz ('registros\perfil-{0:yyyyMMdd-HHmmss}' -f (Get-Date))
New-Item -ItemType Directory -Force $dir | Out-Null
$csv = Join-Path $dir 'muestras.csv'
& $exeP $Proceso ([string]$Segundos) $csv $Hz $Niveles
if ($LASTEXITCODE) { throw 'Perfil.exe falló' }
Move-Item (Join-Path $dir 'muestras-hilos.csv') (Join-Path $dir 'hilos.csv') -Force

# Símbolos: llvm-symbolizer con el .pdb junto al exe.
$sym = 'C:\Program Files\LLVM\bin\llvm-symbolizer.exe'
$rows = Import-Csv $csv
$rvas = $rows | ForEach-Object { if ($_.rva -like 'fuera*') { [regex]::Matches($_.rva, '<-(0x[0-9A-F]+)') | ForEach-Object { $_.Groups[1].Value } } else { $_.rva } } | Sort-Object -Unique
$nombre = @{}
if ((Test-Path $sym) -and $rvas) {
    $in = Join-Path $dir 'rvas.txt'
    # llvm-symbolizer espera direcciones de la imagen: base preferida (0x140000000) + rva.
    $rvas | ForEach-Object { '0x{0:X}' -f (0x140000000 + [Convert]::ToInt64($_.Substring(2), 16)) } | Set-Content $in
    # Con varias direcciones, llvm-symbolizer escribe un único arreglo JSON.
    $todas = @(Get-Content $in)
    for ($k = 0; $k -lt $todas.Count; $k += 500) {
        $lote = $todas[$k..([math]::Min($k + 499, $todas.Count - 1))]
        $json = (& $sym --obj=$game --functions=linkage --no-inlines --output-style=JSON @lote) -join ''
        # Windows PowerShell 5.1 devuelve el arreglo JSON como un solo elemento; PowerShell 7, enumerado.
        $res = @($json | ConvertFrom-Json)
        if ($res.Count -eq 1 -and $res[0] -is [array]) { $res = @($res[0]) }
        for ($i = 0; $i -lt $res.Count; $i++) {
            $f = $res[$i].Symbol[0].FunctionName
            $nombre[$rvas[$k + $i]] = if ($f) { $f } else { '?' }
        }
    }
    Remove-Item $in
}
$func = $rows | ForEach-Object {
    $f = if ($_.rva -like 'fuera*') { $m = ($_.rva -split ':', 2)[1]; if ($m -match '^([^<]*)((<-0x[0-9A-F]+)+)$') { $dll = $Matches[1]; $cad = ([regex]::Matches($Matches[2], '0x[0-9A-F]+') | ForEach-Object { $q = $nombre[$_.Value]; if ($q) { $q } else { $_.Value } }) -join ' <- '; "($dll) <- $cad" } elseif ($m) { "($m)" } else { '(DLL del sistema o del driver)' } } elseif ($nombre[$_.rva]) { $nombre[$_.rva] } else { $_.rva }
    [pscustomobject]@{ hilo = $(if ($_.nombre) { $_.nombre } else { 'hilo ' + $_.hilo }); funcion = $f; muestras = [int]$_.muestras }  # sin nombre: su número (17/12)
} | Group-Object hilo, funcion | ForEach-Object {
    [pscustomobject]@{ hilo = $_.Group[0].hilo; funcion = $_.Group[0].funcion; muestras = ($_.Group | Measure-Object muestras -Sum).Sum }
}
$total = ($func | Measure-Object muestras -Sum).Sum
$func | Sort-Object muestras -Descending | ForEach-Object {
    $_ | Add-Member porcentaje ([math]::Round(100.0 * $_.muestras / [math]::Max(1, $total), 2)) -PassThru
} | Export-Csv (Join-Path $dir 'funciones.csv') -NoTypeInformation -Encoding utf8

"Perfil: $dir"
'CPU por hilo (núcleos):'
Import-Csv (Join-Path $dir 'hilos.csv') | Sort-Object { [double]$_.cpu_nucleos } -Descending | Select-Object -First 10 |
    ForEach-Object { '  {0,6:n3}  {1}' -f [double]$_.cpu_nucleos, $(if ($_.nombre) { $_.nombre } else { "hilo $($_.hilo)" }) }
"Funciones con más muestras (de $total):"
Import-Csv (Join-Path $dir 'funciones.csv') | Select-Object -First $Top |
    ForEach-Object { '  {0,5}%  [{1}] {2}' -f $_.porcentaje, $_.hilo, $_.funcion }
