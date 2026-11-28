// Instalador de Garuda Vulkan (Ace Combat 6) sin datos del juego, como el de Blaze (port de AC5).
//
// Lleva dentro (crear-setup.ps1):
//   AC6.Launcher     AC6 Vulkan.exe, con todo el código del port (sin nada del juego).
//   AC6.Kit          zip con las herramientas para compilar (clang, CMake, ninja, Python con numpy/Pillow
//                    y DXC). Las bibliotecas de C++ y del Windows SDK las baja el launcher de Microsoft al
//                    compilar, y las borra al terminar.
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
    public const string Name = "Garuda Vulkan - Ace Combat 6";
    public const string LinkName = "Ace Combat 6 Vulkan";
    public const string Launcher = "AC6 Vulkan.exe";
    public const string Uninstaller = "Desinstalar.exe";
    public const string Kit = "herramientas-compilador";
    public const string RegKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\GarudaVulkanAC6";
    public const long NeedBytes = 9L << 30;   // kit, compilación (2 GB), datos del disco (3 GB) y juego

    public static string Desktop { get { return Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory); } }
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

    // Descargas, Escritorio, Documentos y la raíz de cada disco (poco profundo, unos segundos como mucho).
    public static string Search()
    {
        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        var places = new List<KeyValuePair<string, int>> {
            new KeyValuePair<string, int>(Path.Combine(home, "Downloads"), 2),
            new KeyValuePair<string, int>(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), 2),
            new KeyValuePair<string, int>(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), 2) };
        foreach (var d in DriveInfo.GetDrives())
            try { if (d.DriveType == DriveType.Fixed && d.IsReady) places.Add(new KeyValuePair<string, int>(d.RootDirectory.FullName, 2)); } catch { }
        var watch = Stopwatch.StartNew();
        foreach (var p in places)
        {
            var queue = new Queue<KeyValuePair<string, int>>();
            if (Directory.Exists(p.Key)) queue.Enqueue(p);
            while (queue.Count > 0 && watch.ElapsedMilliseconds < 6000)
            {
                var cur = queue.Dequeue();
                try
                {
                    foreach (string f in Directory.GetFiles(cur.Key, "*.iso")) if (IsAc6(f)) return f;
                    if (cur.Value == 0) continue;
                    foreach (string d in Directory.GetDirectories(cur.Key))
                    {
                        var info = new DirectoryInfo(d);
                        if ((info.Attributes & (FileAttributes.System | FileAttributes.ReparsePoint)) != 0) continue;
                        string n = info.Name.ToLowerInvariant();
                        if (n == "windows" || n.StartsWith("program") || n == "appdata" || n.StartsWith("$")) continue;
                        queue.Enqueue(new KeyValuePair<string, int>(d, cur.Value - 1));
                    }
                }
                catch { }
            }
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
        if (s == null) throw new Exception("Al instalador le falta " + name + ".");
        return s;
    }

    static void Save(string name, string to)
    {
        using (var s = Res(name))
        using (var o = File.Create(to)) s.CopyTo(o);
    }

    public static void Shortcut(string lnk, string target, string dir, string description)
    {
        object shell = null, sc = null;
        try
        {
            shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
            sc = shell.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnk });
            Type t = sc.GetType();
            t.InvokeMember("TargetPath", BindingFlags.SetProperty, null, sc, new object[] { target });
            t.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, sc, new object[] { dir });
            t.InvokeMember("IconLocation", BindingFlags.SetProperty, null, sc, new object[] { target + ",0" });
            t.InvokeMember("Description", BindingFlags.SetProperty, null, sc, new object[] { description });
            t.InvokeMember("Save", BindingFlags.InvokeMethod, null, sc, null);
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
        progress(0.02, "Copiando el launcher (lleva el código del port)");
        string launcher = Path.Combine(dest, Product.Launcher);
        Save("AC6.Launcher", launcher);
        Save("AC6.Desinstalar", Path.Combine(dest, Product.Uninstaller));

        // Herramientas de compilación: se extraen a una carpeta aparte y se cambian de nombre al final (una
        // instalación a medias no deja un kit incompleto que el launcher tome por bueno).
        string kit = Path.Combine(dest, Product.Kit), tmp = kit + ".instalando";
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
                if (!f.StartsWith(top, StringComparison.OrdinalIgnoreCase)) throw new Exception("Ruta no válida: " + e.FullName);
                Directory.CreateDirectory(Path.GetDirectoryName(f));
                using (var i = e.Open())
                using (var o = File.Create(f)) i.CopyTo(o);
                if (++n % 100 == 0) progress(0.1 + 0.8 * n / total, "Instalando las herramientas para compilar (" + n + " de " + total + ")");
            }
        }
        if (Directory.Exists(kit)) Directory.Delete(kit, true);
        Directory.Move(tmp, kit);

        progress(0.92, "Guardando la ISO en la configuración");
        string juego = Path.Combine(dest, "juego");
        Directory.CreateDirectory(juego);
        using (var p = Process.Start(new ProcessStartInfo(launcher, "--fijar-iso \"" + iso + "\"") { UseShellExecute = false, CreateNoWindow = true }))
            p.WaitForExit(30000);

        progress(0.95, "Creando los accesos directos");
        if (desktop) Shortcut(Path.Combine(Product.Desktop, Product.LinkName + ".lnk"), launcher, dest, Product.Name);
        if (startMenu)
        {
            Directory.CreateDirectory(Product.StartMenu);
            Shortcut(Path.Combine(Product.StartMenu, Product.LinkName + ".lnk"), launcher, dest, Product.Name);
            Shortcut(Path.Combine(Product.StartMenu, "Desinstalar.lnk"), Path.Combine(dest, Product.Uninstaller), dest, "Desinstalar " + Product.Name);
        }
        if (register)
        using (var k = Registry.CurrentUser.CreateSubKey(Product.RegKey))
        {
            k.SetValue("DisplayName", Product.Name);
            k.SetValue("DisplayIcon", launcher + ",0");
            k.SetValue("DisplayVersion", Assembly.GetExecutingAssembly().GetName().Version.ToString());
            k.SetValue("Publisher", "Garuda Vulkan (port no oficial)");
            k.SetValue("InstallLocation", dest);
            k.SetValue("UninstallString", "\"" + Path.Combine(dest, Product.Uninstaller) + "\"");
            k.SetValue("NoModify", 1, RegistryValueKind.DWord);
            k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
            long kb = new DirectoryInfo(dest).EnumerateFiles("*", SearchOption.AllDirectories).Sum(f => f.Length) / 1024;
            k.SetValue("EstimatedSize", (int)Math.Min(int.MaxValue, kb), RegistryValueKind.DWord);
        }
        progress(1, "Listo");
    }

    // Borra la instalación (el juego compilado, lo generado desde la ISO y las herramientas), los accesos y la
    // entrada de Programas. Las partidas (Documentos\ac6recomp) y la ISO no se tocan.
    public static void Uninstall(string dest)
    {
        foreach (string lnk in new[] { Path.Combine(Product.Desktop, Product.LinkName + ".lnk") })
            try { File.Delete(lnk); } catch { }
        try { if (Directory.Exists(Product.StartMenu)) Directory.Delete(Product.StartMenu, true); } catch { }
        try { Registry.CurrentUser.DeleteSubKeyTree(Product.RegKey, false); } catch { }
        if (!File.Exists(Path.Combine(dest, Product.Launcher))) return;   // solo una carpeta que sea nuestra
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
    readonly Button bIso, bDir, bNext, bBack;
    readonly CheckBox ckDesktop = new DarkCheckBox { Text = "Acceso directo en el escritorio", Checked = true, AutoSize = true };
    readonly CheckBox ckStart = new DarkCheckBox { Text = "Acceso en el menú Inicio", Checked = true, AutoSize = true };
    readonly CheckBox ckOpen = new DarkCheckBox { Text = "Abrir el launcher al terminar (compila el juego la primera vez)", Checked = true, AutoSize = true };
    readonly ProgressBar bar = new ProgressBar { Maximum = 1000 };
    int page;
    volatile bool cancel, busy;

    public SetupForm()
    {
        Text = "Instalar " + Product.Name;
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
        bIso = Theme.MakeButton("Elegir…", false, 90); bIso.SetBounds(372, 212, 92, 28);
        bDir = Theme.MakeButton("Elegir…", false, 90); bDir.SetBounds(372, 212, 92, 28);
        ckDesktop.Location = new Point(34, 214);
        ckStart.Location = new Point(34, 244);
        ckOpen.Location = new Point(34, 274);
        bar.SetBounds(34, 214, 430, 20);
        bNext = Theme.MakeButton("Siguiente", true, 130); bNext.SetBounds(334, 440, 130, 34);
        bBack = Theme.MakeButton("Atrás", false, 100); bBack.SetBounds(224, 440, 100, 34);
        body.Controls.AddRange(new Control[] { title, text, status, tbIso, tbDir, bIso, bDir, ckDesktop, ckStart, ckOpen, bar, bNext, bBack });
        Theme.Style(body);
        tbIso.BackColor = tbDir.BackColor = Theme.Field;
        tbIso.ForeColor = tbDir.ForeColor = Theme.Ink;
        tbIso.BorderStyle = tbDir.BorderStyle = BorderStyle.FixedSingle;

        bIso.Click += delegate
        {
            using (var d = new OpenFileDialog { Filter = "Imagen de disco (*.iso)|*.iso", Title = "ISO de Ace Combat 6" })
                if (d.ShowDialog(this) == DialogResult.OK) { tbIso.Text = d.FileName; CheckIso(); }
        };
        bDir.Click += delegate
        {
            using (var d = new FolderBrowserDialog { Description = "Carpeta donde instalar el juego" })
                if (d.ShowDialog(this) == DialogResult.OK) { tbDir.Text = Path.Combine(d.SelectedPath, "Ace Combat 6 Vulkan"); CheckDir(); }
        };
        tbDir.TextChanged += delegate { if (page == 1) CheckDir(); };
        bBack.Click += delegate { if (page > 0 && !busy) Show(page - 1); };
        bNext.Click += delegate { Next(); };
        FormClosing += (o, e) =>
        {
            if (!busy) return;
            if (MessageBox.Show(this, "¿Cancelar la instalación?", Text, MessageBoxButtons.YesNo) == DialogResult.Yes) cancel = true;
            e.Cancel = true;
        };
        string drive = DriveInfo.GetDrives().Where(d => { try { return d.DriveType == DriveType.Fixed && d.IsReady; } catch { return false; } })
                                .OrderByDescending(d => d.AvailableFreeSpace).Select(d => d.RootDirectory.FullName).FirstOrDefault() ?? @"C:\";
        tbDir.Text = Path.Combine(drive, "Juegos", "Ace Combat 6 Vulkan");
        Shown += delegate
        {
            Show(0);
            Cursor = Cursors.WaitCursor;
            string found = Iso.Search();
            Cursor = Cursors.Default;
            if (found != null && tbIso.Text.Length == 0) tbIso.Text = found;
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

    void CheckIso()
    {
        string f = tbIso.Text.Trim();
        isoOk = Iso.IsAc6(f);
        status.ForeColor = isoOk ? Theme.Accent2 : Color.FromArgb(255, 190, 90);
        status.Text = f.Length == 0 ? "No se encontró la ISO en esta PC: elígela con «Elegir…»."
                    : isoOk ? "ISO de Ace Combat 6 correcta. No se copia ni se modifica: el juego la lee desde donde está."
                            : "Ese archivo no es una ISO de Ace Combat 6 (Xbox 360).";
        if (page == 0) bNext.Enabled = isoOk;
    }

    void CheckDir()
    {
        string d = tbDir.Text.Trim();
        dirOk = false;
        try
        {
            d = Path.GetFullPath(d);
            bool ours = File.Exists(Path.Combine(d, Product.Launcher));
            bool empty = !Directory.Exists(d) || !Directory.EnumerateFileSystemEntries(d).Any();
            long free = new DriveInfo(Path.GetPathRoot(d)).AvailableFreeSpace;
            if (d.Length > 80) status.Text = "Elige una ruta más corta (la compilación necesita rutas cortas).";
            else if (!empty && !ours) status.Text = "La carpeta no está vacía: elige otra (no se sobrescribe nada tuyo).";
            else if (free < Product.NeedBytes) status.Text = string.Format("Hacen falta unos {0} GB libres (hay {1:0.0} GB).", Product.NeedBytes >> 30, free / 1073741824.0);
            else
            {
                dirOk = true;
                status.Text = (ours ? "Ya está instalado aquí: se actualiza el launcher y las herramientas (el juego y la configuración se conservan). "
                                    : "") + string.Format("Espacio libre: {0:0.0} GB.", free / 1073741824.0);
            }
        }
        catch { status.Text = "Ruta no válida."; }
        status.ForeColor = dirOk ? Theme.Accent2 : Color.FromArgb(255, 190, 90);
        if (page == 1) bNext.Enabled = dirOk;
    }

    void Show(int p)
    {
        page = p;
        foreach (Control c in new Control[] { tbIso, bIso, tbDir, bDir, ckDesktop, ckStart, ckOpen, bar }) c.Visible = false;
        bBack.Visible = p == 1 || p == 2;
        bNext.Enabled = true;
        switch (p)
        {
            case 0:
                title.Text = "Ace Combat 6 · Vulkan";
                text.Text = "Port para PC de Ace Combat 6 con motor Vulkan. Este instalador no lleva nada del juego: " +
                            "hace falta tu propia ISO (Xbox 360, EE. UU.).\n\nLa primera vez que abras el launcher se compila el juego " +
                            "para tu procesador y se generan desde la ISO las texturas HD, la traducción y los shaders. " +
                            "Al terminar se borra todo lo que no hace falta para jugar.";
                tbIso.Visible = bIso.Visible = true;
                bNext.Text = "Siguiente";
                CheckIso();
                break;
            case 1:
                title.Text = "Carpeta de instalación";
                text.Text = "El launcher, las herramientas para compilar (unos 400 MB) y el juego compilado. Durante la primera " +
                            "compilación hacen falta unos 9 GB libres; después ocupa alrededor de 1,5 GB.\n\nTus partidas van a " +
                            "Documentos\\ac6recomp.";
                tbDir.Visible = bDir.Visible = true;
                CheckDir();
                break;
            case 2:
                title.Text = "Listo para instalar";
                text.Text = "ISO: " + tbIso.Text + "\nCarpeta: " + tbDir.Text;
                status.Text = "";
                ckDesktop.Visible = ckStart.Visible = ckOpen.Visible = true;
                bNext.Text = "Instalar";
                break;
            case 3:
                title.Text = "Instalando";
                text.Text = "";
                bar.Visible = true;
                bNext.Text = "Cancelar";
                break;
            case 4:
                title.Text = "Instalado";
                text.Text = "Garuda Vulkan está en " + tbDir.Text + ".\n\nAbre «" + Product.LinkName + "»: la primera vez propone " +
                            "compilar el juego desde tu ISO (tarda un rato) y luego ya puedes pulsar JUGAR.\n\nPara quitarlo: " +
                            "Configuración de Windows > Aplicaciones, o Desinstalar.exe en la carpeta.";
                status.Text = "";
                bNext.Text = "Cerrar";
                break;
        }
        Invalidate();
    }

    void Next()
    {
        if (page == 0 && isoOk) { Show(1); return; }
        if (page == 1 && dirOk) { Show(2); return; }
        if (page == 2) { Install(); return; }
        if (page == 3) { if (MessageBox.Show(this, "¿Cancelar la instalación?", Text, MessageBoxButtons.YesNo) == DialogResult.Yes) cancel = true; return; }
        if (page == 4)
        {
            if (ckOpen.Checked)
                try { Process.Start(new ProcessStartInfo(Path.Combine(Path.GetFullPath(tbDir.Text), Product.Launcher)) { WorkingDirectory = Path.GetFullPath(tbDir.Text) }); }
                catch { }
            Close();
        }
    }

    void Install()
    {
        Show(3);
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
            catch (OperationCanceledException) { error = "Instalación cancelada."; }
            catch (Exception ex) { error = ex.Message; }
            BeginInvoke((Action)delegate
            {
                busy = false;
                if (error == null) { Show(4); return; }
                MessageBox.Show(this, error, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
                Show(2);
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
        if (MessageBox.Show("¿Desinstalar " + Product.Name + " de\n" + dest + "?\n\nSe borra el juego compilado y lo generado desde tu ISO. " +
                            "Tus partidas (Documentos\\ac6recomp) y la ISO no se tocan.", "Desinstalar",
                            MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 1;
        if (Process.GetProcessesByName("Garuda").Length > 0 || Process.GetProcessesByName("AC6 Vulkan").Length > 0)
        {
            MessageBox.Show("Cierra el juego y el launcher antes de desinstalar.", "Desinstalar");
            return 1;
        }
        Installer.Uninstall(dest);
        try { File.Delete(Path.Combine(dest, Product.Uninstaller)); if (!Directory.EnumerateFileSystemEntries(dest).Any()) Directory.Delete(dest); } catch { }
        MessageBox.Show(Product.Name + " se ha desinstalado.", "Desinstalar");
        // Esta copia temporal se borra sola al salir.
        Process.Start(new ProcessStartInfo("cmd.exe", "/c ping -n 3 127.0.0.1 >nul & del \"" + self + "\"") { CreateNoWindow = true, UseShellExecute = false });
        return 0;
#else
        // Pruebas: instala sin ventana, sin accesos directos ni entrada en Programas.
        if (args.Length > 2 && args[0] == "--prueba")
        {
            try { Installer.Run(args[1], args[2], false, false, (f, t) => { }, () => false, false); return 0; }
            catch (Exception e) { Console.Error.WriteLine(e.Message); return 1; }
        }
        Application.Run(new SetupForm());
        return 0;
#endif
    }
}
