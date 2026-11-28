// Bibliotecas de Microsoft para compilar sin Visual Studio (C# 5 / .NET Framework 4.x).
//
// Baja de los servidores de Microsoft solo lo que hace falta para compilar con clang: cabeceras y bibliotecas
// x64 de C/C++ (paquetes CRT de MSVC del catálogo de Visual Studio 2022) y del Windows SDK (sus MSI, extraídos
// con msiexec /a, que no pide permisos de administrador). Unos 250 MB, en herramientas-compilador\microsoft.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;

static class MsKit
{
    const string Channel = "https://aka.ms/vs/17/release/channel";
    static readonly string[] SdkMsis = {
        "Windows SDK for Windows Store Apps Headers-x86_en-us.msi", "Windows SDK Desktop Headers x64-x86_en-us.msi",
        "Windows SDK OnecoreUap Headers x64-x86_en-us.msi", "Windows SDK Desktop Libs x64-x86_en-us.msi",
        "Windows SDK for Windows Store Apps Libs-x86_en-us.msi", "Universal CRT Headers Libraries and Sources-x86_en-us.msi",
        // Las cabeceras comunes a todas las arquitecturas (windows.h, winapifamily.h, d3d9.h...) van en los paquetes «x86».
        "Windows SDK Desktop Headers x86-x86_en-us.msi", "Windows SDK OnecoreUap Headers x86-x86_en-us.msi",
        "Windows SDK for Windows Store Apps Headers OnecoreUap-x86_en-us.msi" };

    class Item { public string Name, Url, Sha256; public long Size; }

    static object Get(object o, string k)
    {
        var d = o as Dictionary<string, object>;
        object v;
        return d != null && d.TryGetValue(k, out v) ? v : null;
    }
    static string Str(object o, string k) { return Get(o, k) as string; }

    static List<Item> Items(object pkg)
    {
        var list = new List<Item>();
        var arr = Get(pkg, "payloads") as IEnumerable;
        if (arr != null)
            foreach (object p in arr)
                list.Add(new Item { Name = (Str(p, "fileName") ?? "").Replace('\\', '/').Split('/').Last(), Url = Str(p, "url"),
                                    Sha256 = Str(p, "sha256"), Size = Convert.ToInt64(Get(p, "size") ?? 0) });
        return list;
    }

    static JavaScriptSerializer Json() { return new JavaScriptSerializer { MaxJsonLength = int.MaxValue, RecursionLimit = 1000 }; }

    static void Fetch(WebClient wc, Item p, string file, Func<bool> cancel)
    {
        for (int tries = 0; ; tries++)
        {
            if (cancel()) throw new OperationCanceledException();
            try
            {
                wc.DownloadFile(p.Url, file);
                if (!string.IsNullOrEmpty(p.Sha256))
                    using (var s = File.OpenRead(file))
                    using (var sha = SHA256.Create())
                        if (!string.Equals(BitConverter.ToString(sha.ComputeHash(s)).Replace("-", ""), p.Sha256, StringComparison.OrdinalIgnoreCase))
                            throw new IOException(L.T("La descarga de ") + p.Name + L.T(" llegó dañada."));
                return;
            }
            catch (Exception)
            {
                if (tries >= 2 || cancel()) throw;
                Thread.Sleep(2000);
            }
        }
    }

    public static void Download(string dest, Action<string> log, Action<double, string> report, Func<bool> cancel)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        string tmp = dest + ".descarga";
        if (Directory.Exists(tmp)) Directory.Delete(tmp, true);
        Directory.CreateDirectory(tmp);
        using (var wc = new WebClient())
        {
            wc.Headers[HttpRequestHeader.UserAgent] = "AC6Recomp";
            report(0, L.T("Bajando de Microsoft el catálogo de bibliotecas de C++"));
            object channel = Json().DeserializeObject(wc.DownloadString(Channel));
            string vsmanUrl = null;
            foreach (object it in (IEnumerable)Get(channel, "channelItems"))
                if (Str(it, "id") == "Microsoft.VisualStudio.Manifests.VisualStudio") vsmanUrl = Items(it)[0].Url;
            if (vsmanUrl == null) throw new Exception(L.T("El catálogo de Microsoft no tiene el manifiesto de Visual Studio."));
            object vsman = Json().DeserializeObject(wc.DownloadString(vsmanUrl));
            var pkgs = new Dictionary<string, object>(StringComparer.OrdinalIgnoreCase);
            foreach (object p in (IEnumerable)Get(vsman, "packages"))
            {
                string id = Str(p, "id");
                if (id != null && Get(p, "language") == null && !pkgs.ContainsKey(id)) pkgs[id] = p;
            }

            // MSVC: la versión más nueva que tenga las tres partes.
            Version best = null;
            string vc = null;
            foreach (string id in pkgs.Keys)
            {
                var m = Regex.Match(id, @"^Microsoft\.VC\.(\d+\.\d+\.\d+\.\d+)\.CRT\.Headers\.base$", RegexOptions.IgnoreCase);
                Version v;
                if (m.Success && Version.TryParse(m.Groups[1].Value, out v) && (best == null || v > best) &&
                    pkgs.ContainsKey("Microsoft.VC." + m.Groups[1].Value + ".CRT.x64.Desktop.base") &&
                    pkgs.ContainsKey("Microsoft.VC." + m.Groups[1].Value + ".CRT.x64.Store.base"))
                {
                    best = v;
                    vc = m.Groups[1].Value;
                }
            }
            if (vc == null) throw new Exception(L.T("El catálogo de Microsoft no tiene las bibliotecas de C++."));
            var vsix = new[] { "CRT.Headers.base", "CRT.x64.Desktop.base", "CRT.x64.Store.base" }
                .SelectMany(s => Items(pkgs["Microsoft.VC." + vc + "." + s])).ToList();

            // Windows SDK: el más nuevo.
            string sdkId = pkgs.Keys.Where(i => Regex.IsMatch(i, @"^Win1[01]SDK_10\.0\.\d+$"))
                               .OrderBy(i => int.Parse(i.Substring(i.LastIndexOf('.') + 1))).LastOrDefault();
            if (sdkId == null) throw new Exception(L.T("El catálogo de Microsoft no tiene el Windows SDK."));
            var byName = new Dictionary<string, Item>(StringComparer.OrdinalIgnoreCase);
            foreach (var p in Items(pkgs[sdkId])) byName[p.Name] = p;
            var msis = new List<Item>();
            foreach (string n in SdkMsis)
            {
                Item p;
                if (!byName.TryGetValue(n, out p)) throw new Exception("Falta " + n + " en " + sdkId + ".");
                msis.Add(p);
            }
            log(L.T("Microsoft: MSVC ") + vc + ", " + sdkId);

            // Descargas (el SDK pide además los CAB que nombra cada MSI).
            long total = vsix.Sum(p => p.Size) + msis.Sum(p => p.Size) + 175L * 1024 * 1024, done = 0;
            Action<Item, string> get = (p, f) =>
            {
                report(Math.Min(0.94, (double)done / total), L.T("Bajando de Microsoft ") + p.Name + " (" + (done >> 20) + " de ~" + (total >> 20) + " MB)");
                Fetch(wc, p, f, cancel);
                done += new FileInfo(f).Length;
            };
            string msvcDir = Path.Combine(tmp, "msvc"), msvcVer = null;
            foreach (var p in vsix)
            {
                string f = Path.Combine(tmp, p.Name);
                get(p, f);
                using (var z = ZipFile.OpenRead(f))
                    foreach (var e in z.Entries)
                    {
                        string n = Uri.UnescapeDataString(e.FullName);
                        var m = Regex.Match(n, @"^Contents/VC/Tools/MSVC/([^/]+)/(include/.+|lib/x64/[^/]+\.lib)$");
                        // Fuera las estáticas de depuración (libcmtd, libcpmtd...).
                        if (!m.Success || Regex.IsMatch(Path.GetFileName(n), @"^lib\w*d[01]?\.lib$|^clang_rt", RegexOptions.IgnoreCase)) continue;
                        string o = Path.Combine(msvcDir, m.Groups[2].Value.Replace('/', '\\'));
                        Directory.CreateDirectory(Path.GetDirectoryName(o));
                        e.ExtractToFile(o, true);
                        msvcVer = m.Groups[1].Value;
                    }
                File.Delete(f);
            }
            string msiDir = Path.Combine(tmp, "msi");
            Directory.CreateDirectory(msiDir);
            var cabs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var p in msis)
            {
                string f = Path.Combine(msiDir, p.Name);
                get(p, f);
                foreach (Match m in Regex.Matches(Encoding.ASCII.GetString(File.ReadAllBytes(f)), @"[0-9a-f]{32}\.cab")) cabs.Add(m.Value);
            }
            foreach (string c in cabs)
            {
                Item p;
                if (byName.TryGetValue(c, out p)) get(p, Path.Combine(msiDir, c));
            }
            report(0.95, L.T("Extrayendo el Windows SDK"));
            string sdkTmp = Path.Combine(tmp, "x");
            foreach (var p in msis)
            {
                if (cancel()) throw new OperationCanceledException();
                var psi = new ProcessStartInfo("msiexec.exe", "/a \"" + Path.Combine(msiDir, p.Name) + "\" /quiet /qn TARGETDIR=\"" + sdkTmp + "\"") {
                    UseShellExecute = false, CreateNoWindow = true };
                using (var pr = Process.Start(psi))
                {
                    pr.WaitForExit();
                    if (pr.ExitCode != 0) throw new Exception(L.T("msiexec no pudo extraer ") + p.Name + L.T(" (código ") + pr.ExitCode + ").");
                }
            }
            string kits = Path.Combine(sdkTmp, @"Windows Kits\10");
            string ver = Directory.GetDirectories(Path.Combine(kits, "Lib")).Select(d => Path.GetFileName(d))
                             .Where(d => File.Exists(Path.Combine(kits, "Lib", d, @"um\x64\kernel32.lib"))).OrderBy(d => d).LastOrDefault();
            if (ver == null) throw new Exception(L.T("El Windows SDK extraído no tiene kernel32.lib."));
            string sdkDir = Path.Combine(tmp, "sdk");
            foreach (string d in new[] { "ucrt", "um", "shared", "winrt" })
                MoveDir(Path.Combine(kits, "Include", ver, d), Path.Combine(sdkDir, "include", d));
            foreach (string d in new[] { "ucrt", "um" })
                MoveDir(Path.Combine(kits, "Lib", ver, d, "x64"), Path.Combine(sdkDir, "lib", d, "x64"));
            Directory.Delete(msiDir, true);
            Directory.Delete(sdkTmp, true);
            File.WriteAllText(Path.Combine(tmp, "versiones.txt"), "msvc=" + msvcVer + "\nsdk=" + ver + "\n");
            Prune(tmp);
        }
        if (Directory.Exists(dest)) Directory.Delete(dest, true);
        Directory.Move(tmp, dest);
        report(1, L.T("Bibliotecas de Microsoft listas"));
        log(L.T("Bibliotecas de Microsoft en ") + dest);
    }

    // Lo que una compilación /MD de x64 con clang no usa (como herramientas\preparar-herramientas.ps1): los .idl, las
    // proyecciones WinRT (windows.*.h) que no incluyen ni las demás cabeceras de winrt (wrl, inspectable...) ni
    // windows.gaming.input.h (mandos de SDL3), las estáticas de publicación y las de C++/CLI. Las de importación de
    // depuración (msvcrtd, ucrtd...) se quedan: las pide la prueba de LTO de CMake.
    static void Prune(string dir)
    {
        foreach (string f in Directory.GetFiles(dir, "*.idl", SearchOption.AllDirectories)) File.Delete(f);
        string winrt = Path.Combine(dir, @"sdk\include\winrt");
        if (Directory.Exists(winrt))
        {
            var all = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (string f in Directory.GetFiles(winrt, "*.h")) all[Path.GetFileName(f)] = f;
            var pending = new Stack<string>(all.Keys.Where(n => !n.StartsWith("windows.", StringComparison.OrdinalIgnoreCase)));
            pending.Push("windows.gaming.input.h");
            var used = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var include = new Regex(@"^\s*#\s*include\s*[<""]([^>""]+)[>""]", RegexOptions.Multiline);
            while (pending.Count > 0)
            {
                string n = pending.Pop(), path;
                if (used.Contains(n) || !all.TryGetValue(n, out path)) continue;
                used.Add(n);
                foreach (Match m in include.Matches(File.ReadAllText(path)))
                    pending.Push(Path.GetFileName(m.Groups[1].Value));
            }
            foreach (var kv in all)
                if (kv.Key.StartsWith("windows.", StringComparison.OrdinalIgnoreCase) && !used.Contains(kv.Key)) File.Delete(kv.Value);
        }
        var rx = new Regex(@"^(libcmt|libcpmt|libconcrt|libvcruntime|msvcmrt|vccorlib|vcamp|ptrustm|libucrt)", RegexOptions.IgnoreCase);
        foreach (string d in new[] { @"msvc\lib\x64", @"sdk\lib\ucrt\x64" })
        {
            string p = Path.Combine(dir, d);
            if (!Directory.Exists(p)) continue;
            foreach (string f in Directory.GetFiles(p, "*.lib"))
                if (rx.IsMatch(Path.GetFileName(f))) File.Delete(f);
        }
    }

    static void MoveDir(string from, string to)
    {
        if (!Directory.Exists(from)) throw new Exception("Falta " + from + L.T(" en el Windows SDK extraído."));
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        Directory.Move(from, to);
    }
}
