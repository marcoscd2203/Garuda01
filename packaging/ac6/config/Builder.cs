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
#if AC6_VULKAN
    const string FlagsMsvc = "-march=native -mtune=native -w -gline-tables-only -gcodeview";
#else
    const string FlagsMsvc = "-march=native -mtune=native -w";
#endif
    public static string Flags { get { return UseMingw ? "-march=native -mtune=native -w" : FlagsMsvc; } }

    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    class MemStatus
    {
        public uint dwLength = 64, dwMemoryLoad;
        public ulong ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual;
    }
    [System.Runtime.InteropServices.DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx([System.Runtime.InteropServices.In, System.Runtime.InteropServices.Out] MemStatus m);

    // Procesos de compilación a la vez: uno por hilo, pero sin pasar de uno por cada 1,5 GB libres (el código
    // recompilado del juego pide mucha memoria por archivo y clang se quedaba sin ella).
    public static int Jobs()
    {
        int n = Environment.ProcessorCount + 2;
        try
        {
            var m = new MemStatus();
            if (GlobalMemoryStatusEx(m)) n = Math.Min(n, (int)(m.ullAvailPhys / (1536UL << 20)));
        }
        catch { }
        return Math.Max(2, n);
    }

    public static string Root, Src;

    public static void Init(string root)
    {
        Root = root.TrimEnd('\\');
        Src = null;
#if AC6_VULKAN
        if (Payload.Id != null)
        {
            Src = Path.Combine(Payload.Dir(Root), "Source");
            return;
        }
#endif
        foreach (string cand in new[] {
                     Path.Combine(Root, "source"),
#if AC6_VULKAN
                     Path.Combine(Path.GetDirectoryName(Root) ?? Root, "Source"),                      // AC6Recomp-vulkan\juego
                     Path.Combine(Path.GetDirectoryName(Root) ?? Root, "AC6Recomp-vulkan", "Source") })
            if (Directory.Exists(Path.Combine(cand, "src", "vk")) && File.Exists(Path.Combine(cand, "CMakeLists.txt"))
#else
                     Path.Combine(Path.GetDirectoryName(Root) ?? Root, "AC6Recomp-desarrollo", "Source") })
            if (File.Exists(Path.Combine(cand, "CMakeLists.txt"))
#endif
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
            foreach (string d in new[] { Path.Combine(app, "herramientas-compilador"),
                                         Path.Combine(Path.GetDirectoryName(Root) ?? Root, "herramientas-compilador"),
                                         Path.Combine(Root, "herramientas-compilador") })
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
                   File.Exists(Path.Combine(m, @"sdk\include\um\d3d12.h"));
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
#if AC6_VULKAN
        list.Add(new Tool { Name = L.T("Traductor de shaders (dxcompiler, incluido)"), WingetId = "KhronosGroup.VulkanSDK", Path = DxcPath() });
#endif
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
#if AC6_VULKAN
                                     Path.Combine("thirdparty", "plume"), Path.Combine("thirdparty", "xenosrecomp"),
#endif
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
#if AC6_VULKAN
        if (SpanishMissing()) return L.T("Elegiste «Español (neutro)» y falta su traducción: compila para crearla.");
#endif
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
        using (var s = typeof(Payload).Assembly.GetManifestResourceStream("AC6.Fuente"))
        using (var z = new ZipArchive(s, ZipArchiveMode.Read))
        {
            int n = 0, t = z.Entries.Count;
            foreach (var e in z.Entries)
            {
                if (cancel()) throw new OperationCanceledException();
                if (e.FullName.EndsWith("/")) continue;
                string f = Path.GetFullPath(Path.Combine(dir, e.FullName.Replace('/', '\\')));
                if (!f.StartsWith(top, StringComparison.OrdinalIgnoreCase)) throw new Exception(L.T("Ruta no válida en el paquete: ") + e.FullName);
                ahora.Add(e.FullName);
                DateTime fecha = e.LastWriteTime.UtcDateTime;
                var fi = new FileInfo(f);
                if (!(fi.Exists && fi.Length == e.Length && fi.LastWriteTimeUtc == fecha))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(f));
                    using (var i = e.Open())
                    using (var o = File.Create(f)) i.CopyTo(o);
                    File.SetLastWriteTimeUtc(f, fecha);
                }
                if (++n % 200 == 0) progress((double)n / t);
            }
        }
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
    Process current;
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
        lock (procLock)
        {
            if (current != null)
                try { Process.Start(new ProcessStartInfo("taskkill", "/T /F /PID " + current.Id) { CreateNoWindow = true, UseShellExecute = false }); }
                catch { }
        }
    }

    // Ejecuta un proceso con el entorno de compilación; onLine recibe cada línea.
    int Exec(string exe, string args, Action<string> onLine)
    {
        if (Cancel) throw new OperationCanceledException();
        Log("> " + exe + " " + args);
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
            lock (procLock) { p.Start(); current = p; }
            p.BeginOutputReadLine();
            p.BeginErrorReadLine();
            // WaitForExit() sin plazo espera además a que se cierre la salida, y un proceso auxiliar
            // que la herede puede dejarla abierta: la ventana no avanzaría nunca.
            while (!p.WaitForExit(500)) { }
            for (int i = 0; i < 50 && Thread.VolatileRead(ref abiertas) > 0; i++) Thread.Sleep(100);
            lock (procLock) current = null;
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

#if AC6_VULKAN
            if (Payload.Id != null)
            {
                Report(0.001, L.T("Extrayendo el código incluido"));
                Payload.Extract(Builder.Root, f => Report(0.009 * f, L.T("Extrayendo el código incluido")), () => Cancel);
                // Lo que ya se instaló dice con qué textos se hizo la traducción.
                string m = Path.Combine(Builder.Root, "traduccion", "es-419", "ac6_es419.fuentes");
                string md = Path.Combine(Path.GetDirectoryName(Builder.Src), "traduccion", "es-419");
                if (File.Exists(m)) { Directory.CreateDirectory(md); CopyIfNew(m, Path.Combine(md, "ac6_es419.fuentes")); }
            }
#endif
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
#if AC6_VULKAN
                         + " -DREXGLUE_USE_VULKAN=ON"
                         // Solo tablas de líneas en el pdb (sirven para los informes de fallo). Sin caché de ThinLTO:
                         // la carpeta de compilación se borra al terminar (no la aprovecharía) y su ruta en las
                         // opciones del enlazador se partía si la carpeta del juego tiene espacios.
                         + " -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT="
#endif
                         ;

            // Contenido del juego que el repositorio no lleva (xex, datos del disco, texturas HD,
            // traducción y pack de shaders): se genera desde la ISO la primera vez.
            GenerateContent(tools[4].Path);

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
            Must(Exec(cmake, "--build " + Q(dir) + " -j " + jobs, line =>
            {
                var m = rx.Match(line);
                if (m.Success)
                {
                    double n = double.Parse(m.Groups[1].Value), t = double.Parse(m.Groups[2].Value);
                    if (t > 0) Report(0.10 + 0.85 * n / t, L.T("Compilando el juego (") + m.Groups[1].Value + " de " + m.Groups[2].Value + ")");
                }
            }), L.T("La compilación"));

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
#if AC6_VULKAN
            InstallVulkan(Path.GetDirectoryName(built));
            TidyPayload();
            Builder.WriteContentStamp();
#endif
            Builder.WriteStamp();
            Log("Instalado: " + Builder.GameExe);
            Report(0.98, L.T("Precargando shaders y pipelines"));
            Precache();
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
    void GenerateContent(string python)
    {
        string dev = Path.GetDirectoryName(Builder.Src);
        string gen = Path.Combine(dev, "herramientas", "contenido", "generar.py");
        if (!File.Exists(gen)) { Log(L.T("Sin generador de contenido (") + gen + L.T("): se usa lo que haya.")); return; }
        string iso = Launcher.ConfiguredIso(Builder.Root);
        if (iso == null) iso = Launcher.FindIso(dev);
        if (iso == null) iso = Launcher.SearchIso(Builder.Root);   // --compilar sin ventana
        Log(iso != null ? L.T("ISO del juego: ") + iso + " (" + Launcher.Describe(iso) + ")"
                        : L.T("Sin ISO del juego (se usa el contenido ya sacado, si lo hay)"));
        Report(0.01, L.T("Preparando Python para el contenido del juego"));
        if (Exec(python, "-c \"import numpy, PIL, xxhash\"", null) != 0)
            Must(Exec(python, "-m pip install --user numpy pillow xxhash", null), L.T("La instalación de los módulos de Python"));
        string args = "-u -X utf8 " + Q(gen) + (string.IsNullOrEmpty(iso) ? "" : " --iso " + Q(iso)) +
                      " --instalado " + Q(Builder.Root)
#if AC6_VULKAN
                      // sin shaders ni pipelines de D3D12; la traducción, solo con «Español (neutro)»
                      + (Builder.WantsSpanish() ? " --solo disco traduccion texturas remaster" : " --solo disco texturas remaster")
#endif
                      ;
#if AC6_VULKAN
        Log(Builder.WantsSpanish() ? L.T("Idioma: español neutro, se prepara la traducción.")
                                   : L.T("Idioma distinto de «Español (neutro)»: no se crea la traducción."));
#endif
        string[] pasos = { "Disco", "Traducción", "Texturas", "Remasterización", "Pack" };
        string fase = "";
        double en = contentBase;
        var cuenta = new Regex(@"^\s+(\d+)/(\d+)$");
        int rc = Exec(python, args, line =>
        {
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
        string pak = Path.Combine(dev, "traduccion", "es-419", "ac6_es419.pak");
        if (File.Exists(pak))
        {
            string d = Path.Combine(Builder.Root, "traduccion", "es-419");
            Directory.CreateDirectory(d);
            CopyIfNew(pak, Path.Combine(d, "ac6_es419.pak"));
        }
#if AC6_VULKAN
        string fuentes = Path.Combine(dev, "traduccion", "es-419", "ac6_es419.fuentes");
        if (File.Exists(fuentes) && Directory.Exists(Path.Combine(Builder.Root, "traduccion", "es-419")))
            CopyIfNew(fuentes, Path.Combine(Builder.Root, "traduccion", "es-419", "ac6_es419.fuentes"));
        Log(L.T("Contenido instalado (texturas HD y traducción)."));
#else
        string pack = Path.Combine(dev, "pack-pipelines");
        string[] seed = { "4E4D07D1.xsh", "4E4D07D1.rtv.d3d12.xpso" };
        if (seed.All(n => File.Exists(Path.Combine(pack, n))))
        {
            string d = Path.Combine(Builder.Root, "cache-seed");
            Directory.CreateDirectory(d);
            foreach (string n in seed) CopyIfNew(Path.Combine(pack, n), Path.Combine(d, n));
        }
        Log(L.T("Contenido instalado (texturas HD, traducción y pack de shaders)."));
#endif
    }

#if AC6_VULKAN
    // Lo que el motor Vulkan necesita junto al exe: traductor DXC, FSR y la semilla de pipelines.
    void InstallVulkan(string buildDir)
    {
        string dxc = Builder.DxcPath(), dst = Path.Combine(Builder.Root, "dxcompiler.dll");
        if (dxc == null) throw new Exception(L.T("No se encontró dxcompiler.dll (Vulkan SDK)."));
        if (!string.Equals(dxc, dst, StringComparison.OrdinalIgnoreCase)) CopyIfNew(dxc, dst);
        // Las DLL que la compilación deja junto al exe: FSR 3.1 y su generación de cuadros (Vulkan), DLSS y XeSS.
        foreach (string f in Directory.GetFiles(buildDir, "*.dll"))
            CopyIfNew(f, Path.Combine(Builder.Root, Path.GetFileName(f)));
        string sdk = Path.Combine(Path.GetDirectoryName(Builder.Src), "sdk"), lic = Path.Combine(Builder.Root, "licencias");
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
#endif

    // Arranca el juego recién instalado en modo precarga (oculto y sin sonido): crea todos los
    // shaders y pipelines de la semilla y la caché, y así el controlador de la GPU los deja en su
    // caché para este exe. Si falla, solo se avisa: el juego los creará al arrancar.
    void Precache()
    {
        string args = "--ac6_precache_only=true --hidden=true --audio_mute=true";
        int plazo = 180000;
        bool conPackLog = false;
#if AC6_VULKAN
        // Con el pack de shaders traducidos no hace falta llevar el juego a la pantalla de título: el
        // exe crea todos los pipelines del pack (caché del controlador) y se cierra en unos segundos.
        bool conPack = File.Exists(Path.Combine(Builder.Root, "cache-seed", "vk-shaders.pak"));
        if (conPack) args = "--ac6_vk_pipelines_only=true --hidden=true --audio_mute=true";
        conPackLog = conPack;
#endif
#if AC6_VULKAN
        // El juego llega a la pantalla de título: con una carpeta de partidas temporal y vacía.
        string partidas = Path.Combine(Path.GetTempPath(), "ac6-precarga-" + Process.GetCurrentProcess().Id);
        Directory.CreateDirectory(partidas);
        args += " --ac6_vk_renderer=todo --ac6_graphics_backend=d3d12 --user_data_root=" + Q(Fwd(partidas));
        plazo = conPack ? 600000 : 1500000;   // sin pack, la primera vez traduce todos los shaders
#endif
        Log("> " + Builder.GameExe + " " + args);
        try
        {
            var psi = new ProcessStartInfo(Builder.GameExe, args) {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Builder.Root };
            using (var p = new Process { StartInfo = psi })
            {
                lock (procLock) { p.Start(); current = p; }
                bool done = p.WaitForExit(plazo);
                lock (procLock) current = null;
                if (Cancel) throw new OperationCanceledException();
                if (!done) { try { p.Kill(); } catch { } Log(L.T("Aviso: la precarga no terminó a tiempo.")); }
                else if (p.ExitCode != 0) Log(L.T("Aviso: la precarga terminó con el código ") + p.ExitCode + ".");
                else Log(conPackLog ? L.T("Pipelines del pack creados y guardados en la caché del controlador.") : L.T("Precarga de shaders y pipelines hecha."));
            }
        }
        catch (OperationCanceledException) { throw; }
        catch (Exception e) { Log(L.T("Aviso: no se pudo precargar: ") + e.Message); }
#if AC6_VULKAN
        finally { try { Directory.Delete(partidas, true); } catch { } }
#endif
    }

    void Report(double f, string phase) { if (Progress != null) Progress(f, phase); }
}

// ======================================================================== ventana

class BuildForm : Form
{
    public bool Ok;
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
