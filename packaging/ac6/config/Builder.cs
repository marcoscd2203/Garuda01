// Compilador por PC de AC6Recomp (basado en el de AC5Recomp / Blaze).
//
// "Compilar para esta PC" (pestaña Compilación de Configurar AC6) compila Garuda.exe para el
// procesador de este equipo (-march=native) desde el código del port, en una carpeta de
// compilación propia, y lo instala junto al juego (el anterior se guarda como
// Garuda.anterior.exe mientras se instala y se borra al terminar). Una marca (ac6_build.stamp) guarda para qué procesador, herramientas y
// código se compiló, y la pestaña avisa cuando conviene recompilar.
//
// Código: Source del port, junto al juego (AC6Recomp-desarrollo\Source) o en source\ dentro de
// la carpeta del juego. Compila solo con las herramientas incluidas (herramientas-compilador: clang, CMake,
// Ninja, Python y DXC portátiles; las bibliotecas de C++ y del Windows SDK se bajan de Microsoft sin instalar
// nada): no necesita Visual Studio ni instalar programas. Python ya solo sirve para sacar el contenido
// del disco (texturas, traducción); la compilación del juego no lo usa (sin el backend Vulkan de Xenia). El código recompilado (generated\)
// se genera desde el default.xex del disco si aún no existe.
//
// AC6 Vulkan.exe lleva dentro todo el código (empaquetar.ps1): no usa ninguna carpeta Source. Lo
// extrae en «comp», compila y la borra al terminar.
//
// C# 5 / .NET Framework 4.x: lo compila build-config.ps1 junto con Config.cs.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

static class Builder
{
    // Subir cuando cambie la receta: cada PC recompila una vez.
    public const int RecipeVersion = 3;
    public const string BuildDirName = "garuda-pc";
    const string FlagsMsvc = "-march=native -mtune=native -w -gline-tables-only -gcodeview";
    public static string Flags { get { return UseMingw ? "-march=native -mtune=native -w" : FlagsMsvc; } }

    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    class MemStatus
    {
        public uint dwLength = 64, dwMemoryLoad;
        public ulong ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual;
    }
    [System.Runtime.InteropServices.DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx([System.Runtime.InteropServices.In, System.Runtime.InteropServices.Out] MemStatus m);

    public static double RamGB()
    {
        try { var m = new MemStatus(); if (GlobalMemoryStatusEx(m)) return m.ullTotalPhys / 1073741824.0; } catch { }
        return 8;
    }

    // Procesos de compilación a la vez: uno por hilo, sin pasar de lo que cabe en la memoria libre. Con llvm-mingw
    // (sin LTO) el archivo más pesado del código recompilado pide ~400 MB (medido el 02/12/2026): 640 MB por proceso
    // deja margen. Con el enlazador de Microsoft y LTO se mantienen 1,5 GB (clang se quedaba sin memoria).
    public static int Jobs()
    {
        int n = Environment.ProcessorCount + 2;
        try
        {
            var m = new MemStatus();
            ulong porProceso = UseMingw ? (640UL << 20) : (1536UL << 20);
            if (GlobalMemoryStatusEx(m)) n = Math.Min(n, (int)(m.ullAvailPhys / porProceso));
        }
        catch { }
        return Math.Max(2, n);
    }

    public static string Root, Src;

    public static void Init(string root)
    {
        Root = root.TrimEnd('\\');
        Src = null;
        if (Payload.Id != null)
        {
            Src = Path.Combine(Payload.Dir(Root), "Source");
            return;
        }
        foreach (string cand in new[] {
                     Path.Combine(Root, "source"),
                     Path.Combine(Path.GetDirectoryName(Root) ?? Root, "Source"),                      // AC6Recomp-vulkan\juego
                     Path.Combine(Path.GetDirectoryName(Root) ?? Root, "AC6Recomp-vulkan", "Source") })
            if (Directory.Exists(Path.Combine(cand, "src", "vk")) && File.Exists(Path.Combine(cand, "CMakeLists.txt"))
                && File.Exists(Path.Combine(cand, "ac6recomp_config.toml")))
            {
                Src = cand;
                break;
            }
    }

    public static bool SourceAvailable { get { return Src != null; } }
    public static string BuildDir { get { return Path.Combine(Src, "out", "build", BuildDirName); } }
    public static string GameExe { get { return Path.Combine(Root, "Garuda.exe"); } }
    public static string StampPath { get { return Path.Combine(Root, "ac6_build.stamp"); } }
    public static string LogsDir { get { return Path.Combine(Root, "registro-compilacion"); } }
    public static bool NeedsGenerate { get { return !File.Exists(Path.Combine(Src, "generated", "sources.cmake")); } }
    public static string Xex { get { return Path.Combine(Src, "assets", "default.xex"); } }

    // ------------------------------------------------------------ herramientas

    public class Tool
    {
        public string Name, WingetId, Path, Note;
        public bool Found { get { return Path != null; } }
    }

    static string Which(string exe)
    {
        foreach (string d in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(';'))
        {
            try
            {
                if (d.Length == 0) continue;
                string p = System.IO.Path.Combine(d.Trim('"'), exe);
                if (File.Exists(p)) return p;
            }
            catch { }
        }
        return null;
    }

    static string FirstExisting(params string[] paths)
    {
        foreach (string p in paths) if (p != null && File.Exists(p)) return p;
        return null;
    }

    public static string VsWhere
    {
        get
        {
            return FirstExisting(System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
                                                        @"Microsoft Visual Studio\Installer\vswhere.exe"));
        }
    }

    // Carpeta de Visual Studio con las herramientas de C++ (x64).
    public static string VsPath()
    {
        string vw = VsWhere;
        if (vw == null) return null;
        string o = RunCapture(vw, "-latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath", null);
        string p = (o ?? "").Trim().Split('\n').FirstOrDefault();
        p = p == null ? null : p.Trim();
        return !string.IsNullOrEmpty(p) && Directory.Exists(p) ? p : null;
    }

    // ------------------------------------------------------------ herramientas incluidas
    // Carpeta «herramientas-compilador» junto al programa o al juego (herramientas\preparar-herramientas.ps1):
    // clang, CMake, ninja y Python portátiles. Las bibliotecas de C++ y del Windows SDK de Microsoft van en
    // «microsoft» dentro de ella; si faltan, MsKit las baja de Microsoft (sin instalar Visual Studio).
    // El launcher compila siempre con ellas (sin Visual Studio); el PC de desarrollo usa herramientas\compilar.ps1.
    public static string KitDir
    {
        get
        {
            string app = Path.GetDirectoryName(Application.ExecutablePath);
            // Primero dentro de la carpeta del juego (donde las deja el instalador desde el 30/11/2026); junto al
            // launcher, las de instalaciones anteriores.
            foreach (string d in new[] { Path.Combine(Root, "herramientas-compilador"),
                                         Path.Combine(app, "juego", "herramientas-compilador"),
                                         Path.Combine(app, "herramientas-compilador"),
                                         Path.Combine(Path.GetDirectoryName(Root) ?? Root, "herramientas-compilador") })
                if ((File.Exists(Path.Combine(d, "llvm", "bin", "clang.exe")) || File.Exists(Path.Combine(d, "mingw", "bin", MingwCxx))) &&
                    File.Exists(Path.Combine(d, "cmake", "bin", "cmake.exe")))
                    return d;
            return null;
        }
    }
    public static string MsDir { get { return KitDir == null ? null : Path.Combine(KitDir, "microsoft"); } }

    // llvm-mingw (clang + libc++ + mingw-w64, todo libre) en «mingw» dentro del kit: con él se compila sin
    // las bibliotecas de Microsoft, así que no hace falta internet. Si está, se usa siempre.
    const string MingwCxx = "x86_64-w64-mingw32-clang++.exe";
    public static string MingwDir
    {
        get
        {
            string k = KitDir;
            if (k == null) return null;
            string d = Path.Combine(k, "mingw");
            return File.Exists(Path.Combine(d, "bin", MingwCxx)) &&
                   File.Exists(Path.Combine(d, @"x86_64-w64-mingw32\lib\libkernel32.a")) ? d : null;
        }
    }
    public static bool UseMingw { get { return MingwDir != null; } }
    public static bool MsReady
    {
        get
        {
            string m = MsDir;
            return m != null && File.Exists(Path.Combine(m, @"msvc\include\vector")) && File.Exists(Path.Combine(m, @"msvc\lib\x64\msvcrt.lib")) &&
                   File.Exists(Path.Combine(m, @"sdk\include\ucrt\stdio.h")) && File.Exists(Path.Combine(m, @"sdk\lib\um\x64\kernel32.lib")) &&
                   File.Exists(Path.Combine(m, @"sdk\lib\ucrt\x64\ucrt.lib")) && File.Exists(Path.Combine(m, @"sdk\include\shared\winapifamily.h")) &&
                   File.Exists(Path.Combine(m, @"sdk\include\um\windows.h"));
        }
    }
    public const string MsDownload = "descarga de Microsoft";

    // Siempre las herramientas incluidas (las menos dependencias posibles: nada que instalar, ni Visual Studio).
    // Sin la carpeta del kit no se puede compilar: viene en el setup y en el zip.
    public static bool UseKit { get { return KitDir != null; } }

    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode, SetLastError = true)]
    static extern bool CreateHardLink(string newName, string existing, IntPtr security);

    // clang++, llvm-lib y llvm-ranlib son clang y llvm-ar con otro nombre (eligen el modo por el nombre): el kit no los
    // lleva (150 MB) y aquí se crean como enlaces duros (copias si el disco no los admite).
    static bool aliasesDone;
    static void EnsureKitAliases(string k)
    {
        if (aliasesDone || k == null) return;
        aliasesDone = true;
        string bin = Path.Combine(k, @"llvm\bin");
        foreach (var par in new[] { new[] { "clang.exe", "clang++.exe" }, new[] { "llvm-ar.exe", "llvm-lib.exe" },
                                    new[] { "llvm-ar.exe", "llvm-ranlib.exe" } })
        {
            string from = Path.Combine(bin, par[0]), to = Path.Combine(bin, par[1]);
            if (File.Exists(to) || !File.Exists(from)) continue;
            try { if (!CreateHardLink(to, from, IntPtr.Zero)) File.Copy(from, to); }
            catch { }
        }
    }

    static List<Tool> KitTools()
    {
        string k = KitDir;
        EnsureKitAliases(k);
        var list = new List<Tool>();
        string mg = MingwDir;
        if (mg != null)
        {
            list.Add(new Tool { Name = L.T("Bibliotecas de C++ y de Windows libres (mingw-w64, incluidas)"),
                                Path = Path.Combine(mg, @"x86_64-w64-mingw32\lib\libkernel32.a") });
            list.Add(new Tool { Name = L.T("LLVM (clang, incluido)"), Path = Path.Combine(mg, "bin", MingwCxx) });
        }
        else
        {
        list.Add(new Tool { Name = L.T("Bibliotecas de C++ y Windows SDK de Microsoft"), WingetId = MsDownload,
                            Path = MsReady ? Path.Combine(MsDir, @"msvc\include\vector") : null,
                            Note = L.T("se bajan de Microsoft al compilar (unos 250 MB), sin instalar nada") });
        list.Add(new Tool { Name = L.T("LLVM (clang, incluido)"), Path = Path.Combine(k, @"llvm\bin\clang++.exe") });
        }
        list.Add(new Tool { Name = L.T("CMake (incluido)"), Path = Path.Combine(k, @"cmake\bin\cmake.exe") });
        list.Add(new Tool { Name = L.T("Ninja (incluido)"), Path = FirstExisting(Path.Combine(k, @"ninja\ninja.exe")) });
        list.Add(new Tool { Name = "Python 3 (incluido)", Path = FirstExisting(Path.Combine(k, @"python\python.exe")) });
        list.Add(new Tool { Name = L.T("Traductor de shaders (dxcompiler, incluido)"), WingetId = "KhronosGroup.VulkanSDK", Path = DxcPath() });
        return list;
    }

    public static List<Tool> Tools() { return UseKit ? KitTools() : NoKit(); }

    static List<Tool> NoKit()
    {
        return new List<Tool> { new Tool { Name = L.T("Herramientas para compilar (carpeta herramientas-compilador)"),
                                           Note = L.T("vienen en el setup y en el zip de Garuda01: reinstálalo o descomprímelo de nuevo") } };
    }

    // dxcompiler.dll con SPIR-V: la que ya está junto al juego o la del SDK de Vulkan.
    public static string DxcPath()
    {
        var c = new List<string> { Path.Combine(Root, "dxcompiler.dll") };
        if (KitDir != null) c.Add(Path.Combine(KitDir, @"dxc\dxcompiler.dll"));
        foreach (var target in new[] { EnvironmentVariableTarget.Process, EnvironmentVariableTarget.Machine })
        {
            string sdk = null;
            try { sdk = Environment.GetEnvironmentVariable("VULKAN_SDK", target); } catch { }
            if (!string.IsNullOrEmpty(sdk)) c.Add(Path.Combine(sdk, "Bin", "dxcompiler.dll"));
        }
        try
        {
            if (Directory.Exists(@"C:\VulkanSDK"))
                foreach (string d in Directory.GetDirectories(@"C:\VulkanSDK").OrderByDescending(x => x, StringComparer.OrdinalIgnoreCase))
                    c.Add(Path.Combine(d, "Bin", "dxcompiler.dll"));
        }
        catch { }
        return FirstExisting(c.ToArray());
    }

    // Ruta real de python.exe. El de WindowsApps puede ser el gestor de Python (vale) o el
    // acceso de la tienda, que no ejecuta nada: se pregunta al propio Python dónde está.
    static string pythonCache;
    static string PythonPath()
    {
        if (pythonCache != null && File.Exists(pythonCache)) return pythonCache;
        foreach (string cand in new[] { "python.exe", "py.exe" })
        {
            string exe = Which(cand);
            if (exe == null) continue;
            string o = RunCapture(exe, (cand == "py.exe" ? "-3 " : "") + "-c \"import sys;print(sys.executable)\"", null);
            string p = (o ?? "").Trim();
            if (p.Length > 0 && File.Exists(p)) return pythonCache = p;
        }
        return null;
    }

    public static List<Tool> MissingTools() { return Tools().Where(t => !t.Found).ToList(); }

    // ------------------------------------------------------------ huella

    public static SortedDictionary<string, string> Fingerprint()
    {
        var fp = new SortedDictionary<string, string>();
        fp["recipe"] = RecipeVersion.ToString();
        fp["cpu"] = CpuId();
        fp["gpu"] = GpuId();
        fp["toolchain"] = ToolchainId();
        fp["source"] = SourceHash();
        return fp;
    }

    public static string CpuId()
    {
        try
        {
            using (var k = Registry.LocalMachine.OpenSubKey(@"HARDWARE\DESCRIPTION\System\CentralProcessor\0"))
                if (k != null)
                    return string.Format("{0} | {1} | {2} hilos", ((k.GetValue("ProcessorNameString") ?? "") + "").Trim(),
                                         k.GetValue("Identifier"), Environment.ProcessorCount);
        }
        catch { }
        return "desconocido | " + Environment.ProcessorCount;
    }

    // Tarjeta gráfica principal: nombre, memoria y versión del controlador (registro de Windows).
    public static string GpuId()
    {
        string best = null;
        long bestMem = -1;
        try
        {
            using (var cls = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                if (cls != null)
                    foreach (string n in cls.GetSubKeyNames())
                    {
                        if (n.Length != 4) continue;
                        try
                        {
                            using (var k = cls.OpenSubKey(n))
                            {
                                if (k == null) continue;
                                string name = (k.GetValue("DriverDesc") ?? "") + "";
                                if (name.Length == 0 || name.IndexOf("Basic", StringComparison.OrdinalIgnoreCase) >= 0) continue;
                                long mem = 0;
                                object m = k.GetValue("HardwareInformation.qwMemorySize") ?? k.GetValue("HardwareInformation.MemorySize");
                                if (m is long) mem = (long)m;
                                else if (m is int) mem = (uint)(int)m;
                                else if (m is byte[] && ((byte[])m).Length >= 4) mem = BitConverter.ToUInt32((byte[])m, 0);
                                if (mem > bestMem)
                                {
                                    bestMem = mem;
                                    best = string.Format("{0} | {1} MB | {2}", name.Trim(), mem / 1048576, k.GetValue("DriverVersion"));
                                }
                            }
                        }
                        catch { }
                    }
        }
        catch { }
        return best ?? "desconocida";
    }

    // Memoria de vídeo de la tarjeta principal en MB (0 si no se sabe).
    public static int GpuMemoryMB()
    {
        var parts = GpuId().Split('|');
        int mb;
        return parts.Length > 1 && int.TryParse(parts[1].Replace("MB", "").Trim(), out mb) ? mb : 0;
    }

    static string ToolchainId()
    {
        var clang = Tools()[1];
        if (!clang.Found) return L.T("falta clang");
        string v = RunCapture(clang.Path, "--version", null) ?? "";
        return v.Split('\n')[0].Trim();
    }

    // Todo lo que entra en Garuda.exe: ruta, tamaño y fecha de los archivos del port.
    static string SourceHash()
    {
        if (Payload.Id != null) return "incluido " + Payload.Id;
        var files = new List<string>();
        foreach (string f in new[] { "CMakeLists.txt", "CMakePresets.json", "ac6recomp_config.toml",
                                     Path.Combine("generated", "sources.cmake") })
            if (File.Exists(Path.Combine(Src, f))) files.Add(Path.Combine(Src, f));
        foreach (string d in new[] { "src", Path.Combine("thirdparty", "rexglue-sdk", "src"),
                                     Path.Combine("thirdparty", "plume"), Path.Combine("thirdparty", "xenosrecomp"),
                                     Path.Combine("thirdparty", "rexglue-sdk", "include") })
        {
            string full = Path.Combine(Src, d);
            if (Directory.Exists(full)) files.AddRange(Directory.GetFiles(full, "*", SearchOption.AllDirectories));
        }
        files.Sort(StringComparer.OrdinalIgnoreCase);
        using (var sha = SHA1.Create())
        {
            var sb = new StringBuilder();
            foreach (string f in files)
            {
                var fi = new FileInfo(f);
                sb.Append(f.Substring(Src.Length)).Append('|').Append(fi.Length).Append('|')
                  .Append(fi.LastWriteTimeUtc.Ticks).Append('\n');
            }
            byte[] h = sha.ComputeHash(Encoding.UTF8.GetBytes(sb.ToString()));
            return files.Count + " archivos " + BitConverter.ToString(h).Replace("-", "").ToLowerInvariant();
        }
    }

    public static Dictionary<string, string> ReadStamp()
    {
        var d = new Dictionary<string, string>();
        try
        {
            foreach (string line in File.ReadAllLines(StampPath))
            {
                int i = line.IndexOf('=');
                if (i > 0 && !line.StartsWith("#")) d[line.Substring(0, i)] = line.Substring(i + 1);
            }
        }
        catch { }
        return d;
    }

    public static void WriteStamp()
    {
        var sb = new StringBuilder();
        sb.AppendLine("# AC6Recomp: para qué se compiló Garuda.exe (Configurar AC6 > Compilación).");
        foreach (var kv in Fingerprint()) sb.Append(kv.Key).Append('=').AppendLine(kv.Value);
        sb.Append("built=").AppendLine(DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss"));
        File.WriteAllText(StampPath, sb.ToString(), new UTF8Encoding(false));
    }

    // null si Garuda.exe ya está compilado en esta PC para este procesador, herramientas y código.
    // La traducción propia (traduccion\es-419) solo la usa «Español (neutro)»: user_language = 5 sin
    // texto europeo del disco. Con inglés, japonés o los idiomas del disco no se genera.
    public static bool WantsSpanish()
    {
        try
        {
            var t = new Toml(Launcher.TomlPath(Root));
            return t.GetInt("user_language", 1) == 5 && t.GetString("ac6_disc_text_language", "").Length == 0;
        }
        catch { return false; }
    }

    // ------------------------------------------------------------ contenido desde la ISO
    public static string ContentStampPath { get { return Path.Combine(Root, "ac6_contenido.stamp"); } }

    public static void WriteContentStamp()
    {
        try
        {
            File.WriteAllText(ContentStampPath, "# AC6Recomp: contenido sacado de tu disco (texturas HD" +
                              (WantsSpanish() ? L.T(" y traducción") : "") + ").\nhecho=" + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") +
                              "\ncodigo=" + (Payload.Id ?? "local") + "\n", new UTF8Encoding(false));
        }
        catch { }
    }

    // Lo que falta del contenido que se saca de la ISO (vacío si está todo): texturas HD de los menús y, con
    // «Español (neutro)», la traducción. Lo que ya existe no se vuelve a generar (cada paso de generar.py se salta).
    // Con un launcher nuevo, la recompilación que propone repasa también el contenido.
    public static List<string> MissingContent()
    {
        var falta = new List<string>();
        string rem = Path.Combine(Root, "remaster");
        bool texturas = Directory.Exists(rem) && Directory.EnumerateFiles(rem, "*.dds", SearchOption.AllDirectories).Any();
        if (!texturas) falta.Add(L.T("texturas HD de los menús (Real-ESRGAN)"));
        if (SpanishMissing()) falta.Add(L.T("traducción al español neutro"));
        return falta;
    }

    // Entorno para Python sin compilar: con el kit, su Python sin los módulos del usuario.
    public static Dictionary<string, string> ContentEnvironment()
    {
        if (!UseKit) return null;
        var env = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        env["PYTHONNOUSERSITE"] = "1";
        env["PYTHONHOME"] = null;
        env["PYTHONPATH"] = null;
        string sys = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
        env["PATH"] = Path.Combine(KitDir, "python") + ";" + Path.Combine(sys, "System32") + ";" + sys;
        return env;
    }

    public static bool SpanishMissing()
    {
        return WantsSpanish() && !File.Exists(Path.Combine(Root, "traduccion", "es-419", "ac6_es419.pak"));
    }

    public static string RebuildReason()
    {
        if (!SourceAvailable) return null;
        if (SpanishMissing()) return L.T("Elegiste «Español (neutro)» y falta su traducción: compila para crearla.");
        var old = ReadStamp();
        if (old.Count == 0) return L.T("Garuda.exe es la versión genérica: compilarlo para este procesador puede darle algo más de rendimiento.");
        var now = Fingerprint();
        string v;
        if (!old.TryGetValue("cpu", out v) || v != now["cpu"]) return L.T("Cambió el procesador desde la última compilación.");
        if (!old.TryGetValue("gpu", out v) || v.Split('|')[0] != now["gpu"].Split('|')[0]) return L.T("Cambió la tarjeta gráfica desde la última compilación.");
        if (!old.TryGetValue("recipe", out v) || v != now["recipe"]) return L.T("Hay una receta de compilación nueva.");
        if (!old.TryGetValue("toolchain", out v) || v != now["toolchain"]) return L.T("Cambió la versión de clang.");
        if (!old.TryGetValue("source", out v) || v != now["source"]) return L.T("El código del port cambió desde la última compilación.");
        return null;
    }

    // ------------------------------------------------------------ procesos

    public static string RunCapture(string exe, string args, Dictionary<string, string> env)
    {
        try
        {
            var psi = new ProcessStartInfo(exe, args) {
                UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8 };
            if (env != null) foreach (var kv in env) psi.EnvironmentVariables[kv.Key] = kv.Value;
            using (var p = Process.Start(psi))
            {
                string o = p.StandardOutput.ReadToEnd();
                p.WaitForExit(60000);
                return o;
            }
        }
        catch { return null; }
    }

    // Entorno de vcvars64.bat (rutas del compilador, del SDK de Windows y del enlazador).
    public static Dictionary<string, string> VsEnvironment()
    {
        if (UseKit) return KitEnvironment();
        var vc = Tools()[0];
        if (!vc.Found) return null;
        // vcvars64.bat llama a vswhere: su carpeta en el PATH.
        var pre = new Dictionary<string, string>();
        if (VsWhere != null)
            pre["PATH"] = Path.GetDirectoryName(VsWhere) + ";" + Environment.GetEnvironmentVariable("PATH");
        string o = RunCapture("cmd.exe", "/s /c \"\"" + vc.Path + "\" >nul && set\"", pre);
        if (o == null) return null;
        var env = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (string line in o.Split('\n'))
        {
            int i = line.IndexOf('=');
            if (i > 0) env[line.Substring(0, i)] = line.Substring(i + 1).TrimEnd('\r');
        }
        // clang, cmake, ninja y python delante en el PATH
        var extra = new List<string>();
        foreach (var t in Tools().Skip(1).Take(4)) if (t.Found) extra.Add(Path.GetDirectoryName(t.Path));
        string path;
        env.TryGetValue("PATH", out path);
        env["PATH"] = string.Join(";", extra.Distinct()) + ";" + (path ?? "");
        return env;
    }

    // Entorno con las herramientas incluidas: INCLUDE/LIB a las bibliotecas de Microsoft, sin Visual Studio.
    // Un valor null quita la variable.
    static Dictionary<string, string> KitEnvironment()
    {
        if (UseMingw) return MingwEnvironment();
        if (!MsReady) return null;
        string k = KitDir, m = MsDir;
        var env = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (string v in new[] { "VCINSTALLDIR", "VCToolsInstallDir", "VSINSTALLDIR", "WindowsSdkDir", "WindowsSDKVersion",
                                     "UniversalCRTSdkDir", "UCRTVersion", "LIBPATH", "EXTERNAL_INCLUDE", "PYTHONHOME", "PYTHONPATH", "VULKAN_SDK" })
            env[v] = null;
        env["INCLUDE"] = string.Join(";", new[] { @"msvc\include", @"sdk\include\ucrt", @"sdk\include\um", @"sdk\include\shared",
                                                  @"sdk\include\winrt" }.Select(s => Path.Combine(m, s)).ToArray());
        env["LIB"] = string.Join(";", new[] { @"msvc\lib\x64", @"sdk\lib\ucrt\x64", @"sdk\lib\um\x64" }.Select(s => Path.Combine(m, s)).ToArray());
        env["PYTHONNOUSERSITE"] = "1";
        string sys = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
        env["PATH"] = string.Join(";", new[] { Path.Combine(k, @"llvm\bin"), Path.Combine(k, "python"), Path.Combine(k, @"cmake\bin"),
                                               Path.Combine(k, "ninja"), Path.Combine(sys, "System32"), sys,
                                               Path.Combine(sys, @"System32\WindowsPowerShell\v1.0") });
        return env;
    }

    // Entorno con llvm-mingw: sin INCLUDE/LIB (clang de mingw ya sabe dónde están sus cabeceras y bibliotecas).
    static Dictionary<string, string> MingwEnvironment()
    {
        string k = KitDir, mg = MingwDir;
        var env = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (string v in new[] { "VCINSTALLDIR", "VCToolsInstallDir", "VSINSTALLDIR", "WindowsSdkDir", "WindowsSDKVersion",
                                     "UniversalCRTSdkDir", "UCRTVersion", "LIBPATH", "EXTERNAL_INCLUDE", "PYTHONHOME", "PYTHONPATH",
                                     "VULKAN_SDK", "INCLUDE", "LIB", "LIBRARY_PATH", "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH" })
            env[v] = null;
        env["PYTHONNOUSERSITE"] = "1";
        string sys = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
        env["PATH"] = string.Join(";", new[] { Path.Combine(mg, "bin"), Path.Combine(k, "python"), Path.Combine(k, @"cmake\bin"),
                                               Path.Combine(k, "ninja"), Path.Combine(sys, "System32"), sys,
                                               Path.Combine(sys, @"System32\WindowsPowerShell\v1.0") });
        return env;
    }

    // Opciones de CMake para las herramientas incluidas (vacío con las instaladas).
    public static string KitCMakeArgs()
    {
        if (!UseKit) return "";
        if (UseMingw)
        {
            string mb = Path.Combine(MingwDir, "bin").Replace('\\', '/');
            string mpy = Path.Combine(KitDir, @"python\python.exe").Replace('\\', '/');
            // Sin información de depuración (con mingw serían ~190 MB de DWARF en el exe).
            return " -DCMAKE_AR=\"" + mb + "/llvm-ar.exe\" -DCMAKE_RANLIB=\"" + mb + "/llvm-ranlib.exe\"" +
                   " -DCMAKE_RC_COMPILER=\"" + mb + "/x86_64-w64-mingw32-windres.exe\"" +
                   " \"-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O2 -DNDEBUG\" \"-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O2 -DNDEBUG\"" +
                   " -DPython3_EXECUTABLE=\"" + mpy + "\"";
        }
        string b = Path.Combine(KitDir, @"llvm\bin").Replace('\\', '/');
        string py = Path.Combine(KitDir, @"python\python.exe").Replace('\\', '/');
        return " -DCMAKE_AR=\"" + b + "/llvm-ar.exe\" -DCMAKE_RC_COMPILER=\"" + b + "/llvm-rc.exe\"" +
               " -DCMAKE_LINKER=\"" + b + "/lld-link.exe\" -DCMAKE_MT=\"" + b + "/llvm-mt.exe\"" +
               " -DPython3_EXECUTABLE=\"" + py + "\"";
    }

    // Versión de MSVC de las bibliotecas incluidas para clang (sin Visual Studio no la puede averiguar).
    public static string KitFlags()
    {
        if (!UseKit || UseMingw) return "";
        try
        {
            string inc = Path.Combine(MsDir, "versiones.txt");
            foreach (string l in File.ReadAllLines(inc))
            {
                var mm = Regex.Match(l, @"^msvc=14\.(\d+)\.");
                if (mm.Success) return " -fms-compatibility-version=19." + mm.Groups[1].Value;
            }
        }
        catch { }
        return "";
    }
}

// ======================================================================== código incluido

// Zip con el código, las herramientas y los SDK dentro del propio launcher (recurso «AC6.Fuente»).
static class Payload
{
    const string Marca = ".ac6-comp";   // carpeta creada por el launcher: solo esa se borra
    static bool leido;
    static string id;

    public static string Id
    {
        get
        {
            if (leido) return id;
            leido = true;
            using (var s = typeof(Payload).Assembly.GetManifestResourceStream("AC6.Fuente.id"))
                if (s != null) using (var r = new StreamReader(s)) id = r.ReadToEnd().Trim();
            return id;
        }
    }

    // Rutas cortas: las del código pasan de 130 caracteres y Windows corta en 260.
    public static string Dir(string root)
    {
        string d = Path.Combine(root, "comp");
        return d.Length <= 70 ? d : Path.Combine(Path.GetTempPath(), "ac6comp");
    }

    static bool Enlace(string p) { return (File.GetAttributes(p) & FileAttributes.ReparsePoint) != 0; }

    // La carpeta se conserva entre compilaciones (con la compilación y el código generado dentro), así que la
    // siguiente solo recompila lo que cambió. Cada archivo lleva la fecha que tiene en el paquete y solo se
    // reescribe si cambia: con un launcher nuevo, ninja ve como nuevos únicamente los archivos distintos.
    const string Lista = ".ac6-comp-archivos";
    public static void Extract(string root, Action<double> progress, Func<bool> cancel)
    {
        string dir = Dir(root), marca = Path.Combine(dir, Marca), lista = Path.Combine(dir, Lista);
        if (Directory.Exists(dir))
        {
            if (File.Exists(marca) && File.ReadAllText(marca).Trim() == Id) return;
            if (!File.Exists(marca) && Directory.EnumerateFileSystemEntries(dir).Any())
                throw new Exception(L.T("La carpeta ") + dir + L.T(" ya existe y no es del compilador: cámbiale el nombre."));
            if (Enlace(dir)) throw new Exception(L.T("La carpeta ") + dir + L.T(" es un enlace: no se usa."));
        }
        Directory.CreateDirectory(dir);
        File.WriteAllText(marca, "extrayendo");
        var antes = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        try { if (File.Exists(lista)) antes.UnionWith(File.ReadAllLines(lista)); } catch { }
        var ahora = new List<string>();
        string top = Path.GetFullPath(dir).TrimEnd('\\') + "\\";
        Func<Stream> abrir = () => typeof(Payload).Assembly.GetManifestResourceStream("AC6.Fuente");
        using (var s = abrir())
        using (var z = new ZipArchive(s, ZipArchiveMode.Read))
            foreach (var e in z.Entries)
            {
                if (e.FullName.EndsWith("/")) continue;
                string f = Path.GetFullPath(Path.Combine(dir, e.FullName.Replace('/', '\\')));
                if (!f.StartsWith(top, StringComparison.OrdinalIgnoreCase)) throw new Exception(L.T("Ruta no válida en el paquete: ") + e.FullName);
                ahora.Add(e.FullName);
            }
        // Unos 10 000 archivos: en paralelo (ParallelUnzip, Unzip.cs).
        ParallelUnzip.Run(abrir, e =>
        {
            string f = Path.GetFullPath(Path.Combine(dir, e.FullName.Replace('/', '\\')));
            var fi = new FileInfo(f);
            return fi.Exists && fi.Length == e.Length && fi.LastWriteTimeUtc == e.LastWriteTime.UtcDateTime ? null : f;
        }, (e, f) => File.SetLastWriteTimeUtc(f, e.LastWriteTime.UtcDateTime),
        (n, t) => progress((double)n / t), cancel);
        // Lo que traía el paquete anterior y este ya no (un archivo borrado del port).
        antes.ExceptWith(ahora);
        foreach (string viejo in antes)
            try
            {
                string f = Path.GetFullPath(Path.Combine(dir, viejo.Replace('/', '\\')));
                if (f.StartsWith(top, StringComparison.OrdinalIgnoreCase) && File.Exists(f)) File.Delete(f);
            }
            catch { }
        File.WriteAllLines(lista, ahora);
        File.WriteAllText(marca, Id);
    }

    // Tamaño de la carpeta de compilación conservada (0 si no hay).
    public static long CacheBytes(string root)
    {
        try
        {
            string dir = Dir(root);
            if (!Directory.Exists(dir) || !File.Exists(Path.Combine(dir, Marca))) return 0;
            return new DirectoryInfo(dir).EnumerateFiles("*", SearchOption.AllDirectories).Sum(f => f.Length);
        }
        catch { return 0; }
    }

    public static void Clean(string root)
    {
        string dir = Dir(root);
        if (!Directory.Exists(dir) || Enlace(dir) || !File.Exists(Path.Combine(dir, Marca))) return;
        foreach (string d in Directory.GetDirectories(dir, "*", SearchOption.AllDirectories))
            if (Enlace(d)) throw new Exception(L.T("Hay un enlace en ") + d + L.T(": no se borra."));
        Directory.Delete(dir, true);
    }
}

// ======================================================================== trabajo

class BuildJob
{
    public Action<double, string> Progress;   // fracción 0..1, fase
    public Action<string> Line;
    public volatile bool Cancel;
    public bool OnlyContent;   // solo el contenido desde la ISO (primera vez con el exe ya instalado)
    double contentBase = 0.01, contentSpan = 0.01;   // parte de la barra que ocupa cada paso del contenido
    public string LogPath;
    StreamWriter log;
    readonly List<Process> running = new List<Process>();
    readonly object procLock = new object();
    Dictionary<string, string> env;

    void Log(string s)
    {
        var l = log;
        if (l != null) lock (l) { try { l.WriteLine(s); } catch (ObjectDisposedException) { } }
        if (Line != null) Line(s);
    }

    public void Abort()
    {
        Cancel = true;
        KillRunning();
    }

    void KillRunning()
    {
        lock (procLock)
        {
            foreach (var p in running)
                try { Process.Start(new ProcessStartInfo("taskkill", "/T /F /PID " + p.Id) { CreateNoWindow = true, UseShellExecute = false }); }
                catch { }
        }
    }

    // Ejecuta un proceso con el entorno de compilación; onLine recibe cada línea.
    int Exec(string exe, string args, Action<string> onLine)
    {
        if (Cancel) throw new OperationCanceledException();
        Log("> " + exe + " " + args);
        var reloj = Stopwatch.StartNew();
        var psi = new ProcessStartInfo(exe, args) {
            UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Builder.Src,
            RedirectStandardOutput = true, RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8 };
        if (env != null)
            foreach (var kv in env)
            {
                if (kv.Value == null) psi.EnvironmentVariables.Remove(kv.Key);
                else psi.EnvironmentVariables[kv.Key] = kv.Value;
            }
        using (var p = new Process { StartInfo = psi })
        {
            int abiertas = 2;
            DataReceivedEventHandler h = (o, e) =>
            {
                if (e.Data == null) { Interlocked.Decrement(ref abiertas); return; }
                Log(e.Data);
                if (onLine != null) onLine(e.Data);
            };
            p.OutputDataReceived += h;
            p.ErrorDataReceived += h;
            lock (procLock) { p.Start(); running.Add(p); }
            p.BeginOutputReadLine();
            p.BeginErrorReadLine();
            // WaitForExit() sin plazo espera además a que se cierre la salida, y un proceso auxiliar
            // que la herede puede dejarla abierta: la ventana no avanzaría nunca.
            while (!p.WaitForExit(500)) { }
            for (int i = 0; i < 50 && Thread.VolatileRead(ref abiertas) > 0; i++) Thread.Sleep(100);
            lock (procLock) running.Remove(p);
            Log("  (" + Path.GetFileName(exe) + ": " + reloj.Elapsed.TotalSeconds.ToString("0.0") + " s, código " + p.ExitCode + ")");
            if (Cancel) throw new OperationCanceledException();
            return p.ExitCode;
        }
    }

    void Must(int code, string what)
    {
        if (code != 0) throw new Exception(what + L.T(" terminó con el código ") + code + L.T(". Detalles en ") + LogPath);
    }

    string Q(string p) { return "\"" + p + "\""; }
    string Fwd(string p) { return p.Replace('\\', '/'); }

    public void Run()
    {
        Directory.CreateDirectory(Builder.LogsDir);
        LogPath = Path.Combine(Builder.LogsDir, "compilacion-" + DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".log");
        log = new StreamWriter(LogPath, false, new UTF8Encoding(false)) { AutoFlush = true };
        try
        {
            Log(L.T("AC6Recomp: compilación para esta PC, ") + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss"));
            Log(L.T("Código: ") + Builder.Src);
            foreach (var kv in Builder.Fingerprint()) Log("  " + kv.Key + ": " + kv.Value);

            if (Payload.Id != null)
            {
                Report(0.001, L.T("Extrayendo el código incluido"));
                Payload.Extract(Builder.Root, f => Report(0.009 * f, L.T("Extrayendo el código incluido")), () => Cancel);
                // Lo que ya se instaló dice con qué textos se hizo la traducción.
                string m = Path.Combine(Builder.Root, "traduccion", "es-419", "ac6_es419.fuentes");
                string md = Path.Combine(Path.GetDirectoryName(Builder.Src), "traduccion", "es-419");
                if (File.Exists(m)) { Directory.CreateDirectory(md); CopyIfNew(m, Path.Combine(md, "ac6_es419.fuentes")); }
            }
            if (OnlyContent)
            {
                // Primera vez con Garuda.exe ya instalado: solo el contenido desde la ISO (sin compilar ni bajar nada).
                env = Builder.ContentEnvironment();
                var py = Builder.Tools()[4];
                if (!py.Found) throw new Exception(L.T("Falta Python 3 para sacar el contenido del disco."));
                contentBase = 0.02; contentSpan = 0.18;
                GenerateContent(py.Path);
                Report(0.95, L.T("Instalando el contenido"));
                InstallContent();
                Report(0.97, L.T("Precargando shaders y pipelines"));
                Precache();
                TidyPayload();
                Builder.WriteContentStamp();
                succeeded = true;
                Report(1, L.T("Listo"));
                return;
            }
            Report(0.01, L.T("Preparando el entorno de compilación"));
            if (Builder.UseKit)
            {
                Log(L.T("Herramientas incluidas: ") + Builder.KitDir);
                if (Builder.UseMingw)
                    Log(L.T("Compilador libre llvm-mingw: no hace falta descargar nada."));
                else if (!Builder.MsReady)
                {
                    msDownloaded = true;
                    MsKit.Download(Builder.MsDir, Log, (f, s) => Report(0.01 + 0.009 * f, s), () => Cancel);
                }
            }
            env = Builder.VsEnvironment();
            if (env == null) throw new Exception(Builder.UseKit ? L.T("Faltan las bibliotecas de Microsoft en ") + Builder.MsDir + "."
                                                                : L.T("No se pudo cargar el entorno de Visual Studio (vcvars64.bat)."));
            var tools = Builder.Tools();
            string cmake = tools[2].Path, ninja = tools[3].Path;
            string clang = Path.Combine(Path.GetDirectoryName(tools[1].Path),
                                        Builder.UseMingw ? "x86_64-w64-mingw32-clang.exe" : "clang.exe");
            string clangxx = tools[1].Path;
            string sdk = Path.Combine(Builder.Src, "thirdparty", "rexglue-sdk");
            string dir = Builder.BuildDir;
            string cfg = "-S " + Q(Builder.Src) + " -B " + Q(dir) + " -G Ninja" +
                         " -DCMAKE_BUILD_TYPE=RelWithDebInfo" +
                         " -DCMAKE_MAKE_PROGRAM=" + Q(Fwd(ninja)) +
                         " -DCMAKE_C_COMPILER=" + Q(Fwd(clang)) + " -DCMAKE_CXX_COMPILER=" + Q(Fwd(clangxx)) +
                         " \"-DCMAKE_C_FLAGS=" + Builder.Flags + Builder.KitFlags() + "\" \"-DCMAKE_CXX_FLAGS=" + Builder.Flags + Builder.KitFlags() + "\"" +
                         " -DPYTHON_EXECUTABLE=" + Q(Fwd(tools[4].Path)) + " -DREXSDK_DIR=" + Q(Fwd(sdk)) + Builder.KitCMakeArgs()
                         + " -DREXGLUE_USE_VULKAN=ON"
                         // Solo tablas de líneas en el pdb (sirven para los informes de fallo). Sin caché de ThinLTO:
                         // la carpeta de compilación se borra al terminar (no la aprovecharía) y su ruta en las
                         // opciones del enlazador se partía si la carpeta del juego tiene espacios.
                         + " -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT="
                         ;
            // ~190 comprobaciones de CMake (sobre todo de SDL3) ya resueltas para el llvm-mingw incluido: la
            // configuración baja de 70-100 s a ~10 s. Solo si la semilla es de esta misma versión de clang.
            string semilla = Path.Combine(Builder.Src, "cmake", "ac6-semilla-llvm-mingw.cmake");
            if (Builder.UseMingw && File.Exists(semilla))
            {
                string version = null;
                Exec(clang, "--version", l => { if (version == null) version = l.Trim(); });
                string primera = File.ReadLines(semilla).FirstOrDefault() ?? "";
                if (version != null && primera == "# clang: " + version) cfg = "-C " + Q(Fwd(semilla)) + " " + cfg;
                else Log(L.T("La semilla de CMake es de otra versión de clang: se hacen todas las comprobaciones."));
            }

            // Contenido del juego que el repositorio no lleva (xex, datos del disco, texturas HD, traducción y shaders):
            // se genera desde la ISO la primera vez. Antes de compilar solo hace falta el xex; el resto (la
            // remasterización va en la GPU) se hace a la vez que la compilación, que usa la CPU.
            GenerateContent(tools[4].Path, true);
            string python = tools[4].Path;
            contenido = System.Threading.Tasks.Task.Run(() => GenerateContent(python, false, true));

            if (Builder.NeedsGenerate)
            {
                // Copia del xex del disco que deja herramientas\xiso.py en AC6Recomp-desarrollo\disco.
                string copy = Path.Combine(Path.GetDirectoryName(Builder.Src), "disco", "default.xex");
                string suelto = Path.Combine(Builder.Root, "assets", "default.xex");
                if (!File.Exists(copy) && File.Exists(suelto)) copy = suelto;
                if (!File.Exists(Builder.Xex) && File.Exists(copy))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(Builder.Xex));
                    File.Copy(copy, Builder.Xex);
                }
                if (!File.Exists(Builder.Xex))
                    throw new Exception(L.T("Falta el código del juego (Source\\generated) y no está ") + Builder.Xex +
                                        L.T(" para generarlo. Sácalo del disco con herramientas\\xiso.py."));
                Report(0.02, L.T("Configurando"));
                Must(Exec(cmake, cfg, null), L.T("La configuración"));
                Report(0.04, L.T("Generando el código del juego desde tu disco"));
                Must(Exec(cmake, "--build " + Q(dir) + " --target ac6recomp_codegen", null), L.T("La generación del código"));
            }
            Report(0.08, L.T("Configurando para este procesador"));
            Must(Exec(cmake, cfg, null), L.T("La configuración"));

            Report(0.10, L.T("Compilando el juego"));
            var rx = new Regex(@"^\[(\d+)/(\d+)\]");
            int jobs = Builder.Jobs();
            Log(L.T("Compilando con ") + jobs + L.T(" procesos a la vez."));
            // Solo el juego: sin rexglue.exe (la herramienta que genera el código, ya usada arriba si hacía falta) ni
            // las pruebas de SDL3 (58 pasos, ~10 % del tiempo).
            Must(Exec(cmake, "--build " + Q(dir) + " --target ac6recomp -j " + jobs, line =>
            {
                var m = rx.Match(line);
                if (m.Success)
                {
                    double n = double.Parse(m.Groups[1].Value), t = double.Parse(m.Groups[2].Value);
                    if (t > 0) Report(0.10 + 0.85 * n / t, L.T("Compilando el juego (") + m.Groups[1].Value + " de " + m.Groups[2].Value + ")");
                }
            }), L.T("La compilación"));

            EsperarContenido();
            Report(0.96, L.T("Instalando"));
            string built = Directory.GetFiles(dir, "Garuda.exe", SearchOption.AllDirectories).FirstOrDefault();
            if (built == null) throw new Exception(L.T("La compilación no dejó Garuda.exe en ") + dir);
            if (Process.GetProcessesByName("Garuda").Any(p => { try { return string.Equals(p.MainModule.FileName, Builder.GameExe, StringComparison.OrdinalIgnoreCase); } catch { return false; } }))
                throw new Exception(L.T("El juego está abierto: ciérralo y vuelve a compilar."));
            if (File.Exists(Builder.GameExe))
                File.Copy(Builder.GameExe, Path.Combine(Builder.Root, "Garuda.anterior.exe"), true);
            File.Copy(built, Builder.GameExe, true);
            // Sin pdb: no hace falta para jugar (150 MB).
            try { File.Delete(Path.Combine(Builder.Root, "Garuda.pdb")); } catch { }
            InstallContent();
            InstallVulkan(Path.GetDirectoryName(built));
            Builder.WriteContentStamp();
            Builder.WriteStamp();
            Log("Instalado: " + Builder.GameExe);
            Report(0.98, L.T("Precargando shaders y pipelines"));
            Precache();
            // Lo sacado del disco (también vk-shaders.blobs) se borra después de traducir los shaders.
            TidyPayload();
            MeasurePc();
            // El exe anterior solo hace falta si algo falla durante la instalación.
            string anterior = Path.Combine(Builder.Root, "Garuda.anterior.exe");
            try { if (File.Exists(anterior)) { File.Delete(anterior); Log("Borrado " + anterior); } }
            catch (Exception e) { Log(L.T("Aviso: no se pudo borrar ") + anterior + ": " + e.Message); }
            succeeded = true;
            Report(1, L.T("Listo"));
        }
        catch (OperationCanceledException) { Log(L.T("CANCELADA por el usuario.")); throw; }
        catch (Exception e) { Log("ERROR: " + e.Message); throw; }
        finally
        {
            // Si la compilación falló con el contenido aún en marcha, se para antes de limpiar.
            if (contenido != null && !contenido.IsCompleted)
            {
                KillRunning();
                try { contenido.Wait(); } catch { }
            }
            CleanUp();
            if (log != null) { log.Dispose(); log = null; }
            // Todo bien: el registro tampoco hace falta para jugar (si falla, se queda para ver qué pasó).
            if (succeeded && Payload.Id != null)
                try
                {
                    File.Delete(LogPath);
                    if (!Directory.EnumerateFileSystemEntries(Builder.LogsDir).Any()) Directory.Delete(Builder.LogsDir);
                }
                catch { }
        }
    }

    bool succeeded, msDownloaded;

    // Al terminar (bien, mal o cancelada) no queda nada que no haga falta para jugar: ni el código y la compilación
    // (comp, unos 2 GB), ni lo sacado del disco, ni las bibliotecas de Microsoft que se bajaron para compilar. En la
    // PC de desarrollo (sin código incluido) no se toca nada.
    void CleanUp()
    {
        if (Payload.Id == null) return;
        try { Payload.Clean(Builder.Root); Log(L.T("Borrada la carpeta de compilación ") + Payload.Dir(Builder.Root)); }
        catch (Exception e) { Log(L.T("Aviso: no se pudo borrar ") + Payload.Dir(Builder.Root) + ": " + e.Message); }
        if (msDownloaded && Builder.MsDir != null && Directory.Exists(Builder.MsDir))
            try { Directory.Delete(Builder.MsDir, true); Log(L.T("Borradas las bibliotecas de Microsoft bajadas para compilar.")); }
            catch (Exception e) { Log(L.T("Aviso: no se pudieron borrar ") + Builder.MsDir + ": " + e.Message); }
    }

    // herramientas\contenido\generar.py: cada paso se salta si su resultado ya existe, así que
    // solo tarda la primera vez (sobre todo la remasterización con Real-ESRGAN). Lo que ya está
    // instalado junto al juego (--instalado) tampoco se genera.
    System.Threading.Tasks.Task contenido;

    // El contenido que va a la vez que la compilación: si aún no terminó, la barra pasa a mostrarlo.
    void EsperarContenido()
    {
        if (contenido == null) return;
        if (!contenido.IsCompleted) Report(0.955, L.T("Terminando el contenido desde tu disco"));
        try { contenido.Wait(); }
        catch (AggregateException e) { throw e.InnerException; }
        contenido = null;
    }

    // soloXex: solo el default.xex (lo que necesita la generación del código). enParalelo: va a la vez que la
    // compilación (sin tocar la barra de progreso, que es de la compilación).
    void GenerateContent(string python, bool soloXex = false, bool enParalelo = false)
    {
        string dev = Path.GetDirectoryName(Builder.Src);
        string gen = Path.Combine(dev, "herramientas", "contenido", "generar.py");
        if (!File.Exists(gen)) { Log(L.T("Sin generador de contenido (") + gen + L.T("): se usa lo que haya.")); return; }
        string iso = Launcher.ConfiguredIso(Builder.Root);
        if (iso == null) iso = Launcher.FindIso(dev);
        if (iso == null) iso = Launcher.SearchIso(Builder.Root);   // --compilar sin ventana
        Log(iso != null ? L.T("ISO del juego: ") + iso + " (" + Launcher.Describe(iso) + ")"
                        : L.T("Sin ISO del juego (se usa el contenido ya sacado, si lo hay)"));
        // El Python del kit ya trae numpy, Pillow y xxhash: comprobarlo cuesta ~20 s la primera vez (el antivirus revisa
        // cada DLL), así que solo se comprueba con otro Python.
        string sitio = Path.Combine(Path.GetDirectoryName(python) ?? "", "Lib", "site-packages");
        bool modulosDelKit = new[] { "numpy", "PIL", "xxhash" }.All(m => Directory.Exists(Path.Combine(sitio, m)));
        if (!enParalelo && !modulosDelKit)
        {
            Report(0.01, L.T("Preparando Python para el contenido del juego"));
            if (Exec(python, "-c \"import numpy, PIL, xxhash\"", null) != 0)
                Must(Exec(python, "-m pip install --user numpy pillow xxhash", null), L.T("La instalación de los módulos de Python"));
        }
        string args = "-u -X utf8 " + Q(gen) + (string.IsNullOrEmpty(iso) ? "" : " --iso " + Q(iso)) +
                      " --instalado " + Q(Builder.Root)
                      // sin el pack de shaders de D3D12; con los shaders del disco para el motor Vulkan (se traducen en la
                      // precarga); la traducción, solo con «Español (neutro)»
                      + (soloXex ? " --solo disco --sin-datos"
                         : Builder.WantsSpanish() ? " --solo disco traduccion texturas remaster shaders videos aviones" : " --solo disco texturas remaster shaders videos aviones")
                      ;
        if (!soloXex)
            Log(Builder.WantsSpanish() ? L.T("Idioma: español neutro, se prepara la traducción.")
                                       : L.T("Idioma distinto de «Español (neutro)»: no se crea la traducción."));
        string[] pasos = { "Disco", "Traducción", "Texturas", "Remasterización", "Pack", "Shaders", "Videos", "Aviones" };
        string fase = "";
        double en = contentBase;
        var cuenta = new Regex(@"^\s+(\d+)/(\d+)$");
        int rc = Exec(python, args, line =>
        {
            if (enParalelo) return;
            var m = cuenta.Match(line);
            if (m.Success)
            {
                double n = double.Parse(m.Groups[1].Value), t = double.Parse(m.Groups[2].Value);
                if (t > 0) Report(en + contentSpan * n / t, fase + " (" + m.Groups[1].Value + L.T(" de ") + m.Groups[2].Value + ")");
                return;
            }
            if (!line.StartsWith("== ")) return;
            string nombre = line.Substring(3);
            en = contentBase + contentSpan * Math.Max(0, Array.FindIndex(pasos, x => nombre.StartsWith(x)));
            fase = L.T("Contenido desde tu disco: ") + L.T(nombre);
            Report(en, fase);
        });
        if (rc != 0 && iso == null)
            throw new Exception(L.T("No se encontró la ISO de Ace Combat 6. Vuelve a compilar y elige el archivo .iso cuando ") +
                                L.T("se pida, o ponlo en la carpeta del juego o en la de arriba."));
        Must(rc, L.T("La generación del contenido desde la ISO"));
    }

    // Lo sacado del disco solo hace falta para generar (3 GB de datos y el volcado de texturas): lo instalado junto al
    // juego ya cuenta como hecho (--instalado), así que se borra de la carpeta del compilador.
    void TidyPayload()
    {
        if (Payload.Id == null) return;
        string dev = Path.GetDirectoryName(Builder.Src);
        foreach (string d in new[] { "extraido", @"remaster\volcado", @"remaster\texturas" })
        {
            string full = Path.Combine(dev, d);
            try
            {
                if (Directory.Exists(full) && (File.GetAttributes(full) & FileAttributes.ReparsePoint) == 0)
                {
                    Directory.Delete(full, true);
                    Log("Borrado " + full + L.T(" (ya instalado o se vuelve a sacar del disco si hace falta)."));
                }
            }
            catch (Exception e) { Log(L.T("Aviso: no se pudo borrar ") + full + ": " + e.Message); }
        }
    }

    // Copia solo lo que falta o ha cambiado: lo instalado igual o más nuevo no se toca.
    static void CopyIfNew(string src, string dst)
    {
        var s = new FileInfo(src);
        var d = new FileInfo(dst);
        if (d.Exists && (d.LastWriteTimeUtc >= s.LastWriteTimeUtc || (d.Length == s.Length && SameBytes(src, dst)))) return;
        File.Copy(src, dst, true);
    }

    static bool SameBytes(string a, string b)
    {
        using (var sha = SHA1.Create())
        using (var fa = File.OpenRead(a))
        using (var fb = File.OpenRead(b))
            return sha.ComputeHash(fa).SequenceEqual(sha.ComputeHash(fb));
    }

    // Copia junto al juego lo generado: texturas HD, traducción y pack de shaders (cache-seed).
    void InstallContent()
    {
        string dev = Path.GetDirectoryName(Builder.Src);
        string rem = Path.Combine(dev, "remaster", "texturas");
        if (Directory.Exists(rem))
            foreach (string f in Directory.GetFiles(rem, "*.dds", SearchOption.AllDirectories))
            {
                string dst = Path.Combine(Builder.Root, "remaster", f.Substring(rem.Length).TrimStart('\\'));
                Directory.CreateDirectory(Path.GetDirectoryName(dst));
                CopyIfNew(f, dst);
            }
        // La apertura remasterizada (paso «videos»).
        string vid = Path.Combine(dev, "remaster", "videos");
        if (Directory.Exists(vid))
            foreach (string f in Directory.GetFiles(vid, "*.mp4"))
            {
                string d = Path.Combine(Builder.Root, "remaster", "videos");
                Directory.CreateDirectory(d);
                CopyIfNew(f, Path.Combine(d, Path.GetFileName(f)));
            }
        string pak = Path.Combine(dev, "traduccion", "es-419", "ac6_es419.pak");
        if (File.Exists(pak))
        {
            string d = Path.Combine(Builder.Root, "traduccion", "es-419");
            Directory.CreateDirectory(d);
            CopyIfNew(pak, Path.Combine(d, "ac6_es419.pak"));
        }
        string fuentes = Path.Combine(dev, "traduccion", "es-419", "ac6_es419.fuentes");
        if (File.Exists(fuentes) && Directory.Exists(Path.Combine(Builder.Root, "traduccion", "es-419")))
            CopyIfNew(fuentes, Path.Combine(Builder.Root, "traduccion", "es-419", "ac6_es419.fuentes"));
        // Avión adicional (Harrier): se instala si el paso «aviones» lo ha generado.
        string av = Path.Combine(dev, "extraido", "aviones-adicionales");
        if (File.Exists(Path.Combine(av, "aviones.huella")))
        {
            string d = Path.Combine(Builder.Root, "mods", "aviones-adicionales");
            Directory.CreateDirectory(d);
            foreach (string n in new[] { "aviones.pak", "aviones.huella" }) CopyIfNew(Path.Combine(av, n), Path.Combine(d, n));
            Log(L.T("Avión adicional instalado (Harrier)."));
        }
        Log(L.T("Contenido instalado (texturas HD y traducción)."));
    }

    // Lo que el motor Vulkan necesita junto al exe: traductor DXC, FSR y la semilla de pipelines.
    // Licencias y créditos junto al juego: las del port, las de sus bases y las de las bibliotecas que se compilan
    // dentro de Garuda.exe (licencias\terceros). Las DLL de NVIDIA, AMD, Intel y SDL las copia InstallVulkan.
    static void CopyLicenses(string lic)
    {
        string src = Builder.Src, tp = Path.Combine(src, "thirdparty"), rx = Path.Combine(tp, "rexglue-sdk", "thirdparty");
        Directory.CreateDirectory(lic);
        var fixedOnes = new[] {
            new[] { Path.Combine(src, "packaging", "ac6", "licencias", "ATTRIBUTION.txt"), "ATTRIBUTION.txt" },
            new[] { Path.Combine(src, "packaging", "ac6", "licencias", "DXC-LICENSE.txt"), "DXC-LICENSE.txt" },
            new[] { Path.Combine(src, "LICENSE"), "AC6_recomp-LICENSE.txt" },
            new[] { Path.Combine(tp, "rexglue-sdk", "LICENSE"), "rexglue-sdk-LICENSE.txt" },
            new[] { Path.Combine(tp, "plume", "LICENSE"), "plume-LICENSE.txt" },
            new[] { Path.Combine(tp, "xenosrecomp", "LICENSE.md"), "XenosRecomp-LICENSE.txt" },
        };
        foreach (var p in fixedOnes)
            if (File.Exists(p[0])) CopyIfNew(p[0], Path.Combine(lic, p[1]));
        if (!Directory.Exists(rx)) return;
        string terceros = Path.Combine(lic, "terceros");
        Directory.CreateDirectory(terceros);
        foreach (string dir in Directory.GetDirectories(rx))
        {
            string name = Path.GetFileName(dir);
            if (name == "catch2") continue;  // solo las pruebas del SDK (no va en el juego)
            foreach (string f in Directory.GetFiles(dir))
            {
                string n = Path.GetFileName(f);
                if (!System.Text.RegularExpressions.Regex.IsMatch(n, @"^(LICENSE|COPYING)(\.[\w.]+)?$", System.Text.RegularExpressions.RegexOptions.IgnoreCase))
                    continue;
                // FFmpeg se compila sin partes GPL (CONFIG_GPL 0): solo su LGPL.
                if (name == "FFmpeg" && n.IndexOf("LGPL", StringComparison.OrdinalIgnoreCase) < 0 && n.IndexOf("GPL", StringComparison.OrdinalIgnoreCase) >= 0)
                    continue;
                // fmt-LICENSE.txt, volk-LICENSE.md, FFmpeg-COPYING.LGPLv2.1.txt...
                bool text = n.EndsWith(".txt", StringComparison.OrdinalIgnoreCase) || n.EndsWith(".md", StringComparison.OrdinalIgnoreCase);
                CopyIfNew(f, Path.Combine(terceros, name + "-" + n + (text ? "" : ".txt")));
            }
        }
    }

    void InstallVulkan(string buildDir)
    {
        string dxc = Builder.DxcPath(), dst = Path.Combine(Builder.Root, "dxcompiler.dll");
        if (dxc == null) throw new Exception(L.T("No se encontró dxcompiler.dll (Vulkan SDK)."));
        if (!string.Equals(dxc, dst, StringComparison.OrdinalIgnoreCase)) CopyIfNew(dxc, dst);
        // Las DLL que la compilación deja junto al exe: FSR 3.1 y su generación de cuadros (Vulkan), DLSS y XeSS.
        // Las del motor D3D12 (quitado el 29/11/2026) ya no se usan: se borran las que dejó una versión anterior.
        foreach (string f in Directory.GetFiles(buildDir, "*.dll"))
            if (!Path.GetFileName(f).EndsWith("_dx12.dll", StringComparison.OrdinalIgnoreCase))
                CopyIfNew(f, Path.Combine(Builder.Root, Path.GetFileName(f)));
        foreach (string f in Directory.GetFiles(Builder.Root, "amd_fidelityfx*_dx12.dll"))
            try { File.Delete(f); } catch { }
        string sdk = Path.Combine(Path.GetDirectoryName(Builder.Src), "sdk"), lic = Path.Combine(Builder.Root, "licencias");
        // Runtime de Visual C++ 2015-2022 junto al exe (despliegue local, sin instalar nada): dxcompiler.dll, FidelityFX
        // y XeSS lo necesitan y una PC nueva sin el «Visual C++ Redistributable» no lo tiene (el juego no arrancaba).
        string crt = Path.Combine(sdk, "VCRuntime");
        if (Directory.Exists(crt))
            foreach (string f in Directory.GetFiles(crt, "*.dll"))
                CopyIfNew(f, Path.Combine(Builder.Root, Path.GetFileName(f)));
        foreach (string n in new[] { "DLSS", "XeSS" })
        {
            string f = Path.Combine(sdk, n, "LICENSE.txt");
            if (!File.Exists(f)) continue;
            Directory.CreateDirectory(lic);
            CopyIfNew(f, Path.Combine(lic, n + "-LICENSE.txt"));
        }
        string fsr = Path.Combine(sdk, "FSR", "license.md");
        if (File.Exists(fsr))
        {
            Directory.CreateDirectory(lic);
            CopyIfNew(fsr, Path.Combine(lic, "FSR-LICENSE.md"));
        }
        // Asignaciones de mandos de SDL (SDL_GameControllerDB, zlib): mandos que no son XInput.
        string sdl = Path.Combine(Builder.Src, "packaging", "ac6", "sdl");
        if (File.Exists(Path.Combine(sdl, "gamecontrollerdb.txt")))
        {
            CopyIfNew(Path.Combine(sdl, "gamecontrollerdb.txt"), Path.Combine(Builder.Root, "gamecontrollerdb.txt"));
            Directory.CreateDirectory(lic);
            CopyIfNew(Path.Combine(sdl, "SDL_GameControllerDB-LICENSE.txt"),
                      Path.Combine(lic, "SDL_GameControllerDB-LICENSE.txt"));
        }
        // Orden de lectura de la ISO para la precarga en segundo plano de la primera partida (luego el juego
        // guarda el suyo en cache\precarga-disco.txt).
        string precarga = Path.Combine(Builder.Src, "packaging", "ac6", "precarga-disco-inicial.txt");
        if (File.Exists(precarga)) CopyIfNew(precarga, Path.Combine(Builder.Root, "precarga-disco-inicial.txt"));
        CopyLicenses(lic);
        string seed = Path.Combine(Builder.Src, "packaging", "ac6", "vk-pipelines.bin");
        string semillas = Path.Combine(Builder.Root, "cache-seed");
        if (File.Exists(seed))
        {
            Directory.CreateDirectory(semillas);
            CopyIfNew(seed, Path.Combine(semillas, "vk-pipelines.bin"));
        }
        // Pack local de shaders ya traducidos y de todas las claves de pipelines (pack-vulkan, de
        // herramientas\pack_vk_shaders.py): los pipelines se crean sin arrancar el juego.
        string pack = Path.Combine(Path.GetDirectoryName(Builder.Src), "pack-vulkan");
        if (File.Exists(Path.Combine(pack, "vk-shaders.pak")))
        {
            Directory.CreateDirectory(semillas);
            foreach (string n in new[] { "vk-shaders.pak", "vk-pipelines.bin" })
                if (File.Exists(Path.Combine(pack, n))) CopyIfNew(Path.Combine(pack, n), Path.Combine(semillas, n));
            Log(L.T("Motor Vulkan instalado (DXC, FSR y pack de shaders y pipelines)."));
        }
        else Log(L.T("Motor Vulkan instalado (DXC, FSR y semilla de pipelines)."));
    }

    // Arranca el juego recién instalado en modo precarga (oculto y sin sonido): crea todos los
    // shaders y pipelines de la semilla y la caché, y así el controlador de la GPU los deja en su
    // caché para este exe. Si falla, solo se avisa: el juego los creará al arrancar.
    void Precache()
    {
        string args = "--ac6_precache_only=true --hidden=true --audio_mute=true";
        int plazo = 180000;
        bool conPackLog = false;
        // Con el pack de shaders traducidos no hace falta llevar el juego a la pantalla de título: el
        // exe crea todos los pipelines del pack (caché del controlador) y se cierra en unos segundos.
        bool conPack = File.Exists(Path.Combine(Builder.Root, "cache-seed", "vk-shaders.pak"));
        // Shaders sacados de tu disco (generar.py, paso shaders): se traducen aquí mismo, sin arrancar el juego, y
        // luego se crean los pipelines. Si ya se tradujeron con esta versión del traductor (marca desde-disco-v*),
        // la caché ya los tiene y basta con los pipelines.
        string blobs = Path.Combine(Path.GetDirectoryName(Builder.Src), "extraido", "vk-shaders.blobs");
        bool conBlobs = File.Exists(blobs);
        bool traducidos = Directory.Exists(Path.Combine(Builder.Root, "cache", "vk-shaders")) &&
                          Directory.GetFiles(Path.Combine(Builder.Root, "cache", "vk-shaders"), "desde-disco-v*.txt").Length > 0;
        if (conPack || conBlobs || traducidos) args = "--ac6_vk_pipelines_only=true --hidden=true --audio_mute=true";
        if (conBlobs)
        {
            args += " --ac6_vk_shader_blobs=" + Q(Fwd(blobs)) + " --ac6_vk_shader_threads=" + Math.Max(2, Environment.ProcessorCount);
            Report(0.98, L.T("Traduciendo los shaders de tu disco"));
        }
        conPackLog = conPack || conBlobs || traducidos;
        // El juego llega a la pantalla de título: con una carpeta de partidas temporal y vacía.
        string partidas = Path.Combine(Path.GetTempPath(), "ac6-precarga-" + Process.GetCurrentProcess().Id);
        Directory.CreateDirectory(partidas);
        args += " --ac6_vk_renderer=todo --ac6_graphics_backend=vulkan --user_data_root=" + Q(Fwd(partidas));
        plazo = conPackLog ? 1200000 : 1500000;   // sin pack ni shaders del disco, la primera vez traduce todos los shaders jugando
        Log("> " + Builder.GameExe + " " + args);
        try
        {
            var psi = new ProcessStartInfo(Builder.GameExe, args) {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Builder.Root };
            using (var p = new Process { StartInfo = psi })
            {
                lock (procLock) { p.Start(); running.Add(p); }
                bool done = p.WaitForExit(plazo);
                lock (procLock) running.Remove(p);
                if (Cancel) throw new OperationCanceledException();
                if (!done) { try { p.Kill(); } catch { } Log(L.T("Aviso: la precarga no terminó a tiempo.")); }
                else if (p.ExitCode != 0) Log(L.T("Aviso: la precarga terminó con el código ") + p.ExitCode + ".");
                else Log(conPackLog ? L.T("Pipelines del pack creados y guardados en la caché del controlador.") : L.T("Precarga de shaders y pipelines hecha."));
            }
        }
        catch (OperationCanceledException) { throw; }
        catch (Exception e) { Log(L.T("Aviso: no se pudo precargar: ") + e.Message); }
        finally { try { Directory.Delete(partidas, true); } catch { } }
    }

    // Ajustes gráficos y FPS para esta PC según su hardware (PcEstimate): sin abrir el juego.
    void MeasurePc()
    {
        try
        {
            Report(0.99, L.T("Eligiendo los ajustes gráficos para esta PC"));
            var hw = PcEstimate.Detect();
            var plan = PcEstimate.Choose(hw);
            PcEstimate.Apply(Builder.Root, plan);
            Log(L.T("Ajustes para esta PC: ") + PcEstimate.Describe(hw, plan));
        }
        catch (Exception e) { Log(L.T("Aviso: no se pudieron elegir los ajustes para esta PC: ") + e.Message); }
    }

    // Cada fase nueva queda en el registro con el tiempo desde el principio: así se ve qué paso tarda.
    readonly Stopwatch total = Stopwatch.StartNew();
    string lastPhase;
    void Report(double f, string phase)
    {
        int par = phase.IndexOf(" (");
        string fase = par > 0 ? phase.Substring(0, par) : phase;
        if (fase != lastPhase) { lastPhase = fase; Log("[" + total.Elapsed.TotalSeconds.ToString("0") + " s] " + fase); }
        if (Progress != null) Progress(f, phase);
    }
}

// ======================================================================== ajustes para esta PC (sin abrir el juego)
// Elige el perfil gráfico y los FPS objetivo (60, 75, 90 o 120, hasta el refresco del monitor) a partir del
// hardware: tarjeta gráfica y su memoria, procesador, RAM y pantalla. No arranca nada: usa tablas de rendimiento
// relativo y un modelo de coste calibrado con mediciones reales del juego en vuelo (misión 1):
//   RTX 3070 Ti + Ryzen 5 5600X, perfil Calidad a 1920x1080: 5,0 ms de GPU por cuadro de escena (02/12/2026) y
//   vuelo estable a 119,9 FPS (01/12/2026).
// Requisitos (estimados con ese modelo; ver README):
//   mínimos      GTX 750 Ti / RX 460 (2 GB), 4 núcleos tipo Ryzen 3 1200 / Core i5-4590, 8 GB: Consola, 60 FPS.
//   recomendados GTX 1060 6 GB / RX 580, Ryzen 5 3600 / Core i5-10400, 16 GB: Calidad a 1080p, 60 FPS.
//   alta tasa    RTX 3060 Ti / RX 6700 XT, Ryzen 5 5600X / Core i5-12400, 16 GB: Calidad a 1080p, 120 FPS.
static class PcEstimate
{
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    // Rendimiento relativo de la GPU (GTX 1060 6 GB = 100), de reseñas a 1080p. Primera coincidencia gana: los
    // nombres largos van antes que sus prefijos (3070 Ti antes que 3070).
    static readonly string[][] Gpus =
    {
        // NVIDIA RTX 50 / 40 / 30 / 20
        new[] { "RTX 5090", "700" }, new[] { "RTX 5080", "480" }, new[] { "RTX 5070 Ti", "420" }, new[] { "RTX 5070", "340" },
        new[] { "RTX 5060 Ti", "270" }, new[] { "RTX 5060", "240" }, new[] { "RTX 5050", "190" },
        new[] { "RTX 4090", "560" }, new[] { "RTX 4080 SUPER", "440" }, new[] { "RTX 4080", "430" },
        new[] { "RTX 4070 Ti SUPER", "385" }, new[] { "RTX 4070 Ti", "360" }, new[] { "RTX 4070 SUPER", "330" },
        new[] { "RTX 4070", "290" }, new[] { "RTX 4060 Ti", "235" }, new[] { "RTX 4060", "200" }, new[] { "RTX 4050", "160" },
        new[] { "RTX 3090 Ti", "370" }, new[] { "RTX 3090", "345" }, new[] { "RTX 3080 Ti", "335" }, new[] { "RTX 3080", "300" },
        new[] { "RTX 3070 Ti", "260" }, new[] { "RTX 3070", "245" }, new[] { "RTX 3060 Ti", "215" }, new[] { "RTX 3060", "170" },
        new[] { "RTX 3050", "115" },
        new[] { "RTX 2080 Ti", "250" }, new[] { "RTX 2080 SUPER", "210" }, new[] { "RTX 2080", "200" },
        new[] { "RTX 2070 SUPER", "185" }, new[] { "RTX 2070", "170" }, new[] { "RTX 2060 SUPER", "160" }, new[] { "RTX 2060", "140" },
        // NVIDIA GTX
        new[] { "GTX 1660 SUPER", "125" }, new[] { "GTX 1660 Ti", "125" }, new[] { "GTX 1660", "110" },
        new[] { "GTX 1650 SUPER", "95" }, new[] { "GTX 1650", "75" },
        new[] { "GTX 1080 Ti", "215" }, new[] { "GTX 1080", "165" }, new[] { "GTX 1070 Ti", "150" }, new[] { "GTX 1070", "135" },
        new[] { "GTX 1060", "100" }, new[] { "GTX 1050 Ti", "55" }, new[] { "GTX 1050", "45" }, new[] { "GT 1030", "20" },
        new[] { "GTX 980 Ti", "110" }, new[] { "GTX 980", "90" }, new[] { "GTX 970", "75" }, new[] { "GTX 960", "55" },
        new[] { "GTX 950", "45" }, new[] { "GTX 750 Ti", "35" }, new[] { "GTX 750", "30" },
        // AMD RX 9000 / 7000 / 6000 / 5000
        new[] { "RX 9070 XT", "410" }, new[] { "RX 9070", "360" }, new[] { "RX 9060 XT", "250" },
        new[] { "RX 7900 XTX", "430" }, new[] { "RX 7900 XT", "380" }, new[] { "RX 7900 GRE", "320" }, new[] { "RX 7800 XT", "300" },
        new[] { "RX 7700 XT", "260" }, new[] { "RX 7600 XT", "210" }, new[] { "RX 7600", "185" },
        new[] { "RX 6950 XT", "350" }, new[] { "RX 6900 XT", "330" }, new[] { "RX 6800 XT", "310" }, new[] { "RX 6800", "270" },
        new[] { "RX 6750 XT", "225" }, new[] { "RX 6700 XT", "215" }, new[] { "RX 6700", "195" }, new[] { "RX 6650 XT", "180" },
        new[] { "RX 6600 XT", "170" }, new[] { "RX 6600", "150" }, new[] { "RX 6500 XT", "70" }, new[] { "RX 6400", "60" },
        new[] { "RX 5700 XT", "170" }, new[] { "RX 5700", "155" }, new[] { "RX 5600 XT", "135" }, new[] { "RX 5500 XT", "95" },
        // AMD Polaris / Vega
        new[] { "Radeon VII", "185" }, new[] { "Vega 64", "155" }, new[] { "Vega 56", "140" },
        new[] { "RX 590", "110" }, new[] { "RX 580", "100" }, new[] { "RX 570", "90" }, new[] { "RX 560", "50" }, new[] { "RX 550", "30" },
        new[] { "RX 480", "95" }, new[] { "RX 470", "85" }, new[] { "RX 460", "45" },
        // integradas y portátiles de juego
        new[] { "890M", "85" }, new[] { "880M", "75" }, new[] { "780M", "70" }, new[] { "760M", "60" }, new[] { "680M", "60" },
        new[] { "660M", "45" }, new[] { "AMD Custom GPU 0405", "45" }, new[] { "AMD Custom GPU 0932", "50" },
        new[] { "Vega 8", "20" }, new[] { "Vega 11", "25" },
        // Intel
        new[] { "Arc B580", "190" }, new[] { "Arc B570", "170" }, new[] { "Arc A770", "175" }, new[] { "Arc A750", "160" },
        new[] { "Arc A580", "135" }, new[] { "Arc A380", "60" }, new[] { "Arc 140V", "70" }, new[] { "Arc 130V", "60" },
        new[] { "Arc(TM) Graphics", "50" }, new[] { "Iris(R) Xe", "30" }, new[] { "Iris Xe", "30" }, new[] { "UHD", "12" },
    };

    public class Hardware
    {
        public string Gpu = "", Cpu = "";
        public int VramMB, Threads, Width, Height, Hz, MaxHz;
        public double RamGB;
    }

    public class Plan
    {
        public ConfigForm.Profile Profile;
        public int Fps;
        public double GpuScore, CpuScore, GpuMs, CpuCap;
        public string Tier, Note;
        public int MoreHz, MoreFps;
        public bool Rtx;   // el monitor admite más Hz que los puestos en Windows
    }

    public static Hardware Detect()
    {
        var h = new Hardware();
        var g = Builder.GpuId().Split('|');
        h.Gpu = g[0].Trim();
        h.VramMB = Builder.GpuMemoryMB();
        h.Cpu = Builder.CpuId().Split('|')[0].Trim();
        h.Threads = Environment.ProcessorCount;
        h.RamGB = Builder.RamGB();
        int hz;
        Size s = Display.Native(out hz);
        h.Width = s.Width; h.Height = s.Height; h.Hz = hz;
        h.MaxHz = Display.MaxHz(s.Width, s.Height);
        return h;
    }

    static string Norm(string s)
    {
        s = System.Text.RegularExpressions.Regex.Replace(s, @"\((TM|R)\)|NVIDIA|GeForce|AMD|Radeon|Intel", " ",
                                                         System.Text.RegularExpressions.RegexOptions.IgnoreCase);
        return " " + System.Text.RegularExpressions.Regex.Replace(s, @"\s+", " ").Trim() + " ";
    }

    // Rendimiento de la GPU (GTX 1060 = 100); portátiles (Laptop / Max-Q / Mobile) un 25 % menos. La tabla va de
    // los nombres largos a los cortos (3070 Ti antes que 3070): gana la primera que aparece entera en el nombre.
    public static double GpuScore(string name, int vramMB)
    {
        string n = Norm(name);
        foreach (var e in Gpus)
        {
            string key = Norm(e[0]).Trim();
            if (!System.Text.RegularExpressions.Regex.IsMatch(n, @"[\s(]" + System.Text.RegularExpressions.Regex.Escape(key) + @"[\s)]",
                                                               System.Text.RegularExpressions.RegexOptions.IgnoreCase))
                continue;
            double v = double.Parse(e[1], Inv);
            if (System.Text.RegularExpressions.Regex.IsMatch(name, "Laptop|Max-Q|Mobile", System.Text.RegularExpressions.RegexOptions.IgnoreCase)) v *= 0.75;
            if (key == "GTX 1060" && vramMB > 0 && vramMB < 4000) v = 92;   // la de 3 GB
            return v;
        }
        if (name.IndexOf("Radeon", StringComparison.OrdinalIgnoreCase) >= 0 && name.IndexOf("Graphics", StringComparison.OrdinalIgnoreCase) >= 0)
            return 25;   // integrada de AMD sin modelo (Vega de los Ryzen con G)
        // desconocida: por la memoria de vídeo
        return vramMB >= 12000 ? 250 : vramMB >= 8000 ? 180 : vramMB >= 6000 ? 130 : vramMB >= 4000 ? 90 : vramMB >= 2000 ? 45 : 20;
    }

    // Rendimiento por núcleo de la CPU (Ryzen 5 5600X = 100): el juego recompilado depende sobre todo del hilo
    // principal y del de la GPU.
    public static double CpuScore(string name, int threads)
    {
        var R = System.Text.RegularExpressions.Regex.Match(name, @"Ryzen\s+(?:AI\s+)?\d\s+(?:PRO\s+)?(?:HX\s+)?(\d)(\d{2,3})([A-Z]*)",
                                                            System.Text.RegularExpressions.RegexOptions.IgnoreCase);
        double s = 0;
        bool mobile = false;
        if (name.IndexOf("Ryzen AI", StringComparison.OrdinalIgnoreCase) >= 0) s = 125;
        else if (R.Success)
        {
            int gen = R.Groups[1].Value[0] - '0';
            string suf = R.Groups[3].Value.ToUpperInvariant();
            mobile = suf.StartsWith("U") || suf.StartsWith("H");
            double[] byGen = { 0, 65, 70, 80, 78, 100, 100, 118, 112, 135 };
            s = byGen[gen];
            if (suf.StartsWith("G") && gen <= 5) s *= 0.92;   // APU de escritorio: menos caché
        }
        var I = System.Text.RegularExpressions.Regex.Match(name, @"i[3579]-(\d{4,5})([A-Z]*)");
        if (I.Success)
        {
            string num = I.Groups[1].Value;
            string suf = I.Groups[2].Value.ToUpperInvariant();
            var th = System.Text.RegularExpressions.Regex.Match(name, @"(\d{1,2})th Gen");
            // 12400 -> 12; 1165G7 y 1065G7 (portátiles de 10.ª y 11.ª) -> 11 y 10; 8250U -> 8
            int gen = th.Success ? int.Parse(th.Groups[1].Value, Inv)
                    : num.Length == 5 || (num[0] == '1' && suf.StartsWith("G")) ? int.Parse(num.Substring(0, 2), Inv) : num[0] - '0';
            mobile = suf.Contains("U") || suf.Contains("H") || suf.Contains("P") || suf.Contains("Y");
            s = gen >= 13 ? 120 : gen == 12 ? 105 : gen == 11 ? 90 : gen == 10 ? 80 : gen >= 8 ? 75 : gen >= 6 ? 68 : gen >= 4 ? 60 : 50;
        }
        var U = System.Text.RegularExpressions.Regex.Match(name, @"Ultra\s+\d\s+(\d)(\d{2})([A-Z]*)");
        if (U.Success)
        {
            s = U.Groups[1].Value == "2" ? 125 : 100;
            mobile = U.Groups[3].Value.ToUpperInvariant().Contains("U") || U.Groups[3].Value.ToUpperInvariant().Contains("H") ||
                     U.Groups[3].Value.ToUpperInvariant().Contains("V");
        }
        if (s == 0) s = threads >= 12 ? 90 : threads >= 8 ? 75 : 55;   // desconocida
        if (mobile) s *= 0.85;
        if (threads < 4) s *= 0.6;          // el juego usa a la vez el hilo principal, el de la GPU, audio y E/S
        else if (threads < 6) s *= 0.85;
        return s;
    }

    // Píxeles que dibuja el juego con el perfil p en una pantalla de w x h.
    static double Pixels(ConfigForm.Profile p, int w, int h)
    {
        if (p.Quality == "manual") return 1280.0 * p.Scale * 720.0 * p.Scale;
        double f = p.Quality == "quality" ? 1.5 : p.Quality == "balanced" ? 1.7 : p.Quality == "performance" ? 2.0
                 : p.Quality == "ultra" ? 3.0 : 1.0;
        return (w / f) * (h / f);
    }

    // Coste relativo del detalle (terreno HD, efectos a resolución completa, distancia, filtrado).
    static double Detail(ConfigForm.Profile p)
    {
        double d = 0.62;
        if (p.Terrain) d += 0.12;
        if (p.FullFx) d += 0.14;
        d += (p.Lod - 1) * 0.24;   // 1,5x: +0,12
        return d;                  // Calidad = 1,0
    }

    // Tiempo de GPU por cuadro previsto (ms). Calibrado: RTX 3070 Ti (260), Calidad a 1080p = 5,0 ms de escena;
    // FSR 3 cuesta ~0,5 ms a 1080p en esa tarjeta.
    public static double GpuMs(ConfigForm.Profile p, int w, int h, double score)
    {
        const double k = 5.0 * 260 / (1920.0 * 1080.0 / 1e6);
        double scene = k * Pixels(p, w, h) / 1e6 * Detail(p) / score;
        double outMp = w * (double)h / 1e6;
        double post = p.Effect == "fsr3" ? 0.5 * outMp / 2.07 * 260 / score
                    : p.Effect == "lanczos" ? 0.15 * Pixels(p, w, h) / 2.07e6 * 260 / score : 0.05 * 260 / score;
        return scene + post;
    }

    // FPS que aguanta la CPU: el 5600X va a 120 estable con margen (~150).
    public static double CpuCap(double cpuScore) { return 150.0 * cpuScore / 100.0; }

    public static Plan Choose(Hardware hw)
    {
        var profiles = ConfigForm.Profiles;   // de más ligero a más pesado: Consola .. Ultra
        double gs = GpuScore(hw.Gpu, hw.VramMB), cs = CpuScore(hw.Cpu, hw.Threads), cap = CpuCap(cs);
        // Memoria: Ultra pide 6 GB de vídeo; las texturas remasterizadas (Calidad) 4 GB y 12 GB de RAM.
        Func<ConfigForm.Profile, bool> fitsMemory = p =>
            (p.Id != "ultra" || hw.VramMB == 0 || hw.VramMB >= 6000) &&
            (!p.Remaster || ((hw.VramMB == 0 || hw.VramMB >= 3800) && hw.RamGB >= 11.5));
        int[] targets = { 120, 90, 75, 60 };
        Plan best = null;
        foreach (int t in targets)
        {
            if (t > hw.Hz + 1 && t != 60) continue;   // más FPS que Hz no se ven
            if (cap < t && t != 60) continue;
            double budget = 1000.0 / t * 0.8;          // 20 % de margen para explosiones y nubes
            ConfigForm.Profile pick = null;
            for (int i = profiles.Length - 1; i >= 0; i--)
                if (fitsMemory(profiles[i]) && GpuMs(profiles[i], hw.Width, hw.Height, gs) <= budget) { pick = profiles[i]; break; }
            bool goodEnough = pick != null && Array.IndexOf(profiles, pick) >= 2;   // Equilibrado o mejor
            if (goodEnough || t == 60)
            {
                best = new Plan { Profile = pick ?? profiles[0], Fps = t, GpuScore = gs, CpuScore = cs, CpuCap = cap };
                break;
            }
        }
        best.GpuMs = GpuMs(best.Profile, hw.Width, hw.Height, gs);
        best.Rtx = hw.Gpu.IndexOf("RTX", StringComparison.OrdinalIgnoreCase) >= 0;
        // Si ni Consola llega a 60, mejor 30 FPS estables (como la Xbox 360) que 40-50 a tirones.
        if (best.Fps == 60 && GpuMs(best.Profile, hw.Width, hw.Height, gs) > 1000.0 / 60 * 0.95) best.Fps = 30;
        best.Tier = gs < 35 || cs < 50 || hw.RamGB < 7.5 ? L.T("por debajo de los mínimos")
                  : gs < 100 || cs < 80 ? L.T("mínimos")
                  : gs < 215 || cs < 100 ? L.T("recomendados") : L.T("alta tasa de refresco");
        best.Note = string.Format(Inv, L.T("{0} FPS · GPU prevista {1:0.0} ms de {2:0.0} · {3}x{4} a {5} Hz · equipo: {6}"),
                                  best.Fps, best.GpuMs, 1000.0 / best.Fps, hw.Width, hw.Height, hw.Hz, best.Tier);
        // El monitor admite más Hz de los que tiene puestos Windows: con el juego en pantalla completa sin bordes
        // manda el escritorio, así que se avisa en lugar de pedir más FPS de los que se ven.
        if (hw.MaxHz > hw.Hz + 1)
        {
            var more = new Hardware { Gpu = hw.Gpu, Cpu = hw.Cpu, VramMB = hw.VramMB, Threads = hw.Threads, RamGB = hw.RamGB,
                                      Width = hw.Width, Height = hw.Height, Hz = hw.MaxHz, MaxHz = hw.MaxHz };
            var alt = Choose(more);
            if (alt.Fps > best.Fps)
            {
                best.MoreHz = hw.MaxHz;
                best.MoreFps = alt.Fps;
                best.Note += string.Format(Inv, L.T(" · tu monitor admite {0} Hz: ponlo en Windows (Configuración > Pantalla > Pantalla avanzada) y vuelve a elegir los ajustes para jugar a {1} FPS"),
                                           hw.MaxHz, alt.Fps);
            }
        }
        return best;
    }

    public static string Describe(Hardware hw, Plan p)
    {
        return string.Format(Inv, "GPU {0} ({1} MB, rendimiento {2:0}) · CPU {3} ({4} hilos, rendimiento {5:0}, aguanta ~{6:0} FPS) · " +
                                  "RAM {7:0.0} GB · pantalla {8}x{9} a {10} Hz (admite {14}) -> {11} a {12} FPS ({13})",
                             hw.Gpu, hw.VramMB, p.GpuScore, hw.Cpu, hw.Threads, p.CpuScore, p.CpuCap, hw.RamGB, hw.Width,
                             hw.Height, hw.Hz, p.Profile.Id + (p.Rtx && p.Profile.Effect == "fsr3" ? " (DLSS)" : ""), p.Fps, p.Note, hw.MaxHz);
    }

    // Escribe el plan en ac6recomp.toml (perfil, FPS y la marca «tu PC» del launcher y del menú F4).
    public static void Apply(string root, Plan p)
    {
        var t = new Toml(Launcher.TomlPath(root));
        if (!t.Exists) Display.FirstRun(t, root);
        WriteProfile(t, p);
        t.Save();
    }

    // Huella del equipo: GPU, memoria de vídeo y pantalla. Si la carpeta del juego pasa a otra PC, o cambian la
    // tarjeta o el monitor, el perfil elegido ya no vale: se vuelve a elegir (ac6_pc_hardware).
    public static string Fingerprint(Hardware h)
    {
        return string.Format(Inv, "{0}|{1}|{2}x{3}@{4}", h.Gpu, h.VramMB, h.Width, h.Height, h.Hz);
    }

    // Llamar con la configuración ya existente al abrir el launcher o el juego. Sin huella (instalaciones de
    // antes) solo la apunta y respeta los ajustes del usuario; con otra huella aplica el perfil para este equipo
    // y, en pantalla completa, la resolución del monitor. Devuelve true si hay que guardar.
    public static bool RefreshForThisPc(Toml t)
    {
        try
        {
            var hw = Detect();
            string fp = Fingerprint(hw), old = t.GetString("ac6_pc_hardware", "");
            if (old == fp) return false;
            if (old.Length > 0)
            {
                WriteProfile(t, Choose(hw));
                if (t.GetBool("fullscreen", true)) { t.SetInt("window_width", hw.Width); t.SetInt("window_height", hw.Height); }
            }
            t.SetString("ac6_pc_hardware", fp);
            return true;
        }
        catch { return false; }
    }

    public static void WriteProfile(Toml t, Plan plan)
    {
        var p = plan.Profile;
        // En NVIDIA RTX, DLSS en lugar de FSR 3.1.6: mejor imagen con el mismo coste (cuenta como el mismo perfil).
        t.SetString("present_effect", p.Effect == "fsr3" && plan.Rtx ? "dlss" : p.Effect);
        if (p.Quality != "manual") t.SetString("ac6_upscale_quality", p.Quality); else t.Remove("ac6_upscale_quality");
        int scale = (int)Math.Round(p.Scale);
        t.SetInt("draw_resolution_scale_x", scale);
        t.SetInt("draw_resolution_scale_y", scale);
        t.Remove("ac6_vk_scale");
        t.Remove("resolution_scale");
        t.SetInt("anisotropic_override", p.Aniso);
        if (p.Lod != 1) t.SetDouble("ac6_lod_scale", p.Lod); else t.Remove("ac6_lod_scale");
        t.SetBool("ac6_terrain_hd", p.Terrain);
        t.SetBool("ac6_fullres_effects", p.FullFx);
        t.SetBool("ac6_remaster", p.Remaster);
        // FPS: el objetivo y el techo de la simulación como los escribe el launcher.
        t.SetBool("ac6_unlock_fps", true);
        t.SetDouble("ac6_fps_target", plan.Fps);
        t.SetDouble("ac6_max_sim_fps", plan.Fps > 60 ? plan.Fps : 60);   // con 30, el techo sigue en 60 (como el launcher)
        t.SetString("ac6_pc_profile", p.Id);
        t.SetString("ac6_pc_profile_note", plan.Note);
    }
}

// ======================================================================== medición de esta PC (en el juego, solo para calibrar: --medir-en-juego)
// Al terminar de compilar se mide qué perfil gráfico aguanta esta PC. El juego se arranca oculto, sin sonido, con
// una partida temporal y un mando virtual que llega solo al vuelo de la misión 1 (el mando físico no cuenta), y
// mide 20 s de vuelo (ac6_benchmark_out): FPS, el 1 % de cuadros más lentos y el tiempo de GPU por cuadro. Primero
// el perfil Calidad (resolución de la pantalla); si sobra mucha GPU, se prueba Ultra, y si no llega, el siguiente
// más ligero que según la GPU medida pueda llegar: dos o tres arranques de 2 a 3 minutos. El perfil elegido se
// escribe en ac6recomp.toml con ac6_pc_profile, que el launcher y el menú F4 marcan como «tu PC».
static class PcBenchmark
{
    // Guion de mando: el de la ruta mision1 de las pruebas (A, IZQUIERDA para «sí» y START hasta el vuelo, solo
    // antes del primer vuelo de verdad) y en vuelo un tirón del stick cada 12 s para no estrellarse.
    const string Script = "^6s-600s/1.2s:A; ^5.5s-600s/1.2s:LEFT*0.2s; ^6s-600s/4s:START; !0s-3600s/12s:LY=-40*1s";
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    public class Result
    {
        public ConfigForm.Profile Profile;
        public bool Flight;
        public double Fps, Target = 60, P99, Worst, GpuMs, Seconds;
        public int Hitches;
        public double Budget { get { return 1000.0 / Math.Max(1.0, Target); } }
        // Va bien: casi todos los FPS del objetivo y sin tirones que se noten.
        public bool Ok { get { return Flight && Fps >= Target * 0.95 && P99 <= Budget * 1.5; } }
    }

    static string Short(ConfigForm.Profile p) { return p.Name.Split(' ')[0]; }

    // Píxeles que dibuja el juego con el perfil p en una pantalla de w x h.
    static double Pixels(ConfigForm.Profile p, int w, int h)
    {
        if (p.Quality == "manual") return 1280.0 * p.Scale * 720.0 * p.Scale;
        double f = p.Quality == "quality" ? 1.5 : p.Quality == "balanced" ? 1.7 : p.Quality == "performance" ? 2.0
                 : p.Quality == "ultra" ? 3.0 : 1.0;
        return (w / f) * (h / f);
    }

    // Mide y aplica. Devuelve el perfil elegido, o null si no se pudo medir (se quedan los ajustes que había).
    public static ConfigForm.Profile Run(string root, Action<string> log, Action<double, string> progress,
                                         Func<bool> cancel, Action<Process> track)
    {
        var profiles = ConfigForm.Profiles;
        Func<string, ConfigForm.Profile> byId = id => profiles.First(p => p.Id == id);
        int w, h, hz;
        Size s = Display.Native(out hz);
        w = s.Width; h = s.Height;
        log(string.Format(Inv, "Medición de esta PC: pantalla {0}x{1} a {2} Hz.", w, h, hz));
        var runs = new List<Result>();
        int planned = 2;
        Func<ConfigForm.Profile, Result> measure = p =>
        {
            progress(Math.Min(0.95, runs.Count / (double)planned),
                     string.Format(L.T("Midiendo el rendimiento de esta PC: perfil {0} ({1} de hasta 3)"), Short(p), runs.Count + 1));
            var r = RunOnce(root, p, w, h, log, cancel, track);
            runs.Add(r);
            return r;
        };

        var calidad = byId("calidad");
        var cal = measure(calidad);
        if (!cal.Flight)
        {
            log(L.T("Aviso: la medición no llegó a volar; se quedan los ajustes gráficos que había."));
            return null;
        }
        ConfigForm.Profile chosen;
        double budget = cal.Budget;
        if (cal.Ok)
        {
            chosen = calidad;
            var ultra = byId("ultra");
            double guess = cal.GpuMs * Pixels(ultra, w, h) / Pixels(calidad, w, h);
            if (cal.GpuMs > 0 && guess <= budget * 0.75 && Pixels(ultra, w, h) > Pixels(calidad, w, h) * 1.2)
            {
                var u = measure(ultra);
                if (u.Ok && (u.GpuMs <= 0 || u.GpuMs <= u.Budget * 0.85)) chosen = ultra;
            }
        }
        else
        {
            chosen = byId("consola");
            planned = 3;
            foreach (string id in new[] { "equilibrado", "rendimiento" })
            {
                var p = byId(id);
                double guess = cal.GpuMs * Pixels(p, w, h) / Pixels(calidad, w, h);
                // Se salta el intermedio si, por la GPU medida, tampoco llegaría.
                if (id == "equilibrado" && cal.GpuMs > 0 && guess > budget * 1.1) continue;
                var r = measure(p);
                if (!r.Flight) break;
                if (r.Ok) { chosen = p; break; }
            }
        }
        string note = string.Join(" · ", runs.Select(r => string.Format(Inv, "{0} {1:0} FPS, GPU {2:0.0} ms",
                                                                         Short(r.Profile), r.Fps, r.GpuMs)).ToArray()) +
                      string.Format(Inv, L.T(" (objetivo {0:0} FPS, {1}x{2})"), cal.Target, w, h);
        Apply(root, chosen, note);
        log(L.T("Perfil elegido: ") + Short(chosen) + ". " + note);
        progress(1, L.T("Perfil gráfico para esta PC: ") + Short(chosen));
        return chosen;
    }

    static Result RunOnce(string root, ConfigForm.Profile p, int w, int h, Action<string> log, Func<bool> cancel,
                          Action<Process> track)
    {
        var r = new Result { Profile = p };
        string tmp = Path.Combine(Path.GetTempPath(), "ac6-medicion-" + Process.GetCurrentProcess().Id + "-" + p.Id);
        string saves = Path.Combine(tmp, "partidas"), result = Path.Combine(tmp, "resultado.txt");
        Directory.CreateDirectory(saves);
        Func<string, string> q = v => "\"" + v.Replace('\\', '/') + "\"";
        int scale = (int)Math.Round(p.Scale);
        var args = new List<string> {
            "--ac6_benchmark_out=" + q(result), "--ac6_pad_script=\"" + Script + "\"",
            "--hidden=true", "--headless=true", "--audio_mute=true", "--user_data_root=" + q(saves),
            "--log_file=" + q(Path.Combine(tmp, "ac6recomp.log")), "--ac6_session_log=false", "--ac6_skip_intro=true",
            "--ac6_vk_renderer=todo", "--ac6_graphics_backend=vulkan",
            "--fullscreen=false", "--window_width=" + w, "--window_height=" + h,
            string.Format("--ac6_fsr3_output={0}x{1}", w, h),
            "--ac6_frame_generation=false", "--show_fps=false", "--ac6_kbm_enabled=false",
            "--ac6_pad_deadzone_left=0", "--ac6_pad_sensitivity=100", "--ac6_pad_invert_left=0", "--ac6_pad_remap=\"\"",
            // el perfil
            "--present_effect=" + p.Effect, "--ac6_upscale_quality=" + p.Quality,
            "--draw_resolution_scale_x=" + scale, "--draw_resolution_scale_y=" + scale, "--ac6_vk_scale=0",
            "--anisotropic_override=" + p.Aniso, "--ac6_lod_scale=" + p.Lod.ToString(Inv),
            "--ac6_terrain_hd=" + (p.Terrain ? "true" : "false"), "--ac6_fullres_effects=" + (p.FullFx ? "true" : "false"),
            "--ac6_remaster=" + (p.Remaster ? "true" : "false") };
        string line = string.Join(" ", args.ToArray());
        log("> " + Builder.GameExe + " " + line);
        var t0 = DateTime.Now;
        try
        {
            var psi = new ProcessStartInfo(Builder.GameExe, line) {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = root };
            using (var proc = new Process { StartInfo = psi })
            {
                proc.Start();
                track(proc);
                try
                {
                    while (!proc.WaitForExit(500))
                    {
                        if (cancel()) { try { proc.Kill(); } catch { } throw new OperationCanceledException(); }
                        if ((DateTime.Now - t0).TotalSeconds > 540)
                        {
                            try { proc.Kill(); } catch { }
                            log(L.T("Aviso: la medición no terminó a tiempo."));
                            break;
                        }
                    }
                }
                finally { track(null); }
            }
            if (File.Exists(result))
                foreach (string l in File.ReadAllLines(result))
                {
                    int eq = l.IndexOf('=');
                    if (eq <= 0) continue;
                    string k = l.Substring(0, eq).Trim();
                    double v;
                    if (!double.TryParse(l.Substring(eq + 1).Trim(), NumberStyles.Float, Inv, out v)) continue;
                    if (k == "vuelo") r.Flight = v > 0;
                    else if (k == "fps") r.Fps = v;
                    else if (k == "objetivo" && v > 0) r.Target = v;
                    else if (k == "p99_ms") r.P99 = v;
                    else if (k == "peor_ms") r.Worst = v;
                    else if (k == "gpu_ms") r.GpuMs = v;
                    else if (k == "segundos") r.Seconds = v;
                    else if (k == "tirones") r.Hitches = (int)v;
                }
        }
        finally { try { Directory.Delete(tmp, true); } catch { } }
        log(string.Format(Inv, "  {0}: vuelo={1} {2:0.0} FPS de {3:0}, 1 % más lento {4:0.0} ms, peor {5:0} ms, GPU {6:0.00} ms, {7} tirones ({8:0} s en total)",
                          Short(p), r.Flight ? 1 : 0, r.Fps, r.Target, r.P99, r.Worst, r.GpuMs, r.Hitches,
                          (DateTime.Now - t0).TotalSeconds));
        return r;
    }

    // Escribe el perfil en ac6recomp.toml como lo guardaría el launcher, más ac6_pc_profile y su resumen.
    public static void Apply(string root, ConfigForm.Profile p, string note)
    {
        var t = new Toml(Launcher.TomlPath(root));
        if (!t.Exists) Display.FirstRun(t, root);
        t.SetString("present_effect", p.Effect);
        if (p.Quality != "manual") t.SetString("ac6_upscale_quality", p.Quality); else t.Remove("ac6_upscale_quality");
        int scale = (int)Math.Round(p.Scale);
        t.SetInt("draw_resolution_scale_x", scale);
        t.SetInt("draw_resolution_scale_y", scale);
        t.Remove("ac6_vk_scale");
        t.Remove("resolution_scale");
        t.SetInt("anisotropic_override", p.Aniso);
        if (p.Lod != 1) t.SetDouble("ac6_lod_scale", p.Lod); else t.Remove("ac6_lod_scale");
        t.SetBool("ac6_terrain_hd", p.Terrain);
        t.SetBool("ac6_fullres_effects", p.FullFx);
        t.SetBool("ac6_remaster", p.Remaster);
        t.SetString("ac6_pc_profile", p.Id);
        t.SetString("ac6_pc_profile_note", note);
        t.Save();
    }
}

// ======================================================================== ventana

class BuildForm : Form
{
    public bool Ok;
    public bool AskToPlay;       // primera vez: al terminar bien, pregunta si entrar al juego
    public bool PlayRequested;   // respondió que sí (la ventana se cierra sola)
    readonly BuildJob job = new BuildJob();
    readonly ProgressBar bar = new ProgressBar { Minimum = 0, Maximum = 1000, Style = ProgressBarStyle.Continuous };
    readonly Label phase = new Label { AutoSize = false, Height = 26 };
    readonly Label time = new Label { AutoSize = false, Height = 20 };
    readonly TextBox tail = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, WordWrap = false };
    readonly Button cancel;
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly System.Windows.Forms.Timer tick = new System.Windows.Forms.Timer { Interval = 500 };
    double fraction;
    bool done;

    readonly bool onlyContent;

    public BuildForm(string reason, bool onlyContent = false)
    {
        this.onlyContent = job.OnlyContent = onlyContent;
        Text = onlyContent ? L.T("Preparar el contenido de AC6") : L.T("Compilar AC6 para esta PC");
        StartPosition = FormStartPosition.CenterParent;
        ClientSize = new Size(860, 500);
        MinimizeBox = true;
        MaximizeBox = false;
        FormBorderStyle = FormBorderStyle.FixedDialog;
        var title = new Label { Text = onlyContent ? L.T("Sacando el contenido de tu disco") : L.T("Compilando Garuda.exe para este procesador"), Font = Theme.Section, AutoSize = false, Height = 28 };
        var why = new Label { Text = reason, AutoSize = false, Height = 40 };
        cancel = Theme.MakeButton(L.T("Cancelar"), false, 120);
        var top = new SmoothTable { Dock = DockStyle.Fill, ColumnCount = 1, Padding = new Padding(16) };
        foreach (Control c in new Control[] { title, why, phase, bar, time, tail })
        {
            c.Dock = DockStyle.Fill;
            top.Controls.Add(c);
        }
        bar.Height = 22;
        tail.Font = new Font("Consolas", 8.5f);
        top.RowStyles.Add(new RowStyle(SizeType.Absolute, 30));
        top.RowStyles.Add(new RowStyle(SizeType.Absolute, 44));
        top.RowStyles.Add(new RowStyle(SizeType.Absolute, 28));
        top.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
        top.RowStyles.Add(new RowStyle(SizeType.Absolute, 24));
        top.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        var bottom = new FlowLayoutPanel { Dock = DockStyle.Bottom, FlowDirection = FlowDirection.RightToLeft, Height = 48, Padding = new Padding(12, 8, 12, 8) };
        bottom.Controls.Add(cancel);
        top.Padding = new Padding(26, 22, 26, 8);
        Controls.Add(top);
        Controls.Add(bottom);
        Theme.Style(this);
        Theme.StyleDialog(this);
        bottom.BackColor = Theme.Base;
        why.ForeColor = time.ForeColor = Theme.Muted;
        DoubleBuffered = true;

        cancel.Click += delegate
        {
            if (done) { Close(); return; }
            if (MessageBox.Show(this, L.T("¿Cancelar la compilación? El juego instalado no cambia."), Text,
                                MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes)
                job.Abort();
        };
        FormClosing += (o, e) => { if (!done) { e.Cancel = true; cancel.PerformClick(); } };
        // El compilador escribe cientos de líneas por segundo: se juntan y se pintan con el
        // temporizador (pintarlas una a una hacía parpadear la ventana).
        job.Progress = (f, ph) => { lock (pending) { pendingFraction = Math.Max(pendingFraction, f); pendingPhase = ph; } };
        job.Line = line =>
        {
            if (string.IsNullOrWhiteSpace(line)) return;
            lock (pending) pending.Add(line.Length > 200 ? line.Substring(0, 200) : line);
        };
        tick.Tick += delegate
        {
            FlushPending();
            double el = clock.Elapsed.TotalSeconds;
            string eta = fraction > 0.12 && fraction < 1 ? L.T(", quedan unos ") + Fmt(el * (1 - fraction) / fraction) : "";
            string now = string.Format("{0:0} %  ·  {1}{2}", fraction * 100, Fmt(el), eta);
            if (time.Text != now) time.Text = now;
        };
        Shown += delegate
        {
            Launcher.EnsureIso(Builder.Root, this);
            tick.Start();
            var th = new Thread(() =>
            {
                string error = null;
                bool cancelled = false;
                try { job.Run(); }
                catch (OperationCanceledException) { cancelled = true; }
                catch (Exception ex) { error = ex.Message; }
                BeginInvoke((Action)delegate { Finish(error, cancelled); });
            }) { IsBackground = true };
            th.Start();
        };
    }

    readonly List<string> pending = new List<string>();
    double pendingFraction;
    string pendingPhase;

    void FlushPending()
    {
        string[] lines;
        string ph;
        lock (pending)
        {
            lines = pending.Skip(Math.Max(0, pending.Count - 200)).ToArray();
            pending.Clear();
            fraction = Math.Max(fraction, pendingFraction);
            ph = pendingPhase;
        }
        int v = (int)Math.Round(Math.Min(1, fraction) * 1000);
        if (bar.Value != v) bar.Value = v;
        if (ph != null && phase.Text != ph) phase.Text = ph;
        if (lines.Length == 0) return;
        string text = string.Join(Environment.NewLine, lines) + Environment.NewLine;
        if (tail.TextLength + text.Length < 60000) { tail.AppendText(text); return; }
        SendMessage(tail.Handle, 0x000B /* WM_SETREDRAW */, IntPtr.Zero, IntPtr.Zero);
        tail.Text = tail.Text.Substring(Math.Min(tail.TextLength, 40000)) + text;
        tail.SelectionStart = tail.TextLength;
        tail.ScrollToCaret();
        SendMessage(tail.Handle, 0x000B, (IntPtr)1, IntPtr.Zero);
        tail.Invalidate();
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);

    void Finish(string error, bool cancelled)
    {
        done = true;
        FlushPending();
        tick.Stop();
        cancel.Text = L.T("Cerrar");
        Ok = error == null && !cancelled;
        if (Ok)
        {
            phase.Text = (onlyContent ? L.T("Listo: contenido sacado del disco e instalado (") : L.T("Listo: Garuda.exe compilado para esta PC e instalado (")) +
                         Fmt(clock.Elapsed.TotalSeconds) + ").";
            fraction = 1;
            bar.Value = 1000;
            time.Text = "100 %  ·  " + Fmt(clock.Elapsed.TotalSeconds);
            if (AskToPlay)
            {
                PlayRequested = MessageBox.Show(this, L.T("¿Iniciar juego ahora?"), Text,
                                                MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes;
                Close();
            }
        }
        else if (cancelled)
            phase.Text = onlyContent ? L.T("Cancelado. Lo que ya estaba hecho se conserva.") : L.T("Compilación cancelada. El juego instalado no ha cambiado.");
        else
        {
            phase.Text = onlyContent ? L.T("No se pudo sacar el contenido. Detalles en el registro.") : L.T("La compilación falló. El juego instalado no ha cambiado.");
            MessageBox.Show(this, error, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    static string Fmt(double secs)
    {
        var t = TimeSpan.FromSeconds(Math.Max(0, secs));
        return t.TotalHours >= 1 ? string.Format("{0}:{1:00}:{2:00}", (int)t.TotalHours, t.Minutes, t.Seconds)
                                 : string.Format("{0}:{1:00}", t.Minutes, t.Seconds);
    }
}
