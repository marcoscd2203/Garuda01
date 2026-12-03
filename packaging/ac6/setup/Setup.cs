// Instalador de Garuda01 (Ace Combat 6) sin datos del juego, como el de Blaze (port de AC5).
//
// Lleva dentro (crear-setup.ps1):
//   AC6.Launcher     Garuda01.exe (el AC6 Vulkan.exe de build-config.ps1 -Vulkan), con todo el código del port (sin nada del juego).
//   AC6.Kit          zip con las herramientas para compilar (clang, CMake, ninja, Python con numpy/Pillow
//                    y DXC) y llvm-mingw (clang con libc++ y mingw-w64, libre): se compila sin internet ni
//                    bibliotecas de Microsoft.
//   AC6.Desinstalar  Desinstalar.exe (este mismo código con /define:DESINSTALADOR).
// No instala nada del juego: el launcher compila Garuda.exe y genera las texturas HD, la traducción y los
// shaders desde la ISO del jugador la primera vez. La ISO no se copia ni se modifica.
//
// C# 5 / .NET Framework 4.x, con Theme.cs del launcher.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

static class Product
{
    public const string Name = "Garuda01 - Ace Combat 6";
    public const string LinkName = "Ace Combat 6 - Garuda01";
    public const string Launcher = "Garuda01.exe";
    // Nombres de las versiones de antes (hasta v2026.11.29): una actualización o la desinstalación los quita.
    public const string OldLinkName = "Ace Combat 6 Vulkan";
    public const string OldLauncher = "AC6 Vulkan.exe";
    public const string Uninstaller = "Desinstalar.exe";
    public const string Kit = "herramientas-compilador";
    public const string RegKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\GarudaVulkanAC6";
    public const long NeedBytes = 9L << 30;   // kit, compilación (2 GB), datos del disco (3 GB) y juego

    public static string Desktop { get { return Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory); } }
    public static string OldStartMenu
    {
        get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), OldLinkName); }
    }
    public static bool Ours(string dir)
    {
        return File.Exists(Path.Combine(dir, Launcher)) || File.Exists(Path.Combine(dir, OldLauncher));
    }
    public static string StartMenu
    {
        get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), LinkName); }
    }
}

// ---------------------------------------------------------------- ISO
static class Iso
{
    const uint Ac6TitleId = 0x4E4D07D1;

    static uint BE(byte[] b, int o) { return (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]); }

    // Título del default.xex de una ISO de Xbox 360 (0 si no se puede leer). Igual que Launcher.ReadIso.
    public static uint TitleId(string file)
    {
        try
        {
            using (var f = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            {
                Func<long, int, byte[]> rd = (o, n) =>
                {
                    var buf = new byte[n];
                    f.Seek(o, SeekOrigin.Begin);
                    int got = 0, k;
                    while (got < n && (k = f.Read(buf, got, n - got)) > 0) got += k;
                    return got == n ? buf : null;
                };
                long baseOff = -1;
                foreach (long b in new long[] { 0xFD90000, 0x2080000, 0, 0x18300000 })
                {
                    var m = rd(b + 0x10000, 20);
                    if (m != null && Encoding.ASCII.GetString(m) == "MICROSOFT*XBOX*MEDIA") { baseOff = b; break; }
                }
                if (baseOff < 0) return 0;
                var hdr = rd(baseOff + 0x10000 + 20, 8);
                uint rootSec = BitConverter.ToUInt32(hdr, 0), rootLen = BitConverter.ToUInt32(hdr, 4);
                if (rootLen == 0 || rootLen > 4 << 20) return 0;
                var dir = rd(baseOff + (long)rootSec * 2048, (int)rootLen);
                if (dir == null) return 0;
                long xexSec = -1;
                var todo = new Stack<int>();
                var seen = new HashSet<int>();
                todo.Push(0);
                while (todo.Count > 0 && xexSec < 0)
                {
                    int o = todo.Pop();
                    if (o + 14 > dir.Length || !seen.Add(o)) continue;
                    int l = BitConverter.ToUInt16(dir, o), r = BitConverter.ToUInt16(dir, o + 2), nl = dir[o + 13];
                    if (l == 0xFFFF) continue;
                    if (o + 14 + nl <= dir.Length &&
                        string.Equals(Encoding.ASCII.GetString(dir, o + 14, nl), "default.xex", StringComparison.OrdinalIgnoreCase))
                        xexSec = BitConverter.ToUInt32(dir, o + 4);
                    if (l != 0) todo.Push(l * 4);
                    if (r != 0) todo.Push(r * 4);
                }
                if (xexSec < 0) return 0;
                var x = rd(baseOff + xexSec * 2048, 0x3000);
                if (x == null || Encoding.ASCII.GetString(x, 0, 4) != "XEX2") return 0;
                uint count = BE(x, 0x14);
                for (int i = 0; i < count && i < 64; i++)
                {
                    int e = 0x18 + i * 8;
                    if (e + 8 > x.Length) break;
                    uint key = BE(x, e), val = BE(x, e + 4);
                    if (key == 0x00040006 && val + 16 <= x.Length) return BE(x, (int)val + 12);
                }
            }
        }
        catch { }
        return 0;
    }

    public static bool IsAc6(string file) { return File.Exists(file) && TitleId(file) == Ac6TitleId; }

    // Búsqueda a fondo («Buscar en la PC»): todos los discos internos y USB, carpeta por carpeta, hasta encontrarla
    // o que se pida parar. Solo se abren los .iso de más de 1 GB (la de AC6 ocupa ~7 GB). progress recibe la carpeta.
    public static string SearchAll(Action<string> progress, Func<bool> stop)
    {
        var drives = new List<string>();
        foreach (var d in DriveInfo.GetDrives())
            try { if ((d.DriveType == DriveType.Fixed || d.DriveType == DriveType.Removable) && d.IsReady) drives.Add(d.RootDirectory.FullName); } catch { }
        // Por niveles y en todos los discos a la vez (primero las carpetas del usuario): una ISO cerca de la raíz de
        // cualquier disco sale enseguida, sin recorrer antes otro disco entero.
        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        var cola = new Queue<string>();
        foreach (string r in new[] { Path.Combine(home, "Downloads"), Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
                                     Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments) }.Concat(drives))
            if (Directory.Exists(r)) cola.Enqueue(r);
        var vistas = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        while (cola.Count > 0)
        {
            if (stop()) return null;
            string cur = cola.Dequeue();
            if (!vistas.Add(cur.TrimEnd('\\'))) continue;
            progress(cur);
            try
            {
                foreach (var f in new DirectoryInfo(cur).EnumerateFiles("*.iso"))
                    if (f.Length > (1L << 30) && IsAc6(f.FullName)) return f.FullName;
                foreach (var info in new DirectoryInfo(cur).EnumerateDirectories())
                {
                    if ((info.Attributes & (FileAttributes.System | FileAttributes.ReparsePoint)) != 0) continue;
                    string n = info.Name.ToLowerInvariant();
                    if (n == "windows" || n.StartsWith("$") || n == "system volume information" || n == "programdata" ||
                        n == "node_modules" || n == ".git" || n == "winsxs") continue;
                    cola.Enqueue(info.FullName);
                }
            }
            catch { }
        }
        return null;
    }
}

// ---------------------------------------------------------------- instalación
static class Installer
{
    static Stream Res(string name)
    {
        var s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        if (s == null) throw new Exception(L.T("Al instalador le falta ") + name + ".");
        return s;
    }

    static void Save(string name, string to)
    {
        using (var s = Res(name))
        using (var o = File.Create(to)) s.CopyTo(o);
    }

    [DllImport("shell32.dll")] static extern void SHChangeNotify(int eventId, uint flags, IntPtr item1, IntPtr item2);

    public static void Shortcut(string lnk, string target, string dir, string description, string icon = null)
    {
        object shell = null, sc = null;
        try
        {
            shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
            sc = shell.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnk });
            Type t = sc.GetType();
            t.InvokeMember("TargetPath", BindingFlags.SetProperty, null, sc, new object[] { target });
            t.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, sc, new object[] { dir });
            t.InvokeMember("IconLocation", BindingFlags.SetProperty, null, sc, new object[] { (icon ?? target) + ",0" });
            t.InvokeMember("Description", BindingFlags.SetProperty, null, sc, new object[] { description });
            t.InvokeMember("Save", BindingFlags.InvokeMethod, null, sc, null);
            SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);   // Windows recarga los iconos
        }
        finally
        {
            if (sc != null) Marshal.FinalReleaseComObject(sc);
            if (shell != null) Marshal.FinalReleaseComObject(shell);
        }
    }

    public static void Run(string dest, string iso, bool desktop, bool startMenu, Action<double, string> progress, Func<bool> cancel,
                           bool register = true)
    {
        Directory.CreateDirectory(dest);
        progress(0.02, L.T("Copiando el launcher (lleva el código del port)"));
        string launcher = Path.Combine(dest, Product.Launcher);
        Save("AC6.Launcher", launcher);
        RemoveOldNames(dest);
        Save("AC6.Desinstalar", Path.Combine(dest, Product.Uninstaller));
        // Icono en HD (16 a 256 px, con el arte del juego) para los accesos directos.
        string icon = Path.Combine(dest, Product.LinkName + ".ico");
        Save("AC6.Icono", icon);

        // Herramientas de compilación: se extraen a una carpeta aparte y se cambian de nombre al final (una
        // instalación a medias no deja un kit incompleto que el launcher tome por bueno). Van dentro de la carpeta
        // del juego («juego\herramientas-compilador»); la de versiones anteriores, junto al launcher, se borra.
        Directory.CreateDirectory(Path.Combine(dest, "juego"));
        string viejoKit = Path.Combine(dest, Product.Kit);
        try
        {
            if (Directory.Exists(viejoKit))
            {
                if ((File.GetAttributes(viejoKit) & FileAttributes.ReparsePoint) != 0) Directory.Delete(viejoKit, false);
                else Directory.Delete(viejoKit, true);
            }
        }
        catch { }
        string kit = Path.Combine(dest, "juego", Product.Kit), tmp = kit + ".instalando";
        if (Directory.Exists(tmp)) Directory.Delete(tmp, true);
        string top = Path.GetFullPath(tmp).TrimEnd('\\') + "\\";
        using (var s = Res("AC6.Kit"))
        using (var z = new ZipArchive(s, ZipArchiveMode.Read))
        {
            int n = 0, total = z.Entries.Count;
            foreach (var e in z.Entries)
            {
                if (cancel()) throw new OperationCanceledException();
                if (e.FullName.EndsWith("/")) continue;
                string f = Path.GetFullPath(Path.Combine(tmp, e.FullName.Replace('/', '\\')));
                if (!f.StartsWith(top, StringComparison.OrdinalIgnoreCase)) throw new Exception(L.T("Ruta no válida: ") + e.FullName);
                Directory.CreateDirectory(Path.GetDirectoryName(f));
                using (var i = e.Open())
                using (var o = File.Create(f)) i.CopyTo(o);
                if (++n % 100 == 0) progress(0.1 + 0.8 * n / total, L.T("Instalando las herramientas para compilar (") + n + L.T(" de ") + total + ")");
            }
        }
        if (Directory.Exists(kit)) Directory.Delete(kit, true);
        Directory.Move(tmp, kit);

        progress(0.92, L.T("Guardando la ISO en la configuración"));
        string juego = Path.Combine(dest, "juego");
        Directory.CreateDirectory(juego);
        using (var p = Process.Start(new ProcessStartInfo(launcher, "--fijar-iso \"" + iso + "\" --idioma " + (L.En ? "en" : "es")) { UseShellExecute = false, CreateNoWindow = true }))
            p.WaitForExit(30000);

        progress(0.95, L.T("Creando los accesos directos"));
        if (desktop) Shortcut(Path.Combine(Product.Desktop, Product.LinkName + ".lnk"), launcher, dest, Product.Name, icon);
        if (startMenu)
        {
            Directory.CreateDirectory(Product.StartMenu);
            Shortcut(Path.Combine(Product.StartMenu, Product.LinkName + ".lnk"), launcher, dest, Product.Name, icon);
            Shortcut(Path.Combine(Product.StartMenu, L.T("Desinstalar") + ".lnk"), Path.Combine(dest, Product.Uninstaller), dest, L.T("Desinstalar") + " " + Product.Name);
        }
        if (register)
        using (var k = Registry.CurrentUser.CreateSubKey(Product.RegKey))
        {
            k.SetValue("DisplayName", Product.Name);
            k.SetValue("DisplayIcon", launcher + ",0");
            k.SetValue("DisplayVersion", Assembly.GetExecutingAssembly().GetName().Version.ToString());
            k.SetValue("Publisher", L.T("Garuda01 (port no oficial)"));
            k.SetValue("InstallLocation", dest);
            k.SetValue("UninstallString", "\"" + Path.Combine(dest, Product.Uninstaller) + "\"");
            k.SetValue("NoModify", 1, RegistryValueKind.DWord);
            k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
            long kb = new DirectoryInfo(dest).EnumerateFiles("*", SearchOption.AllDirectories).Sum(f => f.Length) / 1024;
            k.SetValue("EstimatedSize", (int)Math.Min(int.MaxValue, kb), RegistryValueKind.DWord);
        }
        progress(1, L.T("Listo"));
    }

    // Borra la instalación (el juego compilado, lo generado desde la ISO y las herramientas), los accesos y la
    // entrada de Programas. Las partidas (Documentos\ac6recomp) y la ISO no se tocan.
    // Lo que dejaba una versión anterior con los nombres de antes (launcher, icono y accesos directos).
    static void RemoveOldNames(string dest)
    {
        foreach (string f in new[] { Path.Combine(dest, Product.OldLauncher), Path.Combine(dest, Product.OldLinkName + ".ico"),
                                     Path.Combine(Product.Desktop, Product.OldLinkName + ".lnk") })
            try { if (File.Exists(f)) File.Delete(f); } catch { }
        try { if (Directory.Exists(Product.OldStartMenu)) Directory.Delete(Product.OldStartMenu, true); } catch { }
    }

    public static void Uninstall(string dest)
    {
        foreach (string lnk in new[] { Path.Combine(Product.Desktop, Product.LinkName + ".lnk"),
                                       Path.Combine(Product.Desktop, Product.LinkName + " (Jugar).lnk"),   // acceso directo al juego del launcher
                                       Path.Combine(Product.Desktop, Product.LinkName + " (Play).lnk") })
            try { File.Delete(lnk); } catch { }
        try { if (Directory.Exists(Product.StartMenu)) Directory.Delete(Product.StartMenu, true); } catch { }
        try { Registry.CurrentUser.DeleteSubKeyTree(Product.RegKey, false); } catch { }
        if (!Product.Ours(dest)) return;   // solo una carpeta que sea nuestra
        RemoveOldNames(dest);
        foreach (string e in Directory.GetFileSystemEntries(dest))
        {
            if (string.Equals(Path.GetFileName(e), Product.Uninstaller, StringComparison.OrdinalIgnoreCase)) continue;
            try
            {
                if (Directory.Exists(e)) Directory.Delete(e, true);
                else File.Delete(e);
            }
            catch { }
        }
    }
}

// ---------------------------------------------------------------- ventana
class SetupForm : Form
{
    readonly Image art;
    readonly Panel body = new Panel();
    readonly Label title = new Label(), text = new Label(), status = new Label();
    readonly TextBox tbIso = new TextBox(), tbDir = new TextBox();
    readonly Button bIso, bDir, bNext, bBack, bSearch;
    volatile bool searching, stopSearch;
    readonly CheckBox ckDesktop = new DarkCheckBox { Checked = true, AutoSize = true };
    readonly CheckBox ckStart = new DarkCheckBox { Checked = true, AutoSize = true };
    readonly CheckBox ckOpen = new DarkCheckBox { Checked = true, AutoSize = true };
    readonly CheckBox ckSteam = new DarkCheckBox { Checked = true, AutoSize = true };

    // Steam instalado (con alguna cuenta): se ofrece añadir el juego a su biblioteca.
    static bool SteamInstalled()
    {
        try
        {
            using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
            {
                string p = k == null ? null : k.GetValue("SteamPath") as string;
                return !string.IsNullOrEmpty(p) && Directory.Exists(Path.Combine(p.Replace('/', '\\'), "userdata"));
            }
        }
        catch { return false; }
    }
    // Idioma del juego, del launcher y de este asistente (inglés, o español con la traducción propia).
    readonly RadioButton rbEn = new RadioButton { Text = "English", AutoSize = true };
    readonly RadioButton rbEs = new RadioButton { Text = "Español", AutoSize = true };
    readonly ProgressBar bar = new ProgressBar { Maximum = 1000 };
    int page;
    volatile bool cancel, busy;

    public SetupForm()
    {
        L.En = !L.SystemIsSpanish;
        Font = Theme.Body;
        BackColor = Theme.Base;
        ForeColor = Theme.Ink;
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(820, 500);
        DoubleBuffered = true;
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("AC6.Background.png"))
            if (s != null) art = Image.FromStream(s);

        body.SetBounds(0, 0, 500, 500);
        body.BackColor = Theme.Base;
        Controls.Add(body);
        title.SetBounds(32, 34, 440, 40);
        title.Font = Theme.Title;
        text.SetBounds(34, 84, 430, 120);
        text.ForeColor = Theme.Muted;
        status.SetBounds(34, 300, 430, 60);
        status.ForeColor = Theme.Accent2;
        tbIso.SetBounds(34, 214, 330, 24);
        tbDir.SetBounds(34, 214, 330, 24);
        bIso = Theme.MakeButton(L.T("Elegir…"), false, 90); bIso.SetBounds(372, 212, 92, 28);
        bSearch = Theme.MakeButton(L.T("Buscar en la PC"), false, 170); bSearch.SetBounds(34, 248, 170, 30);
        bDir = Theme.MakeButton(L.T("Elegir…"), false, 90); bDir.SetBounds(372, 212, 92, 28);
        ckDesktop.Location = new Point(34, 214);
        ckStart.Location = new Point(34, 244);
        ckOpen.Location = new Point(34, 274);
        ckSteam.Location = new Point(34, 304);
        rbEn.Location = new Point(34, 214);
        rbEs.Location = new Point(34, 248);
        rbEn.Font = rbEs.Font = new Font(Theme.Body.FontFamily, 11f);
        rbEn.Checked = L.En; rbEs.Checked = !L.En;
        bar.SetBounds(34, 214, 430, 20);
        bNext = Theme.MakeButton(L.T("Siguiente"), true, 130); bNext.SetBounds(334, 440, 130, 34);
        bBack = Theme.MakeButton(L.T("Atrás"), false, 100); bBack.SetBounds(224, 440, 100, 34);
        body.Controls.AddRange(new Control[] { title, text, status, tbIso, tbDir, bIso, bDir, bSearch, ckDesktop, ckStart, ckOpen, ckSteam, rbEn, rbEs, bar, bNext, bBack });
        Theme.Style(body);
        rbEn.ForeColor = rbEs.ForeColor = Theme.Ink;
        rbEn.BackColor = rbEs.BackColor = Theme.Base;
        EventHandler lang = delegate { if (rbEn.Checked == L.En) return; L.En = rbEn.Checked; Show(page); };
        rbEn.CheckedChanged += lang;
        rbEs.CheckedChanged += lang;
        tbIso.BackColor = tbDir.BackColor = Theme.Field;
        tbIso.ForeColor = tbDir.ForeColor = Theme.Ink;
        tbIso.BorderStyle = tbDir.BorderStyle = BorderStyle.FixedSingle;

        bSearch.Click += delegate { SearchIso(); };
        bIso.Click += delegate
        {
            using (var d = new OpenFileDialog { Filter = L.T("Imagen de disco (*.iso)|*.iso"), Title = L.T("ISO de Ace Combat 6") })
                if (d.ShowDialog(this) == DialogResult.OK) { tbIso.Text = d.FileName; CheckIso(); }
        };
        bDir.Click += delegate
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Carpeta donde instalar el juego") })
                if (d.ShowDialog(this) == DialogResult.OK) { tbDir.Text = Path.Combine(d.SelectedPath, "Garuda01"); CheckDir(); }
        };
        tbDir.TextChanged += delegate { if (page == 2) CheckDir(); };
        bBack.Click += delegate { if (page > 0 && !busy) Show(page - 1); };
        bNext.Click += delegate { Next(); };
        FormClosing += (o, e) =>
        {
            if (!busy) return;
            if (MessageBox.Show(this, L.T("¿Cancelar la instalación?"), Text, MessageBoxButtons.YesNo) == DialogResult.Yes) cancel = true;
            e.Cancel = true;
        };
        string drive = DriveInfo.GetDrives().Where(d => { try { return d.DriveType == DriveType.Fixed && d.IsReady; } catch { return false; } })
                                .OrderByDescending(d => d.AvailableFreeSpace).Select(d => d.RootDirectory.FullName).FirstOrDefault() ?? @"C:\";
        tbDir.Text = Path.Combine(drive, L.T("Juegos"), "Garuda01");
        Shown += delegate
        {
            // El cuadro de la ISO empieza vacío: se rellena con «Buscar en la PC» o «Elegir…».
            Show(0);
            CheckIso();
        };
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        if (art == null) return;
        // El arte a la derecha (el lado izquierdo del fondo es oscuro y liso).
        var dst = new Rectangle(500, 0, ClientSize.Width - 500, ClientSize.Height);
        float scale = Math.Max((float)dst.Width / (art.Width * 0.45f), (float)dst.Height / art.Height);
        float w = dst.Width / scale, h = dst.Height / scale;
        e.Graphics.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
        e.Graphics.DrawImage(art, dst, new RectangleF(art.Width - w, (art.Height - h) / 2, w, h), GraphicsUnit.Pixel);
    }

    bool isoOk, dirOk;

    // «Buscar en la PC» (otra vez: «Detener»): recorre todos los discos en segundo plano.
    void SearchIso()
    {
        if (searching) { stopSearch = true; return; }
        searching = true;
        stopSearch = false;
        bSearch.Text = L.T("Detener");
        bIso.Enabled = bNext.Enabled = false;
        status.ForeColor = Theme.Muted;
        status.Text = L.T("Buscando la ISO de Ace Combat 6…");
        Cursor = Cursors.AppStarting;
        var reloj = Stopwatch.StartNew();
        long ultimo = 0;
        var th = new System.Threading.Thread(() =>
        {
            string found = Iso.SearchAll(dir =>
            {
                if (reloj.ElapsedMilliseconds - ultimo < 150) return;
                ultimo = reloj.ElapsedMilliseconds;
                string corta = dir.Length > 60 ? dir.Substring(0, 22) + "…" + dir.Substring(dir.Length - 36) : dir;
                try { BeginInvoke((Action)delegate { if (searching && !stopSearch && page == 1) status.Text = L.T("Buscando en ") + corta; }); } catch { }
            }, () => stopSearch || IsDisposed);
            try
            {
                BeginInvoke((Action)delegate
                {
                    searching = false;
                    Cursor = Cursors.Default;
                    bSearch.Text = L.T("Buscar en la PC");
                    bIso.Enabled = true;
                    if (found != null) tbIso.Text = found;
                    // Si ya se cambió de página (eso detiene la búsqueda), no tocar el estado de la otra página.
                    if (page != 1) return;
                    CheckIso();
                    if (found != null) return;
                    status.ForeColor = Color.FromArgb(255, 190, 90);
                    status.Text = stopSearch ? L.T("Búsqueda detenida. Elige la ISO con «Elegir…».")
                                             : L.T("No hay ninguna ISO de Ace Combat 6 en esta PC (discos internos y USB). Elígela con «Elegir…».");
                });
            }
            catch { }
        }) { IsBackground = true };
        th.Start();
    }

    void CheckIso()
    {
        string f = tbIso.Text.Trim();
        isoOk = Iso.IsAc6(f);
        status.ForeColor = isoOk ? Theme.Accent2 : f.Length == 0 ? Theme.Muted : Color.FromArgb(255, 190, 90);
        status.Text = f.Length == 0 ? L.T("Busca tu ISO de Ace Combat 6 con «Buscar en la PC» o elígela con «Elegir…».")
                    : isoOk ? L.T("ISO de Ace Combat 6 correcta. No se copia ni se modifica: el juego la lee desde donde está.")
                            : L.T("Ese archivo no es una ISO de Ace Combat 6 (Xbox 360).");
        if (page == 1) bNext.Enabled = isoOk;
    }

    void CheckDir()
    {
        string d = tbDir.Text.Trim();
        dirOk = false;
        try
        {
            d = Path.GetFullPath(d);
            bool ours = Product.Ours(d);
            bool empty = !Directory.Exists(d) || !Directory.EnumerateFileSystemEntries(d).Any();
            long free = new DriveInfo(Path.GetPathRoot(d)).AvailableFreeSpace;
            if (d.Length > 80) status.Text = L.T("Elige una ruta más corta (la compilación necesita rutas cortas).");
            else if (!empty && !ours) status.Text = L.T("La carpeta no está vacía: elige otra (no se sobrescribe nada tuyo).");
            else if (free < Product.NeedBytes) status.Text = string.Format(L.T("Hacen falta unos {0} GB libres (hay {1:0.0} GB)."), Product.NeedBytes >> 30, free / 1073741824.0);
            else
            {
                dirOk = true;
                status.Text = (ours ? L.T("Ya está instalado aquí: se actualiza el launcher y las herramientas (el juego y la configuración se conservan). ")
                                    : "") + string.Format(L.T("Espacio libre: {0:0.0} GB."), free / 1073741824.0);
            }
        }
        catch { status.Text = L.T("Ruta no válida."); }
        status.ForeColor = dirOk ? Theme.Accent2 : Color.FromArgb(255, 190, 90);
        if (page == 2) bNext.Enabled = dirOk;
    }

    void Show(int p)
    {
        page = p;
        foreach (Control c in new Control[] { tbIso, bIso, bSearch, tbDir, bDir, ckDesktop, ckStart, ckOpen, ckSteam, rbEn, rbEs, bar }) c.Visible = false;
        stopSearch = true;   // cambiar de página detiene la búsqueda
        bBack.Visible = p >= 1 && p <= 3;
        bNext.Enabled = true;
        // Textos fijos, en el idioma elegido en la primera página.
        Text = L.T("Instalar ") + Product.Name;
        ckDesktop.Text = L.T("Acceso directo en el escritorio");
        ckStart.Text = L.T("Acceso en el menú Inicio");
        ckOpen.Text = L.T("Preparar el juego al terminar (compila para esta PC y pregunta si entrar)");
        ckSteam.Text = L.T("Añadir el juego a la biblioteca de Steam, con su portada");
        bIso.Text = bDir.Text = L.T("Elegir…");
        if (!searching) bSearch.Text = L.T("Buscar en la PC");
        bBack.Text = L.T("Atrás");
        bNext.Text = L.T("Siguiente");
        status.Text = "";
        switch (p)
        {
            case 0:
                title.Text = "Idioma · Language";
                text.Text = L.T("Elige el idioma del juego, del launcher y de este instalador. En español, la traducción propia al español neutro se genera desde tu ISO al compilar.");
                rbEn.Visible = rbEs.Visible = true;
                break;
            case 1:
                title.Text = "Ace Combat 6 · Garuda01";
                text.Text = L.T("Port para PC de Ace Combat 6. Este instalador no lleva nada del juego: ") +
                            L.T("hace falta tu propia ISO (Xbox 360, EE. UU.).\n\nLa primera vez que abras el launcher se compila el juego ") +
                            L.T("para tu procesador y se generan desde la ISO las texturas HD, la traducción y los shaders. ") +
                            L.T("Al terminar se borra todo lo que no hace falta para jugar.");
                tbIso.Visible = bIso.Visible = bSearch.Visible = true;
                CheckIso();
                break;
            case 2:
                title.Text = L.T("Carpeta de instalación");
                text.Text = L.T("El launcher, las herramientas para compilar (unos 400 MB) y el juego compilado. Durante la primera ") +
                            L.T("compilación hacen falta unos 9 GB libres; después ocupa alrededor de 1,5 GB.\n\nTus partidas van a ") +
                            L.T("Documentos\\ac6recomp.");
                tbDir.Visible = bDir.Visible = true;
                CheckDir();
                break;
            case 3:
                title.Text = L.T("Listo para instalar");
                text.Text = "ISO: " + tbIso.Text + L.T("\nCarpeta: ") + tbDir.Text;
                ckDesktop.Visible = ckStart.Visible = ckOpen.Visible = true;
                ckSteam.Visible = SteamInstalled();
                if (!ckSteam.Visible) ckSteam.Checked = false;
                bNext.Text = L.T("Instalar");
                break;
            case 4:
                title.Text = L.T("Instalando");
                text.Text = "";
                bar.Visible = true;
                bNext.Text = L.T("Cancelar");
                break;
            case 5:
                title.Text = L.T("Instalado");
                text.Text = L.T("Garuda01 está en ") + tbDir.Text + L.T(".\n\nAbre «") + Product.LinkName + L.T("»: la primera vez propone ") +
                            L.T("compilar el juego desde tu ISO (tarda un rato) y luego ya puedes pulsar JUGAR.\n\nPara quitarlo: ") +
                            L.T("Configuración de Windows > Aplicaciones, o Desinstalar.exe en la carpeta.");
                bNext.Text = L.T("Cerrar");
                break;
        }
        Invalidate();
    }

    void Next()
    {
        if (page == 0) { Show(1); return; }
        if (page == 1 && isoOk) { Show(2); return; }
        if (page == 2 && dirOk) { Show(3); return; }
        if (page == 3) { Install(); return; }
        if (page == 4) { if (MessageBox.Show(this, L.T("¿Cancelar la instalación?"), Text, MessageBoxButtons.YesNo) == DialogResult.Yes) cancel = true; return; }
        if (page == 5)
        {
            string launcher = Path.Combine(Path.GetFullPath(tbDir.Text), Product.Launcher);
            if (ckSteam.Checked)
                try
                {
                    using (var p = Process.Start(new ProcessStartInfo(launcher, "--steam") { WorkingDirectory = Path.GetFullPath(tbDir.Text) }))
                        p.WaitForExit();
                }
                catch { }
            if (ckOpen.Checked)
                try { Process.Start(new ProcessStartInfo(Path.Combine(Path.GetFullPath(tbDir.Text), Product.Launcher), "--primera-vez") { WorkingDirectory = Path.GetFullPath(tbDir.Text) }); }
                catch { }
            Close();
        }
    }

    void Install()
    {
        Show(4);
        busy = true;
        string dest = Path.GetFullPath(tbDir.Text.Trim()), iso = tbIso.Text.Trim();
        bool desk = ckDesktop.Checked, start = ckStart.Checked;
        var th = new Thread(() =>
        {
            string error = null;
            try
            {
                Installer.Run(dest, iso, desk, start,
                              (f, s) => BeginInvoke((Action)delegate { bar.Value = (int)(Math.Min(1, f) * 1000); status.Text = s; }),
                              () => cancel);
            }
            catch (OperationCanceledException) { error = L.T("Instalación cancelada."); }
            catch (Exception ex) { error = ex.Message; }
            BeginInvoke((Action)delegate
            {
                busy = false;
                if (error == null) { Show(5); return; }
                MessageBox.Show(this, error, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
                Show(3);
            });
        }) { IsBackground = true };
        th.Start();
    }
}

static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
#if DESINSTALADOR
        // Se copia a %TEMP% y se ejecuta desde allí, para poder borrar la carpeta en la que estaba.
        string self = Application.ExecutablePath;
        string dest = args.Length > 1 && args[0] == "--desde" ? args[1] : Path.GetDirectoryName(self);
        if (args.Length == 0)
        {
            string tmp = Path.Combine(Path.GetTempPath(), "ac6-desinstalar.exe");
            File.Copy(self, tmp, true);
            Process.Start(tmp, "--desde \"" + dest + "\"");
            return 0;
        }
        // Idioma: el del juego instalado (español neutro o texto español del disco), o el de Windows.
        L.En = !L.SystemIsSpanish;
        try
        {
            string toml = Path.Combine(dest, "juego", "ac6recomp.toml");
            if (File.Exists(toml))
            {
                long ul = 1; string disc = "";
                foreach (string line in File.ReadAllLines(toml))
                {
                    string[] kv = line.Split(new[] { '=' }, 2);
                    if (kv.Length < 2) continue;
                    string k = kv[0].Trim(), v = kv[1].Split('#')[0].Trim().Trim('"');
                    if (k == "user_language") long.TryParse(v, out ul);
                    if (k == "ac6_disc_text_language") disc = v;
                }
                L.En = !L.SpanishFor(ul, disc);
            }
        }
        catch { }
        if (MessageBox.Show(L.T("¿Desinstalar ") + Product.Name + " de\n" + dest + L.T("?\n\nSe borra el juego compilado y lo generado desde tu ISO. ") +
                            L.T("Tus partidas (Documentos\\ac6recomp) y la ISO no se tocan."), L.T("Desinstalar"),
                            MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 1;
        if (Process.GetProcessesByName("Garuda").Length > 0 || Process.GetProcessesByName("Garuda01").Length > 0 ||
            Process.GetProcessesByName("AC6 Vulkan").Length > 0)
        {
            MessageBox.Show(L.T("Cierra el juego y el launcher antes de desinstalar."), L.T("Desinstalar"));
            return 1;
        }
        Installer.Uninstall(dest);
        try { File.Delete(Path.Combine(dest, Product.Uninstaller)); if (!Directory.EnumerateFileSystemEntries(dest).Any()) Directory.Delete(dest); } catch { }
        MessageBox.Show(Product.Name + L.T(" se ha desinstalado."), L.T("Desinstalar"));
        // Esta copia temporal se borra sola al salir.
        Process.Start(new ProcessStartInfo("cmd.exe", "/c ping -n 3 127.0.0.1 >nul & del \"" + self + "\"") { CreateNoWindow = true, UseShellExecute = false });
        return 0;
#else
        // Pruebas: instala sin ventana, sin accesos directos ni entrada en Programas: --prueba <carpeta> <iso> [es|en].
        if (args.Length > 2 && args[0] == "--prueba")
        {
            L.En = !(args.Length > 3 ? args[3] == "es" : L.SystemIsSpanish);
            try { Installer.Run(args[1], args[2], false, false, (f, t) => { }, () => false, false); return 0; }
            catch (Exception e) { Console.Error.WriteLine(e.Message); return 1; }
        }
        Application.Run(new SetupForm());
        return 0;
#endif
    }
}
