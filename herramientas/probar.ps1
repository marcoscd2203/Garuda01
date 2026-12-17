<#
  Prueba del juego: ejecuta una copia del exe en una carpeta temporal, con partidas,
  configuración y registro propios (no toca Documentos\ac6recomp ni la instalación),
  sin sonido, con la ventana oculta y con EcoQoS desactivado para ese proceso.
  Al terminar resume el registro.

    herramientas\probar.ps1 -Segundos 60
    herramientas\probar.ps1 -Ruta mision1 -Segundos 300 -Rendimiento
    herramientas\probar.ps1 -Guion '?8s-60s/1.5s:A' -Segundos 90
    herramientas\probar.ps1 -Exe E:\AC6\AC6Recomp\Garuda.exe -Escala 2 -Extra '--ac6_widescreen=true'

  -Ruta       nombre de herramientas\rutas.txt (guion de mando)
  -Guion      guion directo (ac6_pad_script; sintaxis en Source\src\ac6_autotest.cpp)
  -Mision     1-15: entra en esa misión por FREE MISSION con la partida 'misiones' y vuela con
              autopiloto; -Dificultad EASY/NORMAL/HARD/EXPERT/ACE (por defecto EASY)
              (-Guion añade pasos al de la misión)
    herramientas\probar.ps1 -Mision 7 -Dificultad HARD -Rendimiento -HastaVuelo 120 -Segundos 400
  -Rendimiento  registra FPS cada 5 s y da el resumen desde que empieza el vuelo
  -HastaVuelo   termina la prueba N segundos después de empezar a volar (0 = no)
  -Partidas   carpeta de partidas a copiar (por defecto, vacía: partida nueva)
  -Partida    nombre de una partida de prueba guardada (pruebas\partidas\<nombre>)
  -GuardarPartida  al terminar, guarda las partidas de la prueba como pruebas\partidas\<nombre>
              (con respaldo de la anterior en pruebas\partidas\<nombre>.anterior)
    herramientas\probar.ps1 -Ruta mision1 -Segundos 600 -GuardarPartida campaña
    herramientas\probar.ps1 -Partida campaña -Ruta mision1 -Rendimiento

  Siempre sin sonido (audio_mute) y oculto (--hidden y ventana Hidden; salvo -Visible). Cada prueba
  deja registros\prueba-<fecha>\ con el registro del juego y el registro de problemas
  (rendimiento.csv, tirones.csv, problemas.log, problemas-resumen.csv), y añade una fila por
  problema a registros\problemas.csv (historial de todas las pruebas, para ir resolviéndolos).
#>
param(
    [int]$Segundos = 60,
    [string]$Exe = '',
    [string]$Preset = 'win-amd64-relwithdebinfo',
    [string]$Iso = '',
    [string]$Ruta = '',
    [string]$Guion = '',
    [int]$Mision = 0,               # 1-15: entra en esa misión por FREE MISSION (partida 'misiones')
    [string]$Dificultad = 'EASY',   # con -Mision: EASY, NORMAL, HARD, EXPERT o ACE
    # Con -Mision: paso de vuelo. LB+RB (el autopiloto del juego) no nivela con el mando de la prueba: el avión
    # sigue en picado y se estrella a los 35 s, igual que sin tocar nada (01/12). Un tirón del stick (LY=-40, 1 s
    # cada 12 s; -20 cae en la zona muerta) lo mantiene en el aire ~166 s, hasta que lo derriban los misiles.
    [string]$Autopiloto = '!0s-3600s/12s:LY=-40*1s',
    # Piloto de crucero de lazo cerrado (ac6_autotest_crucero, 15/12): mantiene esta altura en metros con un viraje
    # suave y acelerador a fondo 20 s de cada 40; reemplaza los tirones de -Autopiloto (que acaban en picado). 0 = no.
    [int]$Crucero = 0,
    [switch]$Rendimiento,
    [int]$HastaVuelo = 0,
    [int]$Escala = 1,
    [string]$Partidas = '',
    [string]$Partida = '',
    [string]$GuardarPartida = '',
    [switch]$Visible,
    [switch]$Minimizada,
    [switch]$FueraDePantalla, # ventana real fuera de la pantalla, sin foco: prueba la presentación sin mostrar nada
    [double]$CapturaVentana = 0, # con -FueraDePantalla: segundos tras empezar el vuelo a los que se captura la ventana
    [switch]$CacheFria,     # borra la caché de shaders para medir el primer arranque
    [switch]$ComoUsuario,   # copia los ajustes gráficos del ac6recomp.toml de la instalación
    [switch]$PerfilGpu,     # tiempo de GPU por draw/copia (gpu-pases.csv en el registro)
    [double]$Capturas = 10, # segundos entre capturas de imagen (0 = sin capturas)
    [string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'

function DesactivarModoEficiencia([System.Diagnostics.Process]$Proceso) {
    if (-not ('AC6Test.PowerThrottling' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace AC6Test {
    public static class PowerThrottling {
        const int ProcessPowerThrottling = 4;
        const uint ExecutionSpeed = 1;

        [StructLayout(LayoutKind.Sequential)]
        struct State {
            public uint Version, ControlMask, StateMask;
        }

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool SetProcessInformation(IntPtr handle, int informationClass, ref State state, int size);

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool GetProcessInformation(IntPtr handle, int informationClass, ref State state, int size);

        public static bool Disable(IntPtr handle) {
            int size = Marshal.SizeOf(typeof(State));
            var state = new State { Version = 1, ControlMask = ExecutionSpeed };
            if (!SetProcessInformation(handle, ProcessPowerThrottling, ref state, size))
                throw new Win32Exception(Marshal.GetLastWin32Error());

            state = new State { Version = 1 };
            if (!GetProcessInformation(handle, ProcessPowerThrottling, ref state, size))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            return (state.ControlMask & ExecutionSpeed) != 0 && (state.StateMask & ExecutionSpeed) == 0;
        }
    }
}
'@
    }
    if (-not [AC6Test.PowerThrottling]::Disable($Proceso.Handle)) {
        throw 'Windows no confirmó que EcoQoS esté desactivado'
    }
}

$raiz = Split-Path $PSScriptRoot -Parent
if (-not $Exe) {
    $Exe = Get-ChildItem (Join-Path $raiz "Source\out\build\$Preset") -Filter Garuda.exe -Recurse |
        Select-Object -First 1 -ExpandProperty FullName
}
if (-not $Iso) {
    $Iso = Get-ChildItem (Split-Path $raiz -Parent) -Filter *.iso | Select-Object -First 1 -ExpandProperty FullName
}
if ($Mision -gt 0) {
    # Misión concreta por FREE MISSION (necesita una partida con misiones superadas; por defecto
    # la de pruebas 'misiones'). Carga el FILE 01 (IZQUIERDA = SÍ), CAMPAIGN, FREE MISSION (3 abajo),
    # dificultad (abajo desde EASY), misión (derecha desde la 01) y luego A/START hasta el vuelo
    # (briefing, hangar con el avión por defecto). En vuelo, tirones del stick hacia atrás (-Autopiloto).
    # Ojo: IZQUIERDA sigue hasta los 43,6 s (la carga de la partida a veces tarda más de 40 s) y en el hangar
    # cambia el color del avión: según en qué pantalla caiga, sale una pintura u otra (no es un fallo, 01/12).
    if ($Mision -gt 15) { throw '-Mision va de 1 a 15' }
    if ($Ruta) { throw '-Mision no se combina con -Ruta' }
    $guionExtra = $Guion   # con -Mision, -Guion añade pasos (p. ej. '!120s-140s:A' para disparar el cañón)
    if (-not $Partida -and -not $Partidas) { $Partida = 'misiones' }
    $niveles = @('EASY', 'NORMAL', 'HARD', 'EXPERT', 'ACE')
    $nivel = [array]::IndexOf($niveles, $Dificultad.ToUpper())
    if ($nivel -lt 0) { throw "-Dificultad: $($niveles -join ', ')" }
    # Los pasos de los menús van con '^' (solo antes de 3 s seguidos en vuelo): luego dejan de pulsarse para
    # siempre, así no abren la pausa si la carga tarda o la misión detiene el vuelo (el falso vuelo de 0,5 s
    # al acabar la carga no cuenta; 01/12).
    # Tiempos sin la intro (ac6_skip_intro, 14/12), los mismos que vuelo-avion.ps1: con los de antes (24 s más
    # tarde) los pasos caían en otras pantallas y TODAS las misiones acababan en la misma pista con el avión parado
    # (recorrido del 15/12 por la mañana, sin validez; corregido el 15/12 a las 12:40).
    # Desde el 17/12: por pantallas del menú (guion-menus.ps1), sin esperas fijas.
    . (Join-Path $PSScriptRoot 'guion-menus.ps1')
    $pasos = @(Get-PasosMenus -Mision $Mision -Nivel $nivel)
    if ($Crucero -le 0) { $pasos += $Autopiloto }
    if ($guionExtra) { $pasos += $guionExtra }
    $Guion = $pasos -join '; '
    Write-Host "Misión $Mision en $($niveles[$nivel]) (FREE MISSION): $Guion"
}
if ($Ruta) {
    $linea = Get-Content (Join-Path $PSScriptRoot 'rutas.txt') |
        Where-Object { $_ -match "^\s*$([regex]::Escape($Ruta))\s*=" } | Select-Object -First 1
    if (-not $linea) { throw "No existe la ruta '$Ruta' en herramientas\rutas.txt" }
    $Guion = ($linea -split '=', 2)[1].Trim()
}

$stamp = '{0:yyyyMMdd-HHmmss}' -f (Get-Date)
# Carpeta fija para el exe de prueba: siempre la misma ruta, así Windows (Firewall,
# SmartScreen) no trata cada prueba como un programa nuevo. Una prueba a la vez.
$bin = Join-Path $raiz 'pruebas\bin'
if (Get-Process Garuda -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$bin*" }) {
    throw 'Ya hay una prueba corriendo desde pruebas\bin'
}
$tmp = Join-Path $raiz "pruebas\prueba-$stamp"
New-Item -ItemType Directory -Force $bin, "$tmp\saves" | Out-Null
Get-ChildItem $bin -Filter 'crash-*.txt' -ErrorAction SilentlyContinue | Remove-Item -Force
if ($CacheFria -and (Test-Path "$bin\cache")) { Remove-Item "$bin\cache" -Recurse -Force }
# Partida de prueba guardada (pruebas\partidas\<nombre>) o carpeta directa.
$guardadas = Join-Path $raiz 'pruebas\partidas'
if ($Partida) {
    $Partidas = Join-Path $guardadas $Partida
    if (-not (Test-Path $Partidas)) { throw "No existe la partida de prueba '$Partida' en $guardadas" }
}
# Siempre una copia: la prueba nunca escribe en la carpeta de origen.
if ($Partidas) {
    Copy-Item (Join-Path $Partidas '*') "$tmp\saves" -Recurse -Exclude 'SOLO-LECTURA.txt'
}
Copy-Item -LiteralPath $Exe -Destination (Join-Path $bin 'Garuda.exe') -Force
# DLL que acompañan al exe (FidelityFX de AMD para FSR 3.1, carga diferida).
Get-ChildItem -LiteralPath ([IO.Path]::GetDirectoryName($Exe)) -Filter '*.dll' -ErrorAction SilentlyContinue |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $bin -Force }
# Asignaciones de mandos de SDL, como en la instalación.
$gcdb = Join-Path $raiz 'Source\packaging\ac6\sdl\gamecontrollerdb.txt'
if (Test-Path $gcdb) { Copy-Item -LiteralPath $gcdb -Destination $bin -Force }
$precarga = Join-Path $raiz 'Source\packaging\ac6\precarga-disco-inicial.txt'   # como en la instalación
if (Test-Path $precarga) { Copy-Item -LiteralPath $precarga -Destination $bin -Force }
$seedDir = Join-Path ([IO.Path]::GetDirectoryName($Exe)) 'cache-seed'   # pack de shaders y pipelines
if (Test-Path -LiteralPath $seedDir) { Copy-Item -LiteralPath $seedDir -Destination $bin -Recurse -Force }
$pdb = [IO.Path]::ChangeExtension($Exe, '.pdb')   # para perfilar.ps1
$glifos = Join-Path (Split-Path $PSScriptRoot -Parent) 'glifos'   # iconos de botones propios (ac6_pad_glyphs)
if (Test-Path -LiteralPath $glifos) { Copy-Item -LiteralPath $glifos -Destination $bin -Recurse -Force }
if (Test-Path -LiteralPath $pdb) { Copy-Item -LiteralPath $pdb -Destination (Join-Path $bin 'Garuda.pdb') -Force }
$log = Join-Path $tmp 'ac6recomp.log'
$conf = @(
    "game_iso = `"$($Iso -replace '\\','/')`""
    "user_data_root = `"$(($tmp -replace '\\','/'))/saves`""
    "log_file = `"$($log -replace '\\','/')`""
    'log_new_file_per_launch = false'
    'audio_mute = true'
    'fullscreen = false'
    'window_width = 1280'
    'window_height = 720'
    "draw_resolution_scale_x = $Escala"
    "draw_resolution_scale_y = $Escala"
    "resolution_scale = $Escala"
    'log_level = "warn"'
    'ac6_skip_intro = true'   # pedido del usuario (14/12): directo a «Pulsa Start»; --ac6_skip_intro=false lo anula
    'headless = true'   # los diálogos del sistema (guardado, perfil) eligen solos la opción por defecto
    "ac6_screenshot_dir = `"$(($tmp -replace '\\','/'))/capturas`""
    "ac6_screenshot_seconds = $Capturas"
    "ac6_issue_log_dir = `"$(($tmp -replace '\\','/'))/problemas`""
)
if ($ComoUsuario) {
    # Ajustes del usuario (gráficos, FPS, mods), sin rutas, ventana, sonido ni trucos.
    $fuera = 'game_iso|dlc_dir|user_data_root|log_.*|audio_mute|fullscreen|window_.*|hidden|headless|ac6_cheats_file|ac6_screenshot_.*|ac6_issue_.*|ac6_pad_script|ac6_perf_log.*|ac6_ammo_.*|ac6_kbm_.*|ac6_pad_.*'
    $usados = @($conf | ForEach-Object { ($_ -split '=', 2)[0].Trim() })
    if (-not $PSBoundParameters.ContainsKey('Escala')) { $usados = @($usados | Where-Object { $_ -notmatch '^(draw_)?resolution_scale' }); $conf = @($conf | Where-Object { $_ -notmatch '^\s*(draw_)?resolution_scale' }) }
    Get-Content (Join-Path (Split-Path $raiz) 'Garuda-Vulkan/juego/ac6recomp.toml') | Where-Object { $_ -match '^\s*([A-Za-z0-9_]+)\s*=' } | ForEach-Object {
        $k = $Matches[1]
        if ($k -notmatch "^($fuera)$" -and $usados -notcontains $k) { $conf += $_ }
    }
}
if ($PerfilGpu) { $conf += "ac6_gpu_profile_file = `"$(($tmp -replace '\\','/'))/gpu-pases.csv`"" }
if ($Guion) { $conf += "ac6_pad_script = `"$Guion`"" }
# Con -Rendimiento también la página Rendimiento del menú F4 (17/12): sus cifras salen cada 5 s en el registro y en
# menu-rendimiento.csv (solo con una ventana que se presente: -FueraDePantalla o -Visible; minimizada no hay imágenes).
if ($Rendimiento) { $conf += 'ac6_perf_log = true'; $conf += 'ac6_perf_sysmon = true' }
if ($Crucero -gt 0) { $conf += "ac6_autotest_crucero = $Crucero" }
$conf | Set-Content "$bin\ac6recomp.toml" -Encoding utf8

$t = [Diagnostics.Stopwatch]::StartNew()
# Por defecto: --hidden (el juego oculta su ventana) y la ventana de Windows oculta.
# -Minimizada: sin --hidden, ventana minimizada. -Visible: ventana normal.
$argv = @($Extra)
if ($FueraDePantalla) { $argv = @('--ac6_test_offscreen=true', '--fullscreen=false') + $argv; $Visible = $true }
if (-not $Visible -and -not $Minimizada) { $argv = @('--hidden=true') + $argv }
$estilo = if ($Visible) { 'Normal' } elseif ($Minimizada) { 'Minimized' } else { 'Hidden' }
$p = Start-Process (Join-Path $bin 'Garuda.exe') -ArgumentList $argv -WorkingDirectory $tmp `
    -WindowStyle $estilo -PassThru
try {
    DesactivarModoEficiencia $p
    Write-Host "Modo de eficiencia desactivado y verificado (PID $($p.Id))."
} catch {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id }
    throw
}
$cpu0 = $null; $vuelo = $null
while (-not $p.HasExited -and $t.Elapsed.TotalSeconds -lt $Segundos) {
    Start-Sleep -Seconds 2
    try { $p.Refresh(); if (-not $cpu0) { $cpu0 = $p.TotalProcessorTime } } catch {}
    if ($HastaVuelo -gt 0 -and (Test-Path $log)) {
        if (-not $vuelo -and (Select-String -Path $log -Pattern 'AC6 autotest: flight started' -Quiet)) {
            $vuelo = $t.Elapsed.TotalSeconds
        }
        if ($vuelo -and $CapturaVentana -gt 0 -and $t.Elapsed.TotalSeconds - $vuelo -ge $CapturaVentana) {
            $CapturaVentana = 0
            & (Join-Path $PSScriptRoot 'capturar-ventana.ps1') -Id $p.Id -Destino "$tmp\ventana.png"
        }
        if ($vuelo -and $t.Elapsed.TotalSeconds - $vuelo -ge $HastaVuelo) { break }
    }
}
$vivo = -not $p.HasExited
$ram = 0; $cpu = 0
if ($vivo) {
    $p.Refresh(); $ram = $p.WorkingSet64 / 1MB
    $cpu = ($p.TotalProcessorTime - $cpu0).TotalSeconds / [math]::Max(1, $t.Elapsed.TotalSeconds - 2)
    # Cierre ordenado (WM_CLOSE a sus ventanas, como al cerrar el juego): así la prueba también
    # comprueba el apagado. Si en 15 s no ha salido, se mata.
    if (-not ('AC6Test.CerrarVentanas' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace AC6Test {
    public static class CerrarVentanas {
        delegate bool EnumProc(IntPtr hwnd, IntPtr lp);
        [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
        public static int Cerrar(uint pid) {
            int n = 0;
            EnumWindows((h, lp) => {
                uint owner; GetWindowThreadProcessId(h, out owner);
                if (owner == pid) { PostMessage(h, 0x0010, IntPtr.Zero, IntPtr.Zero); n++; }
                return true;
            }, IntPtr.Zero);
            return n;
        }
    }
}
'@
    }
    [void][AC6Test.CerrarVentanas]::Cerrar([uint32]$p.Id)
    if ($p.WaitForExit(15000)) {
        $cierre = "cerrado de forma ordenada (código $($p.ExitCode))"
    } else {
        $cierre = 'no se cerró en 15 s: matado'
        Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Seconds 1
}

$destDir = Join-Path $raiz "registros\prueba-$stamp"
New-Item -ItemType Directory -Force $destDir | Out-Null
$destLog = Join-Path $destDir 'ac6recomp.log'
if (Test-Path $log) { Copy-Item $log $destLog }
if (Test-Path "$tmp\ventana.png") { Copy-Item "$tmp\ventana.png" $destDir }
if (Test-Path "$tmp\gpu-pases.csv") { Copy-Item "$tmp\gpu-pases.csv" $destDir }
if (Test-Path "$tmp\problemas") { Copy-Item "$tmp\problemas\*" $destDir }
if (Test-Path "$tmp\capturas") {
    # BMP del juego -> PNG (unas 10 veces más pequeñas).
    Add-Type -AssemblyName System.Drawing
    New-Item -ItemType Directory -Force "$destDir\capturas" | Out-Null
    Get-ChildItem "$tmp\capturas" -Filter *.bmp | ForEach-Object {
        try {
            $img = [System.Drawing.Image]::FromFile($_.FullName)
            $img.Save("$destDir\capturas\$($_.BaseName).png", [System.Drawing.Imaging.ImageFormat]::Png)
            $img.Dispose()
        } catch { Copy-Item $_.FullName "$destDir\capturas" }
    }
    # Volcados en crudo de diagnóstico (texturas .rgba, etc.)
    Get-ChildItem "$tmp\capturas" -File | Where-Object Extension -ne '.bmp' | Copy-Item -Destination "$destDir\capturas"
}
$crash = @(Get-ChildItem $tmp, $bin -Filter 'crash-*.txt' -ErrorAction SilentlyContinue)
foreach ($c in $crash) { Copy-Item $c.FullName $destDir }
if ($GuardarPartida) {
    $dest = Join-Path $guardadas $GuardarPartida
    if (Test-Path (Join-Path $dest 'SOLO-LECTURA.txt')) {
        "Aviso: '$GuardarPartida' es una partida base de solo lectura; no se sobrescribe"
        $GuardarPartida = ''
    }
}
if ($GuardarPartida) {
    if (Test-Path (Join-Path "$tmp\saves" '*')) {
        if (Test-Path $dest) {
            $ant = "$dest.anterior"
            if (Test-Path $ant) { Remove-Item $ant -Recurse -Force }
            Move-Item $dest $ant
        }
        New-Item -ItemType Directory -Force $dest | Out-Null
        Copy-Item "$tmp\saves\*" $dest -Recurse
        $n = @(Get-ChildItem $dest -Recurse -File).Count
        "Partida de prueba guardada: $dest ($n archivos)"
    } else { "Aviso: la prueba no dejó partidas que guardar" }
}
if (Test-Path "$tmp\saves\texture_dumps") {   # volcado de texturas (--ac6_texture_swaps_dump_enabled)
    Copy-Item "$tmp\saves\texture_dumps" "$destDir\texturas" -Recurse
}
Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue   # partidas temporales

"Prueba de {0:n0} s{1}: {2}" -f $t.Elapsed.TotalSeconds, $(if ($Ruta) { " (ruta $Ruta)" } else { '' }),
    $(if ($vivo) { "seguía corriendo; $cierre" } else { "terminó solo, código $($p.ExitCode)" })
if ($vivo) { "RAM {0:n0} MB · CPU {1:n2} núcleos de media" -f $ram, $cpu }
if ($crash) { "CRASH: " + ($crash.Name -join ', ') + ' (copiado a registros)' }
if (-not (Test-Path $destLog)) { return }
$l = Get-Content $destLog
"Registro: $destLog ($($l.Count) líneas)"
$l | Select-String 'AC6 autotest:' | Where-Object { $_.Line -notmatch 'mando botones' } |
    ForEach-Object { '  ' + ($_.Line -replace '^.*AC6 autotest: ', '') }
$auto = @($l | Select-String 'mando botones=0x0300')
if ($auto) { '  autopiloto (LB+RB) pulsado desde ' + ($auto[0].Line -replace '^.* t=', 't=') }
"  cambios de botones del guion: $(@($l | Select-String 'mando botones').Count)"

$perf = foreach ($m in ($l | Select-String 'AC6 perf: fps=([\d.]+) frames=(\d+) worst_ms=([\d.]+) flight=(\d) t=(\d+)s')) {
    [pscustomobject]@{ Fps = [double]$m.Matches[0].Groups[1].Value; Peor = [double]$m.Matches[0].Groups[3].Value
                       Vuelo = $m.Matches[0].Groups[4].Value -eq '1'; T = [int]$m.Matches[0].Groups[5].Value }
}
if ($perf) {
    foreach ($grupo in @(@{ N = 'fuera del vuelo'; V = $false }, @{ N = 'en vuelo'; V = $true })) {
        $s = @($perf | Where-Object { $_.Vuelo -eq $grupo.V })
        if ($s.Count) {
            $f = $s.Fps | Measure-Object -Average -Minimum -Maximum
            $w = ($s.Peor | Measure-Object -Maximum).Maximum
            "FPS {0}: media {1:n1}, mín {2:n1}, máx {3:n1}; peor cuadro {4:n1} ms ({5} muestras de 5 s)" -f `
                $grupo.N, $f.Average, $f.Minimum, $f.Maximum, $w, $s.Count
        }
    }
}

# Cifras de la página Rendimiento del menú F4 (las que ve el jugador): tabla y resumen.
$menuLineas = @(Get-ChildItem $destDir -Filter ac6recomp.log -ErrorAction SilentlyContinue | Select-String 'AC6 menú rendimiento: (.*)$')
if ($menuLineas.Count) {
    $filas = foreach ($m in $menuLineas) {
        $o = [ordered]@{ hora = ($m.Line -replace '^\[\S+ (\S+)\].*', '$1') }
        foreach ($kv in [regex]::Matches($m.Matches[0].Groups[1].Value, '(\w+)=([-0-9.]+)')) { $o[$kv.Groups[1].Value] = $kv.Groups[2].Value }
        [pscustomobject]$o
    }
    $filas | Export-Csv (Join-Path $destDir 'menu-rendimiento.csv') -NoTypeInformation -Encoding utf8
    $fps = $filas | ForEach-Object { [double]$_.fps } | Measure-Object -Average -Minimum
    $lento = $filas | ForEach-Object { [double]$_.lento1_ms } | Measure-Object -Average -Maximum
    $peor = ($filas | ForEach-Object { [double]$_.peor_ms } | Measure-Object -Maximum).Maximum
    $malas = @($filas | Where-Object { [double]$_.peor_ms -gt 25 }).Count
    "Menú Rendimiento ({0} muestras de 5 s): {1:n1} FPS de media (mín {2:n1}); 1 % más lento {3:n1} ms de media (máx {4:n1}); peor {5:n1} ms; {6} muestras con algún cuadro > 25 ms" -f `
        $filas.Count, $fps.Average, $fps.Minimum, $lento.Average, $lento.Maximum, $peor, $malas
}

# Registro de problemas de esta prueba
$rend = Join-Path $destDir 'rendimiento.csv'
if (Test-Path $rend) {
    $r = @(Import-Csv $rend)
    foreach ($grupo in @(@{ N = 'menús/cinemáticas'; V = '0' }, @{ N = 'vuelo'; V = '1' })) {
        $s = @($r | Where-Object { $_.vuelo -eq $grupo.V })
        if (-not $s.Count) { continue }
        $fps = $s | ForEach-Object { [double]$_.fps } | Measure-Object -Average -Minimum
        $p99 = ($s | ForEach-Object { [double]$_.p99_ms } | Measure-Object -Maximum).Maximum
        $peor = ($s | ForEach-Object { [double]$_.peor_ms } | Measure-Object -Maximum).Maximum
        $tir = ($s | ForEach-Object { [int]$_.tirones } | Measure-Object -Sum).Sum
        "Rendimiento en {0}: {1:n1} FPS de media (mín {2:n1}); 1 % más lento {3:n1} ms; peor {4:n1} ms; {5} tirones" -f `
            $grupo.N, $fps.Average, $fps.Minimum, $p99, $peor, $tir
        if ($grupo.V -eq '1') {
            # La ventana en la que empieza cada tramo de vuelo mezcla el final de una cinemática
            # (30 FPS por diseño): el vuelo estable se mide sin ellas.
            $e = @(for ($i = 1; $i -lt $r.Count; $i++) {
                if ($r[$i].vuelo -eq '1' -and $r[$i - 1].vuelo -eq '1') { $r[$i] }
            })
            if ($e.Count) {
                $p99e = $e | ForEach-Object { [double]$_.p99_ms } | Measure-Object -Average -Maximum
                $dobles = @($e | Where-Object { [double]$_.peor_ms -gt 25 }).Count
                "Vuelo estable (sin las ventanas que salen de una cinemática): 1 % más lento {0:n1} ms de media (máx {1:n1}); {2} de {3} ventanas de 5 s con algún cuadro > 25 ms" -f `
                    $p99e.Average, $p99e.Maximum, $dobles, $e.Count
            }
        }
    }
}
$resumen = Join-Path $destDir 'problemas-resumen.csv'
$hist = Join-Path $raiz 'registros\problemas.csv'
$version = (Get-FileHash $Exe).Hash.Substring(0, 12)
$filas = @()
if (Test-Path $resumen) {
    $prob = @(Import-Csv $resumen)
    "Avisos y errores distintos: $($prob.Count) (detalle en $resumen)"
    $prob | Select-Object -First 10 | ForEach-Object {
        '  {0,6}x [{1}] [{2}]{3} {4}' -f $_.veces, $_.nivel, $_.categoria,
            $(if ($_.primera_en_vuelo -eq '1') { ' [vuelo]' } else { '' }),
            $(if ($_.ejemplo.Length -gt 150) { $_.ejemplo.Substring(0, 150) + '…' } else { $_.ejemplo })
    }
    $filas += $prob | ForEach-Object {
        [pscustomobject]@{ fecha = $stamp; version = $version; ruta = $Ruta; escala = $Escala; tipo = $_.nivel
                           categoria = $_.categoria; veces = $_.veces; primera_s = $_.primera_s
                           en_vuelo = $_.primera_en_vuelo; mensaje = $_.mensaje; ejemplo = $_.ejemplo }
    }
}
if (Test-Path $rend) {
    $tirones = Join-Path $destDir 'tirones.csv'
    $nt = if (Test-Path $tirones) { @(Import-Csv $tirones).Count } else { 0 }
    if ($nt) {
        $filas += [pscustomobject]@{ fecha = $stamp; version = $version; ruta = $Ruta; escala = $Escala
            tipo = 'rendimiento'; categoria = 'tirones'; veces = $nt; primera_s = (Import-Csv $tirones)[0].t_s
            en_vuelo = (Import-Csv $tirones)[0].vuelo; mensaje = "cuadros de más de 50 ms"; ejemplo = '' }
    }
}
foreach ($c in $crash) {
    $filas += [pscustomobject]@{ fecha = $stamp; version = $version; ruta = $Ruta; escala = $Escala; tipo = 'crash'
        categoria = 'crash'; veces = 1; primera_s = ''; en_vuelo = ''; mensaje = ((Get-Content (Join-Path $destDir $c.Name) | Select-String '^Exception').Line)
        ejemplo = $c.Name }
}
if ($filas) { $filas | Export-Csv $hist -Append -NoTypeInformation -Encoding utf8 }
$err = $l | Select-String '\[(error|critical)\]' |
    Where-Object { $_ -notmatch 'DLC|XamUserGetSigninState|AC6 (fix|config|fixes|perf|autotest)' }
"Errores: $($err.Count)"
$err | Select-Object -Last 15 | ForEach-Object { '  ' + $_.Line }
