# Captura lo que la ventana de un proceso tiene en pantalla (aunque esté fuera de ella).
param([int]$Id, [string]$Destino)
Add-Type -AssemblyName System.Drawing
if (-not ('AC6Test.Captura' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace AC6Test {
    public static class Captura {
        public delegate bool EnumProc(IntPtr hwnd, IntPtr lp);
        [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L, T, R, B; }
        [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
        [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out Rect r);
        [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
        [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
        public static IntPtr Buscar(uint id) {
            IntPtr r = IntPtr.Zero;
            EnumWindows((h, lp) => {
                uint o; GetWindowThreadProcessId(h, out o);
                var s = new System.Text.StringBuilder(64); GetClassName(h, s, 64);
                if (o == id && s.ToString() == "RexWindowClass") r = h;
                return true;
            }, IntPtr.Zero);
            return r;
        }
    }
}
'@
}
[void][AC6Test.Captura]::SetProcessDPIAware()  # con escalado de Windows, tamaño real de la ventana
$h = [AC6Test.Captura]::Buscar([uint32]$Id)
if ($h -eq [IntPtr]::Zero) { 'Captura: no hay ventana'; return }
$r = New-Object AC6Test.Captura+Rect
[void][AC6Test.Captura]::GetClientRect($h, [ref]$r)
$b = New-Object System.Drawing.Bitmap $r.R, $r.B
$g = [System.Drawing.Graphics]::FromImage($b)
$dc = $g.GetHdc()
$ok = [AC6Test.Captura]::PrintWindow($h, $dc, 3)
$g.ReleaseHdc($dc); $g.Dispose()
$b.Save($Destino); $b.Dispose()
"Captura de la ventana $($r.R)x$($r.B): $ok"
