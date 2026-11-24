// Accesos de E:\AC6 al motor Vulkan (build-accesos.ps1): "Garuda Vulkan.exe" abre el juego con el motor
// Vulkan y "Configurar Vulkan.exe" (/define:CONFIG) su configurador. Con --probar solo comprueba las rutas.
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Windows.Forms;

[assembly: AssemblyTitle("AC6Recomp Vulkan")]

static class Acceso
{
    [STAThread]
    static int Main(string[] args)
    {
#if CONFIG
        const string name = "Configurar AC6.exe", options = "";
#else
        const string name = "Garuda.exe", options = "--ac6_vk_renderer=todo --ac6_graphics_backend=d3d12";
#endif
        string here = AppDomain.CurrentDomain.BaseDirectory;
        string dir = null;
        foreach (string d in new[] { Path.Combine(here, @"AC6Recomp-vulkan\juego"), here })
            if (File.Exists(Path.Combine(d, name))) { dir = d; break; }
        if (args.Length > 0 && args[0] == "--probar") return dir != null ? 0 : 1;
        if (dir == null)
        {
            MessageBox.Show("No se encontró " + name + " en AC6Recomp-vulkan\\juego.", "AC6 Vulkan",
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
        try
        {
            Process.Start(new ProcessStartInfo(Path.Combine(dir, name), options)
                          { WorkingDirectory = dir, UseShellExecute = false });
            return 0;
        }
        catch (Exception e)
        {
            MessageBox.Show("No se pudo abrir " + name + ":\n\n" + e.Message, "AC6 Vulkan",
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
