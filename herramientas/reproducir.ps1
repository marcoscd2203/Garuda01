<#
  Paso 4 (PENDIENTES.md): reproduce una captura del renderer propio (ac6_vk_capture) sin arrancar
  el juego y muestra el informe con la huella de cada superficie.
    herramientas\reproducir.ps1 pruebas\capturas\titulo.ac6vk
    herramientas\reproducir.ps1 pruebas\capturas\titulo.ac6vk -Vueltas 100   # para medir tiempos
    herramientas\reproducir.ps1 <captura> -Comparar <informe anterior>       # diferencias de huellas
  Usa pruebas\bin y su ac6recomp.toml (los deja probar.ps1). Ventana oculta, sin sonido y sin el
  modo de eficiencia.
#>
param(
    [Parameter(Mandatory)][string]$Captura,
    [int]$Vueltas = 1,
    [string]$Exe = '',
    [string]$Comparar = '',
    [string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'
$raiz = Split-Path $PSScriptRoot -Parent
if (-not $Exe) { $Exe = Join-Path $raiz 'Source\out\build\win-amd64-relwithdebinfo\Garuda.exe' }
$Captura = (Resolve-Path $Captura).Path
$bin = Join-Path $raiz 'pruebas\bin'
if (-not (Test-Path "$bin\ac6recomp.toml")) { throw 'Falta pruebas\bin\ac6recomp.toml: ejecuta probar.ps1 una vez' }
if (Get-Process Garuda -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$bin*" }) {
    throw 'Ya hay una prueba corriendo desde pruebas\bin'
}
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

Copy-Item -LiteralPath $Exe -Destination (Join-Path $bin 'Garuda.exe') -Force
$informe = "$Captura.informe.txt"
if (Test-Path $informe) { Remove-Item $informe -Force }
$argv = @('--hidden=true', "--ac6_vk_replay=$($Captura.Replace('\','/'))","--ac6_vk_replay_loops=$Vueltas") + $Extra
$t = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process (Join-Path $bin 'Garuda.exe') -ArgumentList $argv -WorkingDirectory $bin -WindowStyle Hidden -PassThru
try { DesactivarModoEficiencia $p } catch { if (-not $p.HasExited) { Stop-Process -Id $p.Id }; throw }
$p.WaitForExit()
Write-Host ("Reproducción terminada en {0:N1} s (código {1})" -f $t.Elapsed.TotalSeconds, $p.ExitCode)
if (-not (Test-Path $informe)) { throw "No se generó el informe; mira el registro de pruebas\bin" }
Get-Content $informe
if ($Comparar) {
    $huellas = { param($f) Get-Content $f | Where-Object { $_ -match '^[CZ] b\d' } | ForEach-Object {
        $c = $_ -split '\s+'; [pscustomobject]@{ Clave = ($c[0..5] -join ' '); Huella = $c[-1] } } }
    $a = & $huellas $Comparar; $b = & $huellas $informe
    $dif = Compare-Object $a $b -Property Clave, Huella
    if ($dif) { Write-Host 'Diferencias de huellas (<= anterior, => nueva):'; $dif | Format-Table -AutoSize }
    else { Write-Host 'Huellas idénticas a las del informe anterior.' }
}
exit $p.ExitCode
