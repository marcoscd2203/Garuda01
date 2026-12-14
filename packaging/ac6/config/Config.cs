// AC6Recomp -- "Configurar AC6.exe".
// Edita ac6recomp.toml (el mismo archivo que escribe el menú F4 del juego) y
// ac6_input.toml (teclado y ratón), y arranca Garuda.exe. Diseño y tema de
// Blaze (port de AC5). C# 5 / .NET Framework 4.x: ver build-config.ps1.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("AC6Recomp - Ace Combat 6")]
[assembly: System.Reflection.AssemblyProduct("AC6Recomp (Ace Combat 6 PC port)")]

// ---------------------------------------------------------------- archivo TOML
// Editor por líneas: conserva comentarios y claves desconocidas. El runtime lee
// claves sueltas (`clave = valor`); una línea mal escrita invalida todo el
// archivo, así que las cadenas se escriben siempre escapadas y con barras '/'.
class Toml
{
    readonly string path;
    public readonly List<string> Lines = new List<string>();
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    public Toml(string path)
    {
        this.path = path;
        if (File.Exists(path)) Lines.AddRange(File.ReadAllLines(path));
    }

    // Contenido inicial (archivo que aún no existe, o solo en memoria con path = null)
    public Toml(string path, string content)
    {
        this.path = path;
        Lines.AddRange(content.Replace("\r\n", "\n").TrimEnd('\n').Split('\n'));
    }

    Toml(string path, IEnumerable<string> lines) { this.path = path; Lines.AddRange(lines); }

    // Copia en memoria (mismo archivo de destino).
    public Toml Copy() { return new Toml(path, Lines); }

    public string Text { get { return string.Join("\n", Lines); } }

    // Claves de la raíz (antes de la primera sección) con su valor tal cual.
    public Dictionary<string, string> Root()
    {
        var d = new Dictionary<string, string>();
        foreach (string l in Lines)
        {
            if (l.Trim().StartsWith("[")) break;
            string k = KeyOf(l);
            if (k != null) d[k] = ValueOf(l);
        }
        return d;
    }

    public bool Exists { get { return path != null && File.Exists(path); } }

    // Rango de líneas de una sección ("" = antes de la primera sección).
    void Range(string section, out int start, out int end)
    {
        start = -1; end = Lines.Count;
        if (section == "") start = 0;
        for (int i = 0; i < Lines.Count; i++)
        {
            string t = Lines[i].Trim();
            if (!t.StartsWith("[")) continue;
            if (start >= 0) { end = i; return; }
            if (t == "[" + section + "]") start = i + 1;
        }
    }

    static string KeyOf(string line)
    {
        string t = line.Trim();
        if (t.Length == 0 || t[0] == '#' || t[0] == '[') return null;
        int eq = t.IndexOf('=');
        return eq <= 0 ? null : t.Substring(0, eq).Trim();
    }

    static string ValueOf(string line)
    {
        string v = line.Substring(line.IndexOf('=') + 1).Trim();
        // quita un comentario final fuera de comillas
        bool q = false;
        for (int i = 0; i < v.Length; i++)
        {
            if (v[i] == '"' && (i == 0 || v[i - 1] != '\\')) q = !q;
            if (v[i] == '#' && !q) { v = v.Substring(0, i).Trim(); break; }
        }
        return v;
    }

    public string Raw(string key, string section = "")
    {
        int s, e; Range(section, out s, out e);
        if (s < 0) return null;
        for (int i = s; i < e; i++) if (KeyOf(Lines[i]) == key) return ValueOf(Lines[i]);
        return null;
    }

    public bool Has(string key, string section = "") { return Raw(key, section) != null; }

    public void SetRaw(string key, string value, string section = "")
    {
        int s, e; Range(section, out s, out e);
        if (s < 0)
        {   // sección nueva al final
            Lines.Add("");
            Lines.Add("[" + section + "]");
            Lines.Add(key + " = " + value);
            return;
        }
        for (int i = s; i < e; i++)
            if (KeyOf(Lines[i]) == key) { Lines[i] = key + " = " + value; return; }
        // al final de la sección (antes de líneas vacías finales)
        int at = e;
        while (at > s && Lines[at - 1].Trim().Length == 0) at--;
        Lines.Insert(at, key + " = " + value);
    }

    public void Remove(string key, string section = "")
    {
        int s, e; Range(section, out s, out e);
        if (s < 0) return;
        for (int i = e - 1; i >= s; i--) if (KeyOf(Lines[i]) == key) Lines.RemoveAt(i);
    }

    public bool GetBool(string key, bool def, string section = "")
    {
        string v = Raw(key, section);
        return v == "true" ? true : v == "false" ? false : def;
    }

    public int GetInt(string key, int def, string section = "")
    {
        int r; string v = Raw(key, section);
        return v != null && int.TryParse(v, NumberStyles.Integer, Inv, out r) ? r : def;
    }

    public double GetDouble(string key, double def, string section = "")
    {
        double r; string v = Raw(key, section);
        return v != null && double.TryParse(v, NumberStyles.Float, Inv, out r) ? r : def;
    }

    public string GetString(string key, string def, string section = "")
    {
        string v = Raw(key, section);
        if (v == null || v.Length < 2 || v[0] != '"' || v[v.Length - 1] != '"') return def;
        var sb = new StringBuilder();
        for (int i = 1; i < v.Length - 1; i++)
        {
            if (v[i] == '\\' && i + 1 < v.Length - 1) { i++; sb.Append(v[i] == 'n' ? '\n' : v[i] == 't' ? '\t' : v[i]); }
            else sb.Append(v[i]);
        }
        return sb.ToString();
    }

    public void SetBool(string key, bool v, string section = "") { SetRaw(key, v ? "true" : "false", section); }
    public void SetInt(string key, int v, string section = "") { SetRaw(key, v.ToString(Inv), section); }
    public void SetDouble(string key, double v, string section = "")
    {
        string s = v.ToString("0.0##", Inv);
        SetRaw(key, s, section);
    }
    public void SetString(string key, string v, string section = "")
    {
        SetRaw(key, "\"" + (v ?? "").Replace("\\", "/").Replace("\"", "\\\"") + "\"", section);
    }

    public void Save()
    {
        if (Path.GetFileName(path).Equals("ac6recomp.toml", StringComparison.OrdinalIgnoreCase) &&
            (Lines.Count == 0 || !Lines[0].StartsWith("#")))
            Lines.Insert(0, "# Configuración de AC6Recomp (Configurar AC6.exe y menú F4)");
        string tmp = path + ".tmp";
        File.WriteAllLines(tmp, Lines, new UTF8Encoding(false));
        if (File.Exists(path)) File.Replace(tmp, path, null);
        else File.Move(tmp, path);
    }
}

// ---------------------------------------------------------------- pantalla
static class Display
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct DEVMODE
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
        public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
        public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
        public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
        public short dmLogPixels;
        public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
        public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2,
                   dmPanningWidth, dmPanningHeight;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool EnumDisplaySettings(string device, int mode, ref DEVMODE dm);

    // resolución real del monitor principal (sin el escalado de Windows) y su refresco
    // Refresco más alto que admite el monitor principal a w x h (aunque Windows lo tenga más bajo).
    public static int MaxHz(int w, int h)
    {
        int best = 0;
        try
        {
            var dm = new DEVMODE();
            dm.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
            for (int i = 0; EnumDisplaySettings(null, i, ref dm); i++)
                if (dm.dmPelsWidth == w && dm.dmPelsHeight == h && dm.dmDisplayFrequency > best) best = dm.dmDisplayFrequency;
        }
        catch { }
        return best;
    }

    public static Size Native(out int hz)
    {
        hz = 60;
        try
        {
            var dm = new DEVMODE();
            dm.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
            if (EnumDisplaySettings(null, -1, ref dm) && dm.dmPelsWidth >= 640 && dm.dmPelsHeight >= 480)
            {
                if (dm.dmDisplayFrequency > 1) hz = dm.dmDisplayFrequency;
                return new Size(dm.dmPelsWidth, dm.dmPelsHeight);
            }
        }
        catch { }
        var b = Screen.PrimaryScreen.Bounds;
        return b.Width >= 640 ? b.Size : new Size(1920, 1080);
    }

    public static Size Native() { int hz; return Native(out hz); }

    // Primera vez (sin ac6recomp.toml): pantalla completa a la resolución del
    // monitor; resolución interna según su altura; FSR para llenar la pantalla.
    public static void FirstRun(Toml t, string root)
    {
        Size s = Native();
        t.SetBool("fullscreen", true);
        t.SetInt("window_width", s.Width);
        t.SetInt("window_height", s.Height);
        int scale = s.Height >= 2160 ? 2 : 1;   // 2x en 4K; 1x (720p) + FSR hasta 1440p
        t.SetInt("draw_resolution_scale_x", scale);
        t.SetInt("draw_resolution_scale_y", scale);
        t.SetString("present_effect", s.Height > 720 * scale ? "fsr" : "bilinear");
        t.SetBool("vsync", true);
        t.SetString("ac6_vk_renderer", Edition.Engine);
        t.SetString("ac6_graphics_backend", "vulkan");
        string iso = Launcher.FindIso(root);
        if (iso != null) t.SetString("game_iso", iso);
        SetLanguage(t);
        // Mods y munición como el juego original; las texturas HD de los menús, activadas. Cada uno lo
        // cambia luego a su gusto en Mods.
        foreach (string k in new[] { "ac6_skip_intro", "ac6_missile_mod_enabled", "ac6_health_bar", "ac6_speed_bar",
                                     "ac6_target_health_bars", "ac6_flight_stability", "ac6_texture_swaps_enabled", "ac6_texture_swaps_replace_enabled",
                                     "ac6_ammo_infinite_gun", "ac6_ammo_infinite_missiles", "ac6_ammo_infinite_special" })
            t.SetBool(k, false);
        foreach (string k in new[] { "ac6_ammo_extra_gun", "ac6_ammo_extra_missiles", "ac6_ammo_extra_special", "ac6_credits" })
            t.SetInt(k, 0);
        t.SetInt("ac6_missile_guidance_percent", 100);
        t.SetInt("ac6_missile_lock_range_percent", 100);
        t.SetBool("ac6_remaster", true);
        // Perfil gráfico y FPS según el hardware de esta PC (sin abrir el juego).
        try
        {
            var hw = PcEstimate.Detect();
            PcEstimate.WriteProfile(t, PcEstimate.Choose(hw));
            t.SetString("ac6_pc_hardware", PcEstimate.Fingerprint(hw));
        }
        catch { }
    }

    // Idioma del juego según el de los textos. Inglés: el de la ISO. Español: con el setup, la traducción propia
    // al español neutro (se genera desde la ISO al compilar); en la versión zip (sin Desinstalar.exe junto al
    // launcher), el español de España que trae la ISO. Luego se cambia en Juego > Idioma o en el menú F4.
    public static void SetLanguage(Toml t)
    {
        bool portable = !File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Desinstalar.exe"));
        t.SetInt("user_language", L.En || portable ? 1 : 5);
        if (!L.En && portable) t.SetString("ac6_disc_text_language", "spanish");
        else t.Remove("ac6_disc_text_language");
    }
}

// ---------------------------------------------------------------- arranque
static class Launcher
{
    public static string Exe(string root) { return Path.Combine(root, "Garuda.exe"); }
    public static string TomlPath(string root) { return Path.Combine(root, "ac6recomp.toml"); }

    // ISO junto al juego o hasta tres carpetas más arriba (E:\AC6\*.iso con E:\AC6\Garuda-Vulkan\juego).
    public static string FindIso(string root)
    {
        string dir = root;
        for (int i = 0; i < 4 && !string.IsNullOrEmpty(dir); i++, dir = Path.GetDirectoryName(dir.TrimEnd('\\', '/')))
        {
            try
            {
                if (!Directory.Exists(dir)) continue;
                var isos = Directory.GetFiles(dir, "*.iso").Where(f => { var inf = ReadIso(f); return inf != null && inf.IsAc6; }).ToList();
                var iso = isos.FirstOrDefault(f => ReadIso(f).SameAsPort) ?? isos.FirstOrDefault();
                if (iso != null) return iso;
            }
            catch { }
        }
        return null;
    }

    // ISO elegida en el configurador (ac6recomp.toml) o buscada junto al juego; null si no hay.
    // Carpeta de Project Wingman (de ahí sale el avión adicional): la elegida en el launcher o la de Steam.
    public static bool IsWingman(string dir)
    {
        try { return !string.IsNullOrEmpty(dir) && Directory.Exists(Path.Combine(dir, "ProjectWingman", "Content", "Paks")); }
        catch { return false; }
    }

    public static string FindWingman(string root)
    {
        try
        {
            string elegida = new Toml(TomlPath(root)).GetString("project_wingman_dir", "").Replace('/', '\\');
            if (IsWingman(elegida)) return elegida;
        }
        catch { }
        try
        {
            string steam = SteamLink.SteamDir();
            if (steam == null) return null;
            var bibliotecas = new List<string> { steam };
            string vdf = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
            if (File.Exists(vdf))
                foreach (Match m in Regex.Matches(File.ReadAllText(vdf), "\"path\"\\s+\"([^\"]+)\""))
                    bibliotecas.Add(m.Groups[1].Value.Replace("\\\\", "\\"));
            return bibliotecas.Select(b => Path.Combine(b, "steamapps", "common", "Project Wingman")).FirstOrDefault(IsWingman);
        }
        catch { return null; }
    }

    public static string ConfiguredIso(string root)
    {
        string iso = null;
        try { iso = new Toml(TomlPath(root)).GetString("game_iso", ""); } catch { }
        if (!string.IsNullOrEmpty(iso) && File.Exists(iso)) return iso;
        return FindIso(root);
    }

    [System.Runtime.InteropServices.DllImport("shell32.dll")]
    static extern int SHGetKnownFolderPath([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPStruct)] Guid id,
                                           uint flags, IntPtr token, out IntPtr path);

    static string Downloads()
    {
        try
        {
            IntPtr p;
            if (SHGetKnownFolderPath(new Guid("374DE290-123F-4565-9164-39C4925E467B"), 0, IntPtr.Zero, out p) == 0)
            {
                string s = System.Runtime.InteropServices.Marshal.PtrToStringUni(p);
                System.Runtime.InteropServices.Marshal.FreeCoTaskMem(p);
                return s;
            }
        }
        catch { }
        return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads");
    }

    // ---- Identificación por contenido: default.xex dentro del sistema de archivos XDVDFS de la ISO.
    public const uint Ac6TitleId = 0x4E4D07D1;
    public const uint PortMediaId = 0x531C30BE;   // el disco con el que se hizo el port (USA/Japón)

    public class IsoInfo
    {
        public uint TitleId, MediaId, Regions;
        public bool IsAc6 { get { return TitleId == Ac6TitleId; } }
        public bool SameAsPort { get { return MediaId == PortMediaId; } }
        public string Region
        {
            get
            {
                if (Regions == 0xFFFFFFFF) return L.T("todas las regiones");
                var r = new List<string>();
                if ((Regions & 0xFF) != 0) r.Add(L.T("América"));
                if ((Regions & 0x100) != 0) r.Add(L.T("Japón"));
                if ((Regions & 0xFC00) != 0) r.Add(L.T("Asia"));
                if ((Regions & 0x200) != 0) r.Add(L.T("China"));
                if ((Regions & 0xFF0000) != 0) r.Add("Europa/Australia");
                return r.Count > 0 ? string.Join(", ", r.ToArray()) : string.Format(L.T("región {0:X8}"), Regions);
            }
        }
    }

    static uint BE(byte[] b, int o) { return (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]); }

    // Lee el título, el disco y la región de default.xex; null si no es una ISO de Xbox 360 legible.
    public static IsoInfo ReadIso(string file)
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
                    if (m != null && System.Text.Encoding.ASCII.GetString(m) == "MICROSOFT*XBOX*MEDIA") { baseOff = b; break; }
                }
                if (baseOff < 0) return null;
                var hdr = rd(baseOff + 0x10000 + 20, 8);
                uint rootSec = BitConverter.ToUInt32(hdr, 0), rootLen = BitConverter.ToUInt32(hdr, 4);
                if (rootLen == 0 || rootLen > 4 << 20) return null;
                var dir = rd(baseOff + (long)rootSec * 2048, (int)rootLen);
                if (dir == null) return null;
                // Árbol binario de entradas; se recorre entero (sin fiarse del orden de los nombres).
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
                        string.Equals(System.Text.Encoding.ASCII.GetString(dir, o + 14, nl), "default.xex", StringComparison.OrdinalIgnoreCase))
                        xexSec = BitConverter.ToUInt32(dir, o + 4);
                    if (l != 0) todo.Push(l * 4);
                    if (r != 0) todo.Push(r * 4);
                }
                if (xexSec < 0) return null;
                var x = rd(baseOff + xexSec * 2048, 0x3000);
                if (x == null || System.Text.Encoding.ASCII.GetString(x, 0, 4) != "XEX2") return null;
                var info = new IsoInfo();
                uint secOff = BE(x, 0x10), count = BE(x, 0x14);
                for (int i = 0; i < count && i < 64; i++)
                {
                    int e = 0x18 + i * 8;
                    if (e + 8 > x.Length) break;
                    uint key = BE(x, e), val = BE(x, e + 4);
                    if (key == 0x00040006 && val + 16 <= x.Length)
                    {
                        info.MediaId = BE(x, (int)val);
                        info.TitleId = BE(x, (int)val + 12);
                    }
                }
                if (secOff + 0x17C <= x.Length) info.Regions = BE(x, (int)secOff + 0x178);
                return info;
            }
        }
        catch { return null; }
    }


    static readonly string[] SkipDirs = { "windows", "program files", "program files (x86)", "programdata", "$recycle.bin",
                                          "system volume information", "appdata", "$windows.~bt", "$windows.~ws", "recovery",
                                          "node_modules", ".git", "msocache", "perflogs" };

    // Busca .iso hasta 'depth' carpetas por debajo de 'dir' y mira dentro de cada una: devuelve la
    // primera del mismo disco que el port; otra región de AC6 queda en 'other'.
    static string SearchIn(string dir, int depth, ref string other)
    {
        var queue = new Queue<KeyValuePair<string, int>>();
        queue.Enqueue(new KeyValuePair<string, int>(dir, 0));
        var watch = System.Diagnostics.Stopwatch.StartNew();
        while (queue.Count > 0 && watch.ElapsedMilliseconds < 8000)
        {
            var cur = queue.Dequeue();
            try
            {
                foreach (var f in Directory.GetFiles(cur.Key, "*.iso"))
                {
                    var i = ReadIso(f);
                    if (i == null || !i.IsAc6) continue;
                    if (i.SameAsPort) return f;
                    if (other == null) other = f;
                }
                if (cur.Value >= depth) continue;
                foreach (var d in Directory.GetDirectories(cur.Key))
                {
                    var info = new DirectoryInfo(d);
                    if ((info.Attributes & (FileAttributes.ReparsePoint | FileAttributes.System)) != 0) continue;
                    if (SkipDirs.Contains(info.Name.ToLowerInvariant())) continue;
                    queue.Enqueue(new KeyValuePair<string, int>(d, cur.Value + 1));
                }
            }
            catch { }
        }
        return null;
    }

    // Sin ISO configurada: junto al juego, luego Descargas, Escritorio y Documentos, y por último
    // los discos fijos (pocas carpetas de profundidad). Null si no aparece.
    public static string SearchIso(string root)
    {
        string iso = ConfiguredIso(root);
        if (iso != null) return iso;
        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        var places = new List<KeyValuePair<string, int>>
        {
            new KeyValuePair<string, int>(Downloads(), 3),
            new KeyValuePair<string, int>(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), 2),
            new KeyValuePair<string, int>(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), 2),
            new KeyValuePair<string, int>(Path.Combine(home, "Videos"), 1),
        };
        foreach (var dr in DriveInfo.GetDrives())
            try { if (dr.DriveType == DriveType.Fixed && dr.IsReady) places.Add(new KeyValuePair<string, int>(dr.RootDirectory.FullName, 3)); } catch { }
        string other = null;
        foreach (var p in places)
        {
            if (string.IsNullOrEmpty(p.Key) || !Directory.Exists(p.Key)) continue;
            iso = SearchIn(p.Key, p.Value, ref other);
            if (iso != null) return iso;
        }
        return other;
    }

    // Texto para el registro y los avisos: qué juego y región tiene la ISO.
    public static string Describe(string iso)
    {
        var i = ReadIso(iso);
        if (i == null) return L.T("no se pudo leer como disco de Xbox 360");
        if (!i.IsAc6) return string.Format(L.T("no es Ace Combat 6 (título {0:X8})"), i.TitleId);
        return L.T("Ace Combat 6, ") + i.Region + (i.SameAsPort ? "" :
               string.Format(L.T(" — otra versión del disco ({0:X8}); el port está hecho con la de América/Japón"), i.MediaId));
    }

    public static void SaveIso(string root, string iso) { SaveIso(root, iso, false); }

    // setLanguage: el setup eligió idioma (L.En): se guarda como idioma del juego.
    public static void SaveIso(string root, string iso, bool setLanguage)
    {
        var t = new Toml(TomlPath(root));
        if (!t.Exists) Display.FirstRun(t, root);
        t.SetString("game_iso", iso);
        if (setLanguage) Display.SetLanguage(t);
        t.Save();
    }

    // Antes de compilar: usa la ISO del configurador; si no hay, la busca en la PC y, si tampoco
    // aparece, la pide. La que se encuentre se guarda en la configuración.
    public static string EnsureIso(string root, IWin32Window owner)
    {
        if (ConfiguredIso(root) != null) return ConfiguredIso(root);
        Cursor.Current = Cursors.WaitCursor;
        string iso = SearchIso(root);
        Cursor.Current = Cursors.Default;
        if (iso == null)
        {
            MessageBox.Show(owner, L.T("No se encontró la ISO de Ace Combat 6 en esta PC (Descargas, Escritorio, Documentos ni los discos).\n\n") +
                            L.T("Elige el archivo .iso del disco para sacar los datos del juego."),
                            L.T("ISO de Ace Combat 6"), MessageBoxButtons.OK, MessageBoxIcon.Information);
            using (var d = new OpenFileDialog { Filter = L.T("Imagen de disco (*.iso)|*.iso|Todos los archivos|*.*"), Title = L.T("ISO de Ace Combat 6") })
            {
                try { d.InitialDirectory = Downloads(); } catch { }
                if (d.ShowDialog(owner) != DialogResult.OK) return null;
                iso = d.FileName;
            }
        }
        SaveIso(root, iso);
        return iso;
    }

    public static void Play(string root, IWin32Window owner)
    {
        string exe = Exe(root);
        if (!File.Exists(exe)) throw new FileNotFoundException(L.T("No está Garuda.exe en ") + root);
        var t = new Toml(TomlPath(root));
        if (!t.Exists) { Display.FirstRun(t, root); t.Save(); }
        else if (PcEstimate.RefreshForThisPc(t)) t.Save();
        try
        {
            File.WriteAllText(Path.Combine(root, "last-play.log"),
                              string.Format("{0:yyyy-MM-dd HH:mm:ss} {1}\r\n", DateTime.Now, exe));
        }
        catch { }
        Firewall.Ensure(root, exe);
        if (Lossless.Wanted(root)) Lossless.StartIfNeeded();
        // Esta edición es la del motor Vulkan: lo que diga el toml no lo cambia.
        var psi = new ProcessStartInfo(exe, "--ac6_vk_renderer=todo --ac6_graphics_backend=vulkan") {
             WorkingDirectory = root, UseShellExecute = false };
        var game = Process.Start(psi);
        Splash.Show(3000, game);
    }
}

// ---------------------------------------------------------------- imagen de carga
// Arte en una ventana sin bordes, centrada y encima de todo, durante 3 s mientras el juego abre su ventana. Un clic
// la cierra antes. Ocupa el 45 % del ancho de la pantalla (sin pasar del tamaño del arte) y se pinta en píxeles reales:
// el launcher no declara DPI y, con el escalado de Windows (125 %), la imagen salía estirada y borrosa.
static class Splash
{
    [DllImport("user32.dll")] static extern bool AllowSetForegroundWindow(int pid);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr hwnd);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    static readonly IntPtr PerMonitorV2 = new IntPtr(-4);   // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct POINT { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct MONITORINFO { public int cbSize; public RECT rcMonitor, rcWork; public uint dwFlags; }
    [DllImport("user32.dll")] static extern IntPtr MonitorFromPoint(POINT pt, uint flags);
    [DllImport("user32.dll")] static extern bool GetMonitorInfo(IntPtr monitor, ref MONITORINFO info);

    // Área de trabajo del monitor principal en píxeles del contexto de DPI del hilo (el de la ventana).
    static Rectangle AreaReal()
    {
        try
        {
            var mi = new MONITORINFO { cbSize = Marshal.SizeOf(typeof(MONITORINFO)) };
            if (GetMonitorInfo(MonitorFromPoint(new POINT(), 1 /* MONITOR_DEFAULTTOPRIMARY */), ref mi))
                return Rectangle.FromLTRB(mi.rcWork.Left, mi.rcWork.Top, mi.rcWork.Right, mi.rcWork.Bottom);
        }
        catch { }
        return Screen.PrimaryScreen.WorkingArea;
    }

    sealed class Ventana : Form
    {
        protected override CreateParams CreateParams
        {
            get { var p = base.CreateParams; p.ClassStyle |= 0x20000; /* CS_DROPSHADOW */ return p; }
        }
    }

    public static void Show(int ms, Process game)
    {
        // El juego puede ponerse delante aunque la imagen tenga el foco; al cerrarla, el foco pasa a su ventana.
        try { if (game != null) AllowSetForegroundWindow(game.Id); } catch { }
        Image img = null;
        try
        {
            using (var s = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("AC6.Config.Carga.jpg"))
                if (s != null) using (var tmp = Image.FromStream(s)) img = new Bitmap(tmp);
        }
        catch { }
        if (img == null) return;
        // Píxeles reales solo para esta ventana (Windows 10 1607 o posterior; antes, como siempre).
        IntPtr antes = IntPtr.Zero;
        try { antes = SetThreadDpiAwarenessContext(PerMonitorV2); } catch { }
        // El área de trabajo se pide ya con el contexto de píxeles reales: Screen.WorkingArea viene en píxeles
        // escalados (1536x816 a 125 %) y la imagen salía más pequeña y desplazada hacia arriba a la izquierda.
        var area = AreaReal();
        double k = Math.Min(1.0, Math.Min(area.Width * 0.45 / img.Width, area.Height * 0.60 / img.Height));
        var tam = new Size((int)Math.Round(img.Width * k), (int)Math.Round(img.Height * k));
        var r = new Rectangle(Point.Empty, tam);
        var donde = new Rectangle(area.X + (area.Width - tam.Width) / 2, area.Y + (area.Height - tam.Height) / 2,
                                  tam.Width, tam.Height);
        using (var f = new Ventana { FormBorderStyle = FormBorderStyle.None, StartPosition = FormStartPosition.Manual,
                                     Bounds = donde, TopMost = true, BackColor = Color.Black, Text = Edition.Title,
                                     ShowIcon = false, ShowInTaskbar = false, Cursor = Cursors.AppStarting,
                                     AutoScaleMode = AutoScaleMode.None })
        using (var timer = new Timer { Interval = ms })
        {
            f.GetType().GetProperty("DoubleBuffered", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic).SetValue(f, true, null);
            f.Paint += (o, e) =>
            {
                e.Graphics.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
                e.Graphics.DrawImage(img, r);
            };
            f.Click += delegate { f.Close(); };
            timer.Tick += delegate { f.Close(); };
            f.Shown += delegate { timer.Start(); };
            f.ShowDialog();
        }
        img.Dispose();
        try { if (antes != IntPtr.Zero) SetThreadDpiAwarenessContext(antes); } catch { }
        try
        {
            if (game != null && !game.HasExited)
            {
                game.Refresh();
                if (game.MainWindowHandle != IntPtr.Zero) SetForegroundWindow(game.MainWindowHandle);
            }
        }
        catch { }
    }
}

// ---------------------------------------------------------------- firewall
// Permiso de entrada solo para Garuda.exe y solo desde la red local: sin regla, Windows pregunta al
// abrir el juego desde cada carpeta nueva. Se pide una vez (aviso de administrador); si se rechaza,
// se juega igual y no se insiste. No toca Defender.
static class Firewall
{
    const string Key = @"SYSTEM\CurrentControlSet\Services\SharedAccess\Parameters\FirewallPolicy\FirewallRules";

    // Ya hay una regla de entrada para ese exe (permita o bloquee: la decisión del usuario se respeta).
    public static bool HasRule(string exe)
    {
        using (var hklm = Microsoft.Win32.RegistryKey.OpenBaseKey(Microsoft.Win32.RegistryHive.LocalMachine, Microsoft.Win32.RegistryView.Registry64))
        using (var k = hklm.OpenSubKey(Key))
        {
            if (k == null) return true;
            foreach (string n in k.GetValueNames())
            {
                string v = k.GetValue(n) as string;
                if (v == null || v.IndexOf("|Dir=In|", StringComparison.OrdinalIgnoreCase) < 0 ||
                    v.IndexOf("|Active=TRUE|", StringComparison.OrdinalIgnoreCase) < 0) continue;
                int i = v.IndexOf("|App=", StringComparison.OrdinalIgnoreCase);
                if (i < 0) continue;
                int e = v.IndexOf('|', i + 5);
                string app = Environment.ExpandEnvironmentVariables(e < 0 ? v.Substring(i + 5) : v.Substring(i + 5, e - i - 5)).Trim();
                if (string.Equals(app, exe, StringComparison.OrdinalIgnoreCase)) return true;
            }
        }
        return false;
    }

    public static string Arguments(string exe)
    {
        return "advfirewall firewall add rule name=\"Ace Combat 6 Vulkan\" dir=in action=allow program=\"" + exe +
               "\" remoteip=localsubnet enable=yes profile=any";
    }

    public static void Ensure(string root, string exe)
    {
        string mark = Path.Combine(root, "firewall-omitido.txt");
        try
        {
            exe = Path.GetFullPath(exe);
            if (File.Exists(mark) || HasRule(exe)) return;
            string netsh = Path.Combine(Environment.SystemDirectory, "netsh.exe");
            using (var p = Process.Start(new ProcessStartInfo(netsh, Arguments(exe))
                                         { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden }))
                if (p != null) p.WaitForExit(15000);
        }
        catch (System.ComponentModel.Win32Exception)   // aviso de administrador rechazado
        {
            try { File.WriteAllText(mark, L.T("No se creó el permiso de firewall. Borra este archivo para que el launcher lo vuelva a pedir.\r\n")); } catch { }
        }
        catch { }
    }
}

// ---------------------------------------------------------------- Lossless Scaling
// Programa externo (Steam, app 993090). El configurador solo lo detecta y lo abre
// antes del juego; el escalado y la generación de cuadros los hace Lossless Scaling.
static class Lossless
{
    const string OptionsFile = "configurar-opciones.txt";
    const string Key = "abrir_lossless_scaling=";

    public static string FindExe()
    {
        var libs = new List<string>();
        try
        {
            using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
            {
                var sp = k == null ? null : k.GetValue("SteamPath") as string;
                if (!string.IsNullOrEmpty(sp))
                {
                    sp = sp.Replace('/', '\\');
                    libs.Add(sp);
                    string vdf = Path.Combine(sp, @"steamapps\libraryfolders.vdf");
                    if (File.Exists(vdf))
                        foreach (string line in File.ReadAllLines(vdf))
                        {
                            string l = line.Trim();
                            if (!l.StartsWith("\"path\"")) continue;
                            int a = l.IndexOf('"', 6), b = l.LastIndexOf('"');
                            if (a >= 0 && b > a) libs.Add(l.Substring(a + 1, b - a - 1).Replace(@"\\", @"\"));
                        }
                }
            }
        }
        catch { }
        libs.Add(@"C:\Program Files (x86)\Steam");
        foreach (string lib in libs)
        {
            string exe = Path.Combine(lib, @"steamapps\common\Lossless Scaling\LosslessScaling.exe");
            if (File.Exists(exe)) return exe;
        }
        return null;
    }

    public static bool Running() { return Process.GetProcessesByName("LosslessScaling").Length > 0; }

    public static void StartIfNeeded()
    {
        if (Running()) return;
        string exe = FindExe();
        if (exe == null) return;
        try
        {
            Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe), UseShellExecute = true });
            // Que esté listo para detectar la ventana del juego.
            System.Threading.Thread.Sleep(2000);
        }
        catch { }
    }

    public static bool Wanted(string root)
    {
        try
        {
            string f = Path.Combine(root, OptionsFile);
            return File.Exists(f) && File.ReadAllLines(f).Any(l => l.Trim() == Key + "1");
        }
        catch { return false; }
    }

    public static void SetWanted(string root, bool on)
    {
        string f = Path.Combine(root, OptionsFile);
        var lines = File.Exists(f) ? File.ReadAllLines(f).Where(l => !l.Trim().StartsWith(Key)).ToList() : new List<string>();
        lines.Add(Key + (on ? "1" : "0"));
        File.WriteAllLines(f, lines);
    }
}

// ---------------------------------------------------------------- ventana
// Paneles opacos con doble búfer: nada transparente sobre la imagen, así el
// desplazamiento y los cambios de texto no parpadean.
sealed class SmoothPanel : Panel
{
    public SmoothPanel() { DoubleBuffered = true; }
    // Al enfocar un control, WinForms mueve la página hasta él: no moverla de un salto.
    protected override Point ScrollToControl(Control activeControl) { return DisplayRectangle.Location; }
}

sealed class SmoothTable : TableLayoutPanel
{
    public SmoothTable() { DoubleBuffered = true; }
}

// Imagen de la cabecera, ya recortada y con el degradado: se calcula una vez por tamaño.
static class HeaderArt
{
    static Bitmap cached;

    public static Bitmap Get(Size size)
    {
        if (cached != null && cached.Size == size) return cached;
        if (cached != null) cached.Dispose();
        cached = new Bitmap(Math.Max(1, size.Width), Math.Max(1, size.Height));
        using (var g = Graphics.FromImage(cached))
        {
            g.Clear(Theme.Base);
            using (var stream = typeof(HeaderArt).Assembly.GetManifestResourceStream("AC6.Config.Background.png"))
                if (stream != null)
                    using (var image = Image.FromStream(stream))
                    {
                        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                        double scale = (double)cached.Width / image.Width;
                        int h = (int)Math.Ceiling(image.Height * scale);
                        g.DrawImage(image, 0, -(h - cached.Height) * 2 / 5, cached.Width, h);
                    }
            var all = new Rectangle(0, 0, cached.Width, cached.Height);
            using (var b = new LinearGradientBrush(all, Color.FromArgb(240, 8, 12, 20), Color.FromArgb(60, 8, 12, 20), LinearGradientMode.Horizontal))
                g.FillRectangle(b, all);
            using (var b = new LinearGradientBrush(new Rectangle(0, -1, all.Width, all.Height + 2), Color.FromArgb(0, 8, 12, 20), Color.FromArgb(220, 8, 12, 20), LinearGradientMode.Vertical))
                g.FillRectangle(b, all);
        }
        return cached;
    }
}

partial class ConfigForm : Form
{
    readonly string root;
    Toml cfg, input;
    readonly ToolTip tips = new ToolTip();
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    // juego
    readonly TextBox tbIso = new TextBox { ReadOnly = true, Width = 330 };
    readonly TextBox tbDlc = new TextBox { ReadOnly = true, Width = 330 };
    readonly TextBox tbPw = new TextBox { ReadOnly = true, Width = 330 };
    readonly TextBox tbSaves = new TextBox { ReadOnly = true, Width = 330 };
    ComboBox cbLang, cbWait;
    CheckBox ckPerf, ckStamp, ckFps, ckLossless, ckSkipIntro, ckQuickSlots, ckQuickRetry, ckMedia, ckSession;
    ComboBox cbFpsCorner;
    // gráficos
    ComboBox cbReflex;
    CheckBox ckFrameGen;
    ComboBox cbRes, cbEffect, cbQuality, cbAniso, cbSync, cbLod;
    static readonly string[] SyncModes = { "inmediato", "mailbox", "fifo", "adaptativo" };
    NumericUpDown nuScaleX, nuScaleY;
    TrackBar tbSharp;
    CheckBox ckDither, ckTerrain, ckFullFx, ckEffectFix, ckRemaster;
    CheckBox ckFixScale, ckFixSwz, ckFixDof, ckFixWater, ckFixTrails, ckFixFlare, ckFixFlicker;
    // pantalla
    ComboBox cbWindow, cbFps, cbLatency, cbExposure, cbFov, cbHdrPaper, cbHdrPeak;
    static readonly double[] ExposureSpeeds = { 1.0, 0.5, 0.25 };
    NumericUpDown nuW, nuH, nuCursor;
    CheckBox ckHdr, ckWide, ckWideCine, ckLetterbox, ckUnlock, ckDynVblank, ckCine60, ckCineClamp, ckVsync, ckTearing;
    // controles
    CheckBox ckKbm, ckPadless, ckInvX, ckInvY, ckEscQuit, ckEndQuit, ckPadQuit;
    TrackBar tbSensX, tbSensY;
    // audio y mods
    CheckBox ckMute, ckTexSwaps, ckTexReplace;

    static readonly double[] Scales = { 1, 1.25, 1.5, 2, 2.5, 3, 4 };   // las fraccionarias, solo con Vulkan
    static readonly string[] ReflexModes = { "off", "on", "boost" };
    static readonly string[] Qualities = { "manual", "native", "quality", "balanced", "performance", "ultra" };
    static readonly int[] Aniso = { -1, 0, 1, 2, 3, 4, 5 };
    static readonly double[] LodScales = { 1, 1.5, 2, 3, 4 };
    static readonly string[] Effects = { "bilinear", "cas", "fsr", "fsr3", "lanczos", "dlss", "xess", "nis" };
    // Opción del combo de idioma: user_language y ac6_disc_text_language (texto europeo del disco).
    static readonly int[] Langs = { 1, 2, 5, 1, 1, 1, 1 };
    static readonly string[] DiscLangs = { "", "", "", "spanish", "french", "german", "italian" };
    static readonly double[] FpsTargets = { 60, 0, 30, 75, 90, 120, 144 };
    static readonly double[] FovScales = { 1.0, 1.1, 1.2, 1.3, 1.4, 1.5, 0.9 };
    static readonly double[] HdrPapers = { 200, 100, 150, 250, 300, 400 };
    static readonly double[] HdrPeaks = { 1000, 400, 600, 800, 1500, 2000, 4000 };

    public ConfigForm(string root)
    {
        this.root = root;
        Text = L.T("Ace Combat 6 - Vulkan");
        Font = Theme.Body;
        FormBorderStyle = FormBorderStyle.None;
        BackColor = Theme.Base;
        ForeColor = Theme.Ink;
        DoubleBuffered = true;
        var work = Screen.PrimaryScreen.WorkingArea;
        ClientSize = new Size(Math.Min(1060, work.Width - 20), Math.Min(720, work.Height - 20));
        StartPosition = FormStartPosition.CenterScreen;
        Padding = new Padding(Border, HeaderH, Border, Border);
        MinimumSize = new Size(900, 560);   // a 820 se cortaban las casillas más largas
        LoadPlacement();
        using (var stream = typeof(ConfigForm).Assembly.GetManifestResourceStream("AC6.Config.Icon.ico"))
            Icon = new Icon(stream);

        var pages = new[] { GameTab(), GraphicsTab(), DisplayTab(), ControlsTab(), ModsTab() };
        var host = new SmoothPanel { Dock = DockStyle.Fill, BackColor = Theme.Surface, Padding = new Padding(22, 14, 18, 8) };
        var nav = navBar = new NavBar { Dock = DockStyle.Left, Width = 200 };
        var views = new List<Control>();
        foreach (var p in pages)
        {
            var content = p.Controls[0];
            p.Controls.Remove(content);
            content.Dock = DockStyle.Fill;
            content.Visible = views.Count == 0;
            host.Controls.Add(content);
            views.Add(content);
            nav.Items.Add(p.Text);
            p.Dispose();
        }
        nav.Selected += i => { for (int v = 0; v < views.Count; v++) views[v].Visible = v == i; };

        var bottom = new FooterBar();
        bottom.Dock = DockStyle.Bottom;
        bottom.FlowDirection = FlowDirection.RightToLeft;
        bottom.WrapContents = false;
        bottom.Height = 58;
        bottom.Padding = new Padding(16, 11, 12, 11);
        var bPlay = Theme.MakeButton(L.T(Edition.Play), true, 160);
        bPlay.Click += delegate { if (SaveAll()) PlayAndClose(); };
        var bSave = Theme.MakeButton(L.T("Guardar"), false, 100);
        bSave.Click += delegate
        {
            if (!SaveAll()) return;
            MessageBox.Show(this, Builder.SpanishMissing()
                ? L.T("Configuración guardada.\n\nPara jugar en «Español (neutro)» hay que crear su traducción: pulsa «Compilar e instalar para esta PC» en la pestaña Juego.")
                : L.T("Configuración guardada."), Text);
            // Cambió entre español y otro idioma: el launcher se vuelve a abrir en el nuevo.
            if (L.SpanishFor(Langs[cbLang.SelectedIndex], DiscLangs[cbLang.SelectedIndex]) == L.En)
            {
                try { System.Diagnostics.Process.Start(Application.ExecutablePath); Close(); return; } catch { }
            }
            RefreshBuild();
        };
        var bClose = Theme.MakeButton(L.T("Cerrar"), false, 90);
        bClose.Click += delegate { Close(); };
        var bDefaults = Theme.MakeButton(L.T("Valores recomendados"), false, 170);
        bDefaults.Click += delegate { Recommended(); };
        bottom.Controls.AddRange(new Control[] { bPlay, bSave, bClose, bDefaults });

        Controls.Add(host);
        Controls.Add(nav);
        Controls.Add(bottom);
        Theme.Style(host);
        AcceptButton = bPlay;
        LoadAll();
        WatchConfig();
        ActiveControl = navBar;   // sin esto, la ruta de la ISO aparece seleccionada
        tbIso.SelectionStart = 0;
        Shown += delegate { if (!previewOnly) BeginInvoke((Action)FirstRunSetup); };
    }

    bool previewOnly;   // vistas previas (--config-preview, --scroll-preview): sin avisos

    // Primera vez en una PC (o tras borrar algo): todo lo que el port usa sale de la ISO del usuario. Sin Garuda.exe
    // se compila (con el contenido); con él, solo se genera el contenido que falte. Lo que ya existe se omite.
    void FirstRunSetup()
    {
        if (!Builder.SourceAvailable) return;
        bool noExe = !File.Exists(Launcher.Exe(root));
        var falta = noExe ? new List<string>() : Builder.MissingContent();
        if (!noExe && falta.Count == 0) return;
        string msg = noExe
            ? L.T("Primera vez en esta PC: hay que preparar el juego desde tu ISO de Ace Combat 6.\n\n") +
              L.T("Se compila Garuda.exe para este procesador y se generan las texturas HD, la traducción y la caché de shaders. ") +
              L.T("Tarda un buen rato la primera vez; lo que ya exista se omite.\n\n¿Empezar ahora?")
            : L.T("Falta contenido que se saca de tu ISO:\n\n  · ") + string.Join("\n  · ", falta.ToArray()) +
              L.T("\n\nSe genera ahora (lo que ya existe se omite). ¿Empezar?");
        if (MessageBox.Show(this, msg, Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
        if (noExe) { BuildNow(); lbVersion.Text = VersionText(); return; }
        if (Launcher.EnsureIso(root, this) == null) return;
        if (Builder.MissingTools().Any(m => m.Name.StartsWith("Python")))
        {
            MessageBox.Show(this, L.T("Falta Python 3 para sacar el contenido del disco: usa «Compilar e instalar para esta PC» en Juego > Versión."),
                            Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        using (var f = new BuildForm(L.T("Texturas HD") + (Builder.WantsSpanish() ? L.T(" y traducción") : "") + L.T(" desde tu disco; lo que ya existe se omite."), true))
            f.ShowDialog(this);
        RefreshBuild();
    }

    // ------------------------------------------------------------ marco de la ventana
    const int HeaderH = 88;
    NavBar navBar;
    Rectangle rClose, rMin;
    bool hoverClose, hoverMin;

    // "--config-preview <carpeta>": guarda cada página como PNG (no guarda nada)
    public void Preview(string dir)
    {
        previewOnly = true;
        Directory.CreateDirectory(dir);
        StartPosition = FormStartPosition.Manual;
        Location = new Point(-4000, -4000);
        ShowInTaskbar = false;
        Show();
        for (int i = 0; i < navBar.Items.Count; i++)
        {
            navBar.SelectedIndex = i;
            Application.DoEvents();
            using (var bmp = new Bitmap(Width, Height))
            {
                DrawToBitmap(bmp, new Rectangle(Point.Empty, Size));
                bmp.Save(Path.Combine(dir, string.Format("{0}-{1}.png", i, navBar.Items[i])));
            }
        }
        Hide();
    }

    // "--scroll-preview <carpeta>": como el usuario, baja cada página con la rueda del ratón
    // (mensajes reales, el mismo camino de repintado que en pantalla) y captura la ventana
    // con PrintWindow, que lee lo que Windows tiene dibujado (no un repintado limpio).
    public void ScrollPreview(string dir, bool onScreen = false, Size size = default(Size))
    {
        previewOnly = true;
        Directory.CreateDirectory(dir);
        StartPosition = FormStartPosition.Manual;
        WindowState = FormWindowState.Normal;
        if (!size.IsEmpty) Size = size;
        // En pantalla: lo único que muestra lo que de verdad ve el usuario (PrintWindow no
        // sabe dibujar las casillas propias y devuelve basura).
        var wa = Screen.PrimaryScreen.WorkingArea;
        Location = onScreen ? new Point(wa.X + (wa.Width - Width) / 2, wa.Y + (wa.Height - Height) / 2) : new Point(-4000, -4000);
        ShowInTaskbar = false;
        TopMost = onScreen;
        Show();
        for (int i = 0; i < navBar.Items.Count; i++)
        {
            navBar.SelectedIndex = i;
            Application.DoEvents();
            var page = FindScrollable(this);
            if (onScreen) CaptureScreen(Path.Combine(dir, string.Format("{0}-{1}-arriba.png", i, navBar.Items[i])));
            for (int step = 0; step < 30 && page != null; step++)
            {
                // WM_MOUSEWHEEL hacia abajo (una muesca)
                SendMessage(page.Handle, 0x020A, (IntPtr)unchecked((int)0xFF880000), IntPtr.Zero);
                Application.DoEvents();
                System.Threading.Thread.Sleep(30);
                Application.DoEvents();
            }
            using (var bmp = new Bitmap(Width, Height))
            {
                using (var g = Graphics.FromImage(bmp))
                {
                    if (onScreen)
                    {
                        Refresh();
                        System.Threading.Thread.Sleep(150);
                        // Proceso sin DPI declarado: Windows lo amplía (125 %, 150 %...). Se captura
                        // el rectángulo físico y se reduce al tamaño lógico de la ventana.
                        float k = PhysicalScale();
                        var phys = new Rectangle((int)(Left * k), (int)(Top * k), (int)(Width * k), (int)(Height * k));
                        using (var big = new Bitmap(phys.Width, phys.Height))
                        {
                            using (var gb = Graphics.FromImage(big)) gb.CopyFromScreen(phys.Location, Point.Empty, phys.Size);
                            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                            g.DrawImage(big, new Rectangle(Point.Empty, Size));
                        }
                    }
                    else
                    {
                        IntPtr hdc = g.GetHdc();
                        PrintWindow(Handle, hdc, 2 /* PW_RENDERFULLCONTENT */);
                        g.ReleaseHdc(hdc);
                    }
                }
                bmp.Save(Path.Combine(dir, string.Format("{0}-{1}-scroll.png", i, navBar.Items[i])));
            }
            using (var bmp = new Bitmap(Width, Height))
            {
                DrawToBitmap(bmp, new Rectangle(Point.Empty, Size));   // repintado limpio del mismo estado
                bmp.Save(Path.Combine(dir, string.Format("{0}-{1}-limpio.png", i, navBar.Items[i])));
            }
            if (page != null)
                foreach (Control c in Descendants(page))
                    if (c.Visible && (c is CheckBox || c is Label) && c.Text.Length > 0)
                        File.AppendAllText(Path.Combine(dir, "controles.txt"), string.Format("{0}\t{1}\t{2}\t{3}\r\n",
                            navBar.Items[i], c.GetType().Name, page.RectangleToClient(c.RectangleToScreen(c.ClientRectangle)), c.Text));
        }
        Hide();
    }

    // "--revisar <carpeta> [ancho x alto]": cada página entera (con las opciones avanzadas abiertas) como PNG y
    // solapes.txt con los controles que se pisan o que se salen de su contenedor. No guarda nada.
    public int Review(string dir, Size size)
    {
        previewOnly = true;
        Directory.CreateDirectory(dir);
        StartPosition = FormStartPosition.Manual;
        Location = new Point(-6000, -6000);
        ShowInTaskbar = false;
        if (!size.IsEmpty) Size = size;
        Show();
        var report = new StringBuilder();
        int problems = 0;
        for (int i = 0; i < navBar.Items.Count; i++)
        {
            navBar.SelectedIndex = i;
            Application.DoEvents();
            var page = FindScrollable(this);
            if (page == null) continue;
            foreach (Control c in Descendants(page).ToList())
                if ("advanced".Equals(c.Tag) && c.Text.StartsWith("▸")) ((Button)c).PerformClick();
            Application.DoEvents();
            page.PerformLayout();
            Application.DoEvents();
            var leaves = Descendants(page).Where(c => c.Visible && IsVisibleChain(c, page) &&
                                                      !(c is TableLayoutPanel || c is FlowLayoutPanel || (c is Panel && !(c is NumericUpDown))))
                                          .ToList();
            // Ancestros de los controles con varias piezas (NumericUpDown, ComboBox...) no cuentan dos veces.
            leaves = leaves.Where(c => !leaves.Any(o => o != c && o.Contains(c))).ToList();
            var rects = leaves.Select(c => page.RectangleToClient(c.RectangleToScreen(c.ClientRectangle))).ToList();
            for (int a = 0; a < leaves.Count; a++)
            {
                var ra = rects[a];
                if (ra.Width <= 0 || ra.Height <= 0) continue;
                // Se sale de su contenedor (texto cortado o control fuera de la página).
                var parent = leaves[a].Parent;
                var pr = page.RectangleToClient(parent.RectangleToScreen(parent.ClientRectangle));
                if (!(parent is Form) && (ra.Right > pr.Right + 1 || ra.Bottom > pr.Bottom + 1))
                {
                    problems++;
                    report.AppendFormat("{0}\tFUERA\t{1} «{2}» {3} en {4}\r\n", navBar.Items[i], leaves[a].GetType().Name, Short(leaves[a].Text), ra, pr);
                }
                for (int b = a + 1; b < leaves.Count; b++)
                {
                    var inter = Rectangle.Intersect(ra, rects[b]);
                    if (inter.Width > 2 && inter.Height > 2)
                    {
                        problems++;
                        if (Environment.GetEnvironmentVariable("AC6_REVISAR_ORDEN") == "1" && !report.ToString().Contains("ORDEN"))
                        {
                            report.Append("ORDEN\r\n");
                            int k = 0;
                            foreach (Control x in leaves[a].Parent.Controls)
                                report.AppendFormat("  {0} {1} «{2}» visible={3}\r\n", k++, x.GetType().Name, Short(x.Text), x.Visible);
                        }
                        report.AppendFormat("{0}\tSOLAPE\t{1} «{2}» {3} {7}  con  {4} «{5}» {6} {8}\r\n", navBar.Items[i],
                                            leaves[a].GetType().Name, Short(leaves[a].Text), ra,
                                            leaves[b].GetType().Name, Short(leaves[b].Text), rects[b], Cell(leaves[a]), Cell(leaves[b]));
                    }
                }
            }
            // La página entera: el contenido desplazable a su altura completa.
            var content = page.Controls.Count > 0 ? page.Controls[0] : page;
            int h = Math.Max(content.Height, page.ClientSize.Height), w = page.ClientSize.Width;
            using (var bmp = new Bitmap(w, Math.Min(h, 12000)))
            {
                var old = page.AutoScrollPosition;
                page.AutoScrollPosition = Point.Empty;
                content.DrawToBitmap(bmp, new Rectangle(0, 0, w, bmp.Height));
                bmp.Save(Path.Combine(dir, string.Format("{0}-{1}.png", i, navBar.Items[i])));
            }
        }
        report.Insert(0, string.Format("Tamaño {0}: {1} problemas\r\n", Size, problems));
        File.WriteAllText(Path.Combine(dir, "solapes.txt"), report.ToString(), new UTF8Encoding(false));
        Hide();
        return problems;
    }

    static string Cell(Control c)
    {
        var t = c.Parent as TableLayoutPanel;
        if (t == null) return "";
        var p = t.GetPositionFromControl(c);
        return string.Format("[n.º {0}, fila {1} col {2}, span {3}]", t.Controls.IndexOf(c), p.Row, p.Column, t.GetColumnSpan(c));
    }

    static bool IsVisibleChain(Control c, Control top)
    {
        for (var p = c; p != null && p != top; p = p.Parent) if (!p.Visible) return false;
        return true;
    }

    static string Short(string s) { s = (s ?? "").Replace("\n", " ").Replace("\r", ""); return s.Length > 40 ? s.Substring(0, 40) + "…" : s; }

    static IEnumerable<Control> Descendants(Control c)
    {
        foreach (Control child in c.Controls)
        {
            yield return child;
            foreach (var d in Descendants(child)) yield return d;
        }
    }

    static ScrollableControl FindScrollable(Control c)
    {
        foreach (Control child in c.Controls)
        {
            if (!child.Visible) continue;
            var sc = child as ScrollableControl;
            if (sc != null && sc.AutoScroll && sc.DisplayRectangle.Height > sc.ClientSize.Height + 4) return sc;
            var deeper = FindScrollable(child);
            if (deeper != null) return deeper;
        }
        return null;
    }

    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
    [DllImport("gdi32.dll")] static extern int GetDeviceCaps(IntPtr hdc, int index);

    void CaptureScreen(string file)
    {
        Refresh();
        System.Threading.Thread.Sleep(150);
        float k = PhysicalScale();
        var phys = new Rectangle((int)(Left * k), (int)(Top * k), (int)(Width * k), (int)(Height * k));
        using (var big = new Bitmap(phys.Width, phys.Height))
        {
            using (var gb = Graphics.FromImage(big)) gb.CopyFromScreen(phys.Location, Point.Empty, phys.Size);
            using (var bmp = new Bitmap(Width, Height))
            {
                using (var g = Graphics.FromImage(bmp))
                {
                    g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                    g.DrawImage(big, new Rectangle(Point.Empty, Size));
                }
                bmp.Save(file);
            }
        }
    }

    static float PhysicalScale()
    {
        using (var g = Graphics.FromHwnd(IntPtr.Zero))
        {
            IntPtr hdc = g.GetHdc();
            int logical = GetDeviceCaps(hdc, 10 /* VERTRES */), physical = GetDeviceCaps(hdc, 117 /* DESKTOPVERTRES */);
            g.ReleaseHdc(hdc);
            return logical > 0 ? (float)physical / logical : 1f;
        }
    }

    protected override CreateParams CreateParams
    {
        get
        {
            var cp = base.CreateParams;
            cp.ClassStyle |= 0x20000;   // CS_DROPSHADOW
            cp.Style |= 0x20000;        // WS_MINIMIZEBOX
            return cp;
        }
    }

    protected override void OnLayout(LayoutEventArgs e)
    {
        base.OnLayout(e);
        rClose = new Rectangle(ClientSize.Width - 46, 0, 46, 34);
        rMin = new Rectangle(ClientSize.Width - 92, 0, 46, 34);
    }

    protected override void OnShown(EventArgs e)
    {
        if (ShowInTaskbar)
        {
            const int WM_SETICON = 0x0080;
            // Set the native icons after WinForms has finished showing the borderless window.
            SendMessage(Handle, WM_SETICON, IntPtr.Zero, Icon.Handle);
            SendMessage(Handle, WM_SETICON, new IntPtr(1), Icon.Handle);
        }
        base.OnShown(e);
        UpdateShape();
    }

    // ---------------------------------------------------------------- cambiar de tamaño
    // La ventana no tiene marco de Windows: los bordes (Border px) y las esquinas se
    // arrastran con WM_NCHITTEST; doble clic en la cabecera maximiza o restaura.
    const int Border = 6;

    // Tamaño, posición y maximizado que eligió el usuario: configurar-ventana.txt junto al exe.
    string PlacementFile { get { return Path.Combine(root, "configurar-ventana.txt"); } }

    void LoadPlacement()
    {
        try
        {
            if (!File.Exists(PlacementFile)) return;
            var v = File.ReadAllText(PlacementFile).Trim().Split(' ').Select(x => int.Parse(x, CultureInfo.InvariantCulture)).ToArray();
            if (v.Length < 5) return;
            var r = new Rectangle(v[0], v[1], Math.Max(MinimumSize.Width, v[2]), Math.Max(MinimumSize.Height, v[3]));
            // solo si la cabecera queda dentro de alguna pantalla (monitor desconectado, etc.)
            var head = new Rectangle(r.X + 40, r.Y + 10, Math.Max(1, r.Width - 80), 40);
            if (!Screen.AllScreens.Any(sc => sc.WorkingArea.IntersectsWith(head))) return;
            StartPosition = FormStartPosition.Manual;
            Bounds = r;
            if (v[4] == 1) WindowState = FormWindowState.Maximized;
        }
        catch { }
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        base.OnFormClosing(e);
        try
        {
            var r = WindowState == FormWindowState.Normal ? Bounds : RestoreBounds;
            File.WriteAllText(PlacementFile, string.Format(CultureInfo.InvariantCulture, "{0} {1} {2} {3} {4}",
                r.X, r.Y, r.Width, r.Height, WindowState == FormWindowState.Maximized ? 1 : 0));
        }
        catch { }
    }

    void UpdateShape()
    {
        try
        {
            if (WindowState == FormWindowState.Maximized) Region = null;
            else Region = Region.FromHrgn(CreateRoundRectRgn(0, 0, Width + 1, Height + 1, 14, 14));
        }
        catch { }
    }

    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (IsHandleCreated) MaximizedBounds = Screen.FromHandle(Handle).WorkingArea;
        UpdateShape();
        Invalidate();
    }

    protected override void WndProc(ref Message m)
    {
        const int WM_NCHITTEST = 0x84;
        if (m.Msg == WM_NCHITTEST && WindowState == FormWindowState.Normal)
        {
            base.WndProc(ref m);
            long lp = m.LParam.ToInt64();
            var p = PointToClient(new Point((short)(lp & 0xFFFF), (short)((lp >> 16) & 0xFFFF)));
            bool l = p.X < Border, r = p.X >= ClientSize.Width - Border;
            bool t = p.Y < Border, b = p.Y >= ClientSize.Height - Border;
            int hit = t && l ? 13 : t && r ? 14 : b && l ? 16 : b && r ? 17 : l ? 10 : r ? 11 : t ? 12 : b ? 15 : 0;
            if (hit != 0) m.Result = (IntPtr)hit;
            return;
        }
        base.WndProc(ref m);
    }

    protected override void OnMouseDoubleClick(MouseEventArgs e)
    {
        base.OnMouseDoubleClick(e);
        if (e.Button == MouseButtons.Left && e.Y < HeaderH && !rClose.Contains(e.Location) && !rMin.Contains(e.Location))
            WindowState = WindowState == FormWindowState.Maximized ? FormWindowState.Normal : FormWindowState.Maximized;
    }

    [DllImport("gdi32.dll")] static extern IntPtr CreateRoundRectRgn(int l, int t, int r, int b, int w, int h);
    [DllImport("user32.dll")] static extern bool ReleaseCapture();
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        bool c = rClose.Contains(e.Location), m = rMin.Contains(e.Location);
        if (c != hoverClose || m != hoverMin) { hoverClose = c; hoverMin = m; Invalidate(new Rectangle(rMin.X, 0, 92, 34)); }
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        if (hoverClose || hoverMin) { hoverClose = hoverMin = false; Invalidate(new Rectangle(rMin.X, 0, 92, 34)); }
    }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        if (e.Button != MouseButtons.Left) return;
        if (rClose.Contains(e.Location)) { Close(); return; }
        if (rMin.Contains(e.Location)) { WindowState = FormWindowState.Minimized; return; }
        if (e.Y < HeaderH) { ReleaseCapture(); SendMessage(Handle, 0xA1, (IntPtr)2, IntPtr.Zero); }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
        int W = ClientSize.Width;
        var head = new Rectangle(0, 0, W, HeaderH);
        g.DrawImageUnscaled(HeaderArt.Get(new Size(W, HeaderH)), Point.Empty);

        using (var b = new SolidBrush(Theme.Accent)) g.FillRectangle(b, 28, 24, 26, 3);
        Theme.DrawSpaced(g, L.T("AC6RECOMP  ·  ACE COMBAT 6  ·  FIRES OF LIBERATION"), Theme.Label, Theme.Muted, 64, 17, 1.5f);
        using (var b = new SolidBrush(Theme.Ink)) g.DrawString(L.T(Edition.Title), Theme.Title, b, 25, 36);
        using (var pen = new Pen(Theme.Line)) g.DrawLine(pen, 0, HeaderH - 1, W, HeaderH - 1);

        if (hoverMin) using (var b = new SolidBrush(Color.FromArgb(40, 255, 255, 255))) g.FillRectangle(b, rMin);
        if (hoverClose) using (var b = new SolidBrush(Color.FromArgb(220, 196, 43, 28))) g.FillRectangle(b, rClose);
        using (var pen = new Pen(Theme.Ink, 1f))
        {
            int cx = rClose.X + rClose.Width / 2, cy = rClose.Y + rClose.Height / 2, r = 5;
            g.DrawLine(pen, cx - r, cy - r, cx + r, cy + r);
            g.DrawLine(pen, cx - r, cy + r, cx + r, cy - r);
            int mx = rMin.X + rMin.Width / 2, my = rMin.Y + rMin.Height / 2;
            g.DrawLine(pen, mx - r, my, mx + r, my);
        }
        using (var pen = new Pen(Theme.Line)) g.DrawRectangle(pen, 0, 0, W - 1, ClientSize.Height - 1);
    }

    // ------------------------------------------------------------ ayudas
    static TableLayoutPanel Grid()
    {
        var t = new SmoothTable();
        t.Dock = DockStyle.Fill;
        t.AutoScroll = true;
        t.ColumnCount = 2;
        t.Padding = new Padding(2, 4, 12, 12);
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 230));
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        return t;
    }

    void Row(TableLayoutPanel t, string label, Control c, string tip)
    {
        var l = new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(3, 6, 3, 2) };
        c.Anchor = AnchorStyles.Left;
        if (c is ComboBox || c is TrackBar || "stretch".Equals(c.Tag))
        {
            // Se estiran con la ventana: mínimo 300, tope 640 para que no queden enormes.
            c.Anchor = AnchorStyles.Left | AnchorStyles.Right;
            c.MinimumSize = new Size(300, c is TrackBar ? 32 : 0);
            c.MaximumSize = new Size(c is TableLayoutPanel ? 860 : 640, 0);
        }
        t.Controls.Add(l);
        t.Controls.Add(c);
        if (tip == null) return;
        // La descripción, siempre a la vista debajo de la opción.
        c.Margin = new Padding(c.Margin.Left, c.Margin.Top, c.Margin.Right, 3);
        t.Controls.Add(new Label { AutoSize = true, Margin = new Padding(0) });
        t.Controls.Add(new Label { Text = tip, AutoSize = true, Tag = "muted", Font = Theme.Hint, ForeColor = Theme.Muted,
                                   Anchor = AnchorStyles.Left | AnchorStyles.Right, MaximumSize = new Size(760, 0),
                                   Margin = new Padding(c is CheckBox ? 26 : 3, c is CheckBox ? 0 : 2, 3, 5) });
    }

    static void Header(TableLayoutPanel t, string text)
    {
        var l = new Label { Text = text, Font = Theme.Section, ForeColor = Theme.Accent2, Tag = "header", AutoSize = true };
        l.Margin = new Padding(3, t.Controls.Count == 0 ? 0 : 12, 3, 4);
        t.Controls.Add(l);
        t.SetColumnSpan(l, 2);
    }

    // Lo que se añade después queda plegado bajo «Opciones avanzadas».
    void Advanced(TableLayoutPanel t)
    {
        var b = SmallButton(L.T("▸  Opciones avanzadas"), null);
        b.Margin = new Padding(3, 14, 3, 4);
        b.Tag = "advanced";
        b.Click += delegate
        {
            int from = t.Controls.IndexOf(b) + 1;
            bool show = b.Text[0] == '▸';
            t.SuspendLayout();
            for (int i = from; i < t.Controls.Count; i++) t.Controls[i].Visible = show;
            b.Text = (show ? "▾" : "▸") + b.Text.Substring(1);
            t.ResumeLayout();
        };
        t.Controls.Add(b);
        t.SetColumnSpan(b, 2);
    }

    // Fija la celda de cada control tal como la pondría la tabla ahora. Sin esto, un control que se crea oculto
    // (bajo «Opciones avanzadas») puede cambiar de orden en la colección cuando Windows recrea su ventana (pasaba con
    // los desplegables de «Reasignar botones»: quedaban de dos en dos, encima de otras filas, y sus etiquetas debajo).
    public static void PinCells(TableLayoutPanel t)
    {
        int cols = Math.Max(1, t.ColumnCount), row = 0, col = 0;
        foreach (Control c in t.Controls)
        {
            var at = t.GetCellPosition(c);
            if (at.Row >= 0 || at.Column >= 0) return;   // ya hay posiciones fijas: se deja como está
        }
        foreach (Control c in t.Controls.Cast<Control>().ToList())
        {
            int span = Math.Min(cols, Math.Max(1, t.GetColumnSpan(c)));
            if (col + span > cols) { row++; col = 0; }
            t.SetCellPosition(c, new TableLayoutPanelCellPosition(col, row));
            col += span;
            if (col >= cols) { row++; col = 0; }
        }
    }

    static void FoldAdvanced(TableLayoutPanel t)
    {
        PinCells(t);
        bool after = false;
        foreach (Control c in t.Controls)
        {
            if (after) c.Visible = false;
            if ("advanced".Equals(c.Tag)) after = true;
        }
    }

    void Note(TableLayoutPanel t, string text)
    {
        var l = new Label { Text = text, AutoSize = true, Tag = "muted", Font = Theme.Hint, ForeColor = Theme.Muted,
                            Anchor = AnchorStyles.Left | AnchorStyles.Right, MaximumSize = new Size(760, 0) };
        l.Margin = new Padding(3, 2, 3, 6);
        t.Controls.Add(new Label { AutoSize = true });
        t.Controls.Add(l);
    }

    // La rueda desplaza la página; no cambia el valor de la opción que haya debajo del puntero.
    static void WheelScrollsPage(Control c)
    {
        c.MouseWheel += (o, e) =>
        {
            var combo = c as ComboBox;
            if (combo != null && combo.DroppedDown) return;
            var handled = e as HandledMouseEventArgs;
            if (handled != null) handled.Handled = true;
            for (var p = c.Parent; p != null; p = p.Parent)
            {
                var sc = p as ScrollableControl;
                if (sc == null || !sc.AutoScroll || !sc.VerticalScroll.Visible) continue;
                sc.AutoScrollPosition = new Point(0, -sc.AutoScrollPosition.Y - e.Delta);
                return;
            }
        };
    }

    static ComboBox Combo(params string[] items)
    {
        var c = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList };
        c.Items.AddRange(items);
        WheelScrollsPage(c);
        return c;
    }

    static CheckBox Check(string text) { return new DarkCheckBox { Text = text, AutoSize = true }; }

    static TrackBar Slider(int min, int max)
    {
        var c = new TrackBar { Minimum = min, Maximum = max, TickFrequency = Math.Max(1, (max - min) / 10), AutoSize = false, Height = 32, TickStyle = TickStyle.None };
        WheelScrollsPage(c);
        return c;
    }

    static NumericUpDown Num(int min, int max)
    {
        var c = new NumericUpDown { Minimum = min, Maximum = max, Width = 90 };
        WheelScrollsPage(c);
        return c;
    }

    Control PathRow(TextBox box, string buttonText, Action pick, Action clear)
    {
        // Botones compactos, de la altura de la caja de texto: filas alineadas y parejas.
        var f = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, RowCount = 1,
                                       ColumnCount = clear != null ? 3 : 2, Margin = new Padding(0, 2, 0, 2), Tag = "stretch" };
        f.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        f.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        if (clear != null) f.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        box.Margin = new Padding(3, 3, 6, 3);
        box.Width = 200;
        box.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        f.Controls.Add(box, 0, 0);
        f.Controls.Add(SmallButton(buttonText, pick), 1, 0);
        if (clear != null) f.Controls.Add(SmallButton(L.T("Por defecto"), clear), 2, 0);
        return f;
    }

    static Button SmallButton(string text, Action click)
    {
        var b = Theme.MakeButton(text, false, 96);
        b.AutoSize = false;
        b.Size = new Size(Math.Max(96, TextRenderer.MeasureText(text, Theme.ButtonFont).Width + 24), 27);
        b.Margin = new Padding(0, 1, 6, 1);
        if (click != null) b.Click += delegate { click(); };
        return b;
    }

    TabPage Page(string title, TableLayoutPanel grid)
    {
        var p = new TabPage(title);
        // La tabla crece hacia abajo (filas a su altura) dentro de un panel con barra de
        // desplazamiento: si las opciones no caben en la ventana, aparece el scroll.
        // (Antes la tabla hacía su propio AutoScroll con una fila de relleno al 100 % y
        // creía que todo cabía: las últimas opciones quedaban cortadas y sin barra.)
        grid.AutoScroll = false;
        grid.Dock = DockStyle.Top;
        grid.AutoSize = true;
        grid.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        int cell = 0;
        foreach (Control c in grid.Controls)
        {
            int span = Math.Min(2, grid.GetColumnSpan(c));
            if (cell % 2 != 0 && cell % 2 + span > 2) cell++;
            cell += span;
        }
        int rows = (cell + 1) / 2;
        grid.RowStyles.Clear();
        for (int i = 0; i < rows; i++) grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        grid.RowCount = rows;
        var scroll = new SmoothPanel { Dock = DockStyle.Fill, AutoScroll = true };
        FoldAdvanced(grid);
        scroll.Controls.Add(grid);
        p.Controls.Add(scroll);
        return p;
    }

    string DefaultSaves { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "ac6recomp"); } }
    string DefaultDlc { get { return Path.Combine(root, "dlc"); } }

    // ------------------------------------------------------------ compilación (Builder.cs)
    Label lbBuild;

    void RefreshBuild()
    {
        if (!Builder.SourceAvailable)
        {
            lbBuild.Text = L.T("No está el código del port (") + Edition.Dev + L.T("\\Source junto al juego, o 'source' dentro de su carpeta).");
            return;
        }
        var st = Builder.ReadStamp();
        string v;
        string s = st.TryGetValue("built", out v) ? L.T("Compilado para esta PC el ") + v + "." : L.T("Versión genérica (x86-64-v3).");
        if (st.TryGetValue("cpu", out v)) s += "\nProcesador: " + v.Split('|')[0].Trim();
        string why = Builder.RebuildReason();
        s += why != null ? "\n" + why : L.T("\nAl día: no hace falta recompilar.");
        s += L.T("\nCódigo: ") + (Payload.Id != null ? L.T("incluido en este programa (") + Payload.Id.Substring(0, 8) + ")" : Builder.Src);
        lbBuild.Text = s;
    }

    void BuildNow()
    {
        if (!Builder.SourceAvailable) { RefreshBuild(); return; }
        // Las bibliotecas de Microsoft de las herramientas incluidas las baja la propia compilación.
        var missing = Builder.MissingTools().Where(m => m.WingetId != Builder.MsDownload).ToList();
        // Las bibliotecas de C++ y del Windows SDK (no se pueden incluir) las baja la compilación sola, sin preguntar.
        // Todo va en el kit incluido (sin Visual Studio ni instalaciones): si falta algo, solo se avisa.
        if (missing.Count > 0)
        {
            string list = string.Join("\n", missing.Select(m => "  · " + m.Name + (m.Note != null ? " — " + m.Note : "")).ToArray());
            MessageBox.Show(this, L.T("Faltan herramientas para compilar:\n\n") + list, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        // La compilación usa la ISO del configurador aunque no se haya pulsado Guardar; si no hay, se busca en la PC.
        string iso = tbIso.Text.Trim();
        if (iso.Length == 0 || !File.Exists(iso))
        {
            iso = Launcher.SearchIso(root);
            if (iso == null) { PickIso(); iso = tbIso.Text.Trim(); }
            if (iso.Length == 0 || !File.Exists(iso))
            {
                MessageBox.Show(this, L.T("Sin la ISO de Ace Combat 6 no se pueden sacar los datos del juego. Elígela en «Imagen del disco»."),
                                Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            tbIso.Text = iso;
        }
        var info = Launcher.ReadIso(iso);
        if ((info == null || !info.IsAc6) &&
            MessageBox.Show(this, L.T("La ISO elegida ") + Launcher.Describe(iso) + ":\n" + iso + L.T("\n\n¿Compilar igualmente con ella?"),
                            Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
            return;
        if (info != null && info.IsAc6 && !info.SameAsPort &&
            MessageBox.Show(this, L.T("La ISO es ") + Launcher.Describe(iso) + L.T(".\n\nPuede que no funcione. ¿Compilar igualmente?"),
                            Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
            return;
        try
        {
            // Solo estas claves, sobre el archivo tal como esté (el resto de la ventana sigue sin guardar).
            var t = new Toml(Launcher.TomlPath(root));
            if (!t.Exists) t = cfg.Copy();
            foreach (var d in new[] { t, cfg })
            {
                d.SetString("game_iso", iso);
                // El idioma elegido decide si se crea la traducción al español (aunque no se haya pulsado Guardar).
                d.SetInt("user_language", Langs[cbLang.SelectedIndex]);
                if (DiscLangs[cbLang.SelectedIndex].Length > 0) d.SetString("ac6_disc_text_language", DiscLangs[cbLang.SelectedIndex]);
                else d.Remove("ac6_disc_text_language");
            }
            t.Save();
        }
        catch (Exception ex) { MessageBox.Show(this, L.T("No se pudo guardar la ruta de la ISO: ") + ex.Message, Text); return; }
        string reason = Builder.RebuildReason() ?? L.T("Ya está compilado para esta PC; se vuelve a compilar igualmente.");
        using (var f = new BuildForm(reason)) f.ShowDialog(this);
        RefreshBuild();
    }

    // ------------------------------------------------------------ páginas
    TabPage GameTab()
    {
        var t = Grid();
        Header(t, L.T("Disco y contenido"));
        Row(t, L.T("Imagen del disco (.iso)"), PathRow(tbIso, L.T("Elegir…"), PickIso, null),
            L.T("La ISO de tu Ace Combat 6 (USA). También vale una carpeta 'assets' con los archivos del disco junto al exe."));
        Row(t, L.T("Carpeta de DLC"), PathRow(tbDlc, L.T("Elegir…"), delegate { PickFolder(tbDlc, L.T("Carpeta con los paquetes de DLC")); },
                                         delegate { tbDlc.Text = ""; }),
            L.T("Paquetes de DLC (aviones, misiones). Vacío = carpeta 'dlc' junto al exe."));
        Row(t, L.T("Project Wingman"), PathRow(tbPw, L.T("Elegir…"), PickWingman, delegate { tbPw.Text = ""; }),
            L.T("Opcional: de tu copia sale el avión adicional (Harrier) al compilar. Vacío = se busca en Steam."));
        // Abrir, Cambiar y Por defecto en la misma fila que la carpeta (antes Cambiar y Por defecto salían sueltos,
        // sin etiqueta, al final de «En partida»).
        var saves = (TableLayoutPanel)PathRow(tbSaves, L.T("Abrir"), OpenSaves, null);
        saves.ColumnCount = 4;
        saves.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        saves.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        saves.Controls.Add(SmallButton(L.T("Cambiar…"), delegate { ChangeSavesDir(); }), 2, 0);
        saves.Controls.Add(SmallButton(L.T("Por defecto"), delegate { ChangeSavesDir(DefaultSaves); }), 3, 0);
        Row(t, L.T("Carpeta de partidas"), saves,
            L.T("Donde el juego guarda tus partidas. Al cambiarla, si la nueva está vacía ofrece copiar las actuales; la anterior nunca se modifica."));
        ckSkipIntro = Check(L.T("Saltar la intro"));
        Row(t, "", ckSkipIntro, L.T("Va directo a la pantalla de título, sin logotipos ni vídeos."));
        Header(t, L.T("Idioma"));
        cbLang = Combo("English", L.T("日本語 (japonés)"), L.T("Español (neutro, traducción propia)"), L.T("Español (España, texto del disco)"), L.T("Français (texto del disco)"), L.T("Deutsch (texto del disco)"), L.T("Italiano (texto del disco)"));
        Row(t, L.T("Idioma del juego"), cbLang, L.T("Cambia los textos. Las voces y los vídeos siguen en inglés (o japonés)."));
        Header(t, L.T("En partida"));
        ckFps = Check(L.T("Contador de FPS"));
        Row(t, "", ckFps, L.T("Muestra los FPS y los milisegundos por cuadro. Verde: 57 o más; amarillo: 45-56; rojo: menos de 45."));
        cbFpsCorner = Combo(L.T("Arriba a la izquierda"), L.T("Arriba a la derecha"), L.T("Abajo a la izquierda"), L.T("Abajo a la derecha"));
        ckFps.CheckedChanged += delegate { cbFpsCorner.Enabled = ckFps.Checked; };
        Row(t, L.T("Posición del contador"), cbFpsCorner, L.T("Esquina de la pantalla donde se ve el contador."));
        ckQuickSlots = Check(L.T("Guardado rápido: F5 guarda, F9 restaura"));
        Row(t, "", ckQuickSlots, L.T("Copia tu progreso entre misiones (no el vuelo) en una ranura con fecha. Al restaurar se guarda antes la partida actual; se carga desde la pantalla de título."));
        ckQuickRetry = Check(L.T("Reintentar misión con F7"));
        Row(t, "", ckQuickRetry, L.T("Reinicia la misión desde el principio, como RETRY del menú de pausa."));
        ckMedia = Check(L.T("Grabar video con F8 y capturar con F12"));
        Row(t, "", ckMedia, L.T("F8 empieza y termina un video MP4 con sonido (carpeta videos); F12 guarda una captura PNG (carpeta capturas), dentro de la carpeta del juego."));
        ckSession = Check(L.T("Registro de rendimiento"));
        Row(t, "", ckSession, L.T("Al cerrar el juego apunta FPS, tirones y memoria de la sesión en la carpeta rendimiento (resumen.txt e historial.csv)."));
        GameExtras(t);
        Advanced(t);
        ckPerf = Check(L.T("Modo rendimiento"));
        Row(t, "", ckPerf, L.T("Sin diagnósticos ni registro detallado. Desactívalo solo para informar de un fallo."));
        cbWait = Combo(L.T("Espera activa"), L.T("Ceder el núcleo"), L.T("Ceder y dormir"), L.T("Ceder solo fuera del vuelo"));
        Row(t, L.T("Espera del juego a la GPU"), cbWait, L.T("Cómo espera el juego cuando la GPU va por detrás. Ceder el núcleo usa menos CPU; la espera activa responde antes."));
        ckStamp = Check(L.T("Mostrar la versión en una esquina"));
        Row(t, "", ckStamp, L.T("Útil para saber con qué compilación se hizo una captura."));
        return Page(L.T("Juego"), t);
    }

    // Los mismos perfiles que el menú F4 (kPresets de ac6_menu.cpp). Id: el valor de ac6_pc_profile.
    internal sealed class Profile
    {
        public string Id, Name, Effect, Quality; public double Scale; public bool Terrain, FullFx, Remaster; public int Aniso; public double Lod;
    }
    internal static readonly Profile[] Profiles =
    {
        new Profile { Id = "consola", Name = L.T("Consola - como en Xbox 360"), Effect = "bilinear", Quality = "manual", Scale = 1, Aniso = -1, Lod = 1 },
        new Profile { Id = "rendimiento", Name = L.T("Rendimiento - equipos modestos o portátiles"), Effect = "fsr3", Quality = "performance", Scale = 1, Aniso = 2, Lod = 1 },
        new Profile { Id = "equilibrado", Name = L.T("Equilibrado - buena imagen, GPU media"), Effect = "fsr3", Quality = "quality", Scale = 1, Terrain = true, Aniso = 4, Lod = 1 },
        new Profile { Id = "calidad", Name = L.T("Calidad - resolución de la pantalla"), Effect = "fsr3", Quality = "native", Scale = 1, Terrain = true, FullFx = true, Remaster = true, Aniso = 5, Lod = 1.5 },
        new Profile { Id = "ultra", Name = L.T("Ultra - por encima de la pantalla (GPU potente)"), Effect = "lanczos", Quality = "manual", Scale = 3, Terrain = true, FullFx = true, Remaster = true, Aniso = 5, Lod = 2 },
    };
    ComboBox cbProfile;
    bool applyingProfile;

    internal static bool IsTemporal(string e) { return e == "fsr3" || e == "dlss" || e == "xess"; }
    // DLSS y XeSS cuentan como el FSR 3.1.6 de los perfiles (mismo papel y coste parecido).
    internal static bool SameEffect(string current, string profile)
    {
        return current == profile || (profile == "fsr3" && IsTemporal(current));
    }

    // El perfil que eligió la medición al compilar (ac6_pc_profile) lleva la marca «tu PC», como en el menú F4.
    void MarkMeasuredProfile()
    {
        if (cbProfile == null || cbProfile.Items.Count < Profiles.Length) return;
        string id = cfg.GetString("ac6_pc_profile", "");
        bool keep = applyingProfile;
        applyingProfile = true;
        int sel = cbProfile.SelectedIndex;
        for (int i = 0; i < Profiles.Length; i++)
        {
            string name = Profiles[i].Name + (Profiles[i].Id == id ? L.T(" · recomendado para tu PC") : "");
            if ((string)cbProfile.Items[i] != name) cbProfile.Items[i] = name;
        }
        cbProfile.SelectedIndex = sel;
        applyingProfile = keep;
    }

    void ApplyProfile(Profile p)
    {
        applyingProfile = true;
        // Los perfiles temporales van con FSR 3.1.6; si ya se usa DLSS o XeSS (mismo coste, otra tarjeta), se queda.
        if (!(p.Effect == "fsr3" && IsTemporal(Effects[Math.Max(0, cbEffect.SelectedIndex)])))
            cbEffect.SelectedIndex = Array.IndexOf(Effects, p.Effect);
        cbQuality.SelectedIndex = Array.IndexOf(Qualities, p.Quality);
        cbRes.SelectedIndex = Array.IndexOf(Scales, p.Scale);
        ckTerrain.Checked = p.Terrain; ckFullFx.Checked = p.FullFx; ckRemaster.Checked = p.Remaster;
        cbAniso.SelectedIndex = Array.IndexOf(Aniso, p.Aniso);
        cbLod.SelectedIndex = Array.IndexOf(LodScales, p.Lod);
        applyingProfile = false;
        MatchProfile();
    }

    // Marca el perfil que coincide con lo elegido; si ninguno, «Personalizado».
    void MatchProfile()
    {
        if (applyingProfile || cbLod == null || cbLod.SelectedIndex < 0) return;
        int at = Array.FindIndex(Profiles, p => SameEffect(Effects[Math.Max(0, cbEffect.SelectedIndex)], p.Effect) &&
            cbQuality.SelectedIndex == Array.IndexOf(Qualities, p.Quality) &&
            (p.Quality != "manual" || cbRes.SelectedIndex == Array.IndexOf(Scales, p.Scale)) &&
            ckTerrain.Checked == p.Terrain && ckFullFx.Checked == p.FullFx && ckRemaster.Checked == p.Remaster &&
            cbAniso.SelectedIndex == Array.IndexOf(Aniso, p.Aniso) && cbLod.SelectedIndex == Array.IndexOf(LodScales, p.Lod));
        applyingProfile = true;
        cbProfile.SelectedIndex = at < 0 ? Profiles.Length : at;
        applyingProfile = false;
    }

    TabPage GraphicsTab()
    {
        var t = Grid();
        Header(t, L.T("Perfil gráfico"));
        cbProfile = Combo(Profiles.Select(p => p.Name).Concat(new[] { L.T("Personalizado") }).ToArray());
        Row(t, L.T("Perfil"), cbProfile, L.T("Ajusta de una vez la resolución, el escalado y el detalle. Después puedes cambiar cualquier opción."));
        cbProfile.SelectedIndexChanged += delegate
        {
            if (!applyingProfile && cbProfile.SelectedIndex >= 0 && cbProfile.SelectedIndex < Profiles.Length) ApplyProfile(Profiles[cbProfile.SelectedIndex]);
        };
        Header(t, L.T("Resolución y escalado"));
        cbEffect = Combo("Bilineal - suave", L.T("AMD CAS - realce de nitidez"), L.T("AMD FSR 1.0 - espacial, bordes nítidos"), L.T("AMD FSR 3.1.6 - temporal"), L.T("Lanczos - nítido al ampliar o reducir"),
                         L.T("NVIDIA DLSS - temporal (GeForce RTX)"), L.T("Intel XeSS - temporal"), L.T("NVIDIA NIS - espacial con nitidez"));
        Row(t, L.T("Escalado"), cbEffect, L.T("Cómo se lleva la imagen a tu pantalla. Los temporales (FSR 3.1.6, DLSS, XeSS) combinan varios cuadros: suavizan mejor los bordes y dejan la interfaz nítida. Los espaciales son más ligeros. Si tu tarjeta no admite DLSS o XeSS, se usa FSR 3.1.6."));
        cbQuality = Combo(L.T("Manual - la resolución interna elegida"), L.T("Nativa - solo antialiasing"), "Calidad - 1.5x", "Equilibrado - 1.7x", "Rendimiento - 2x", "Ultrarrendimiento - 3x");
        Row(t, L.T("Calidad del escalado"), cbQuality, L.T("Cuánto se reduce la resolución interna respecto a tu pantalla. Menos resolución, más FPS. Solo con FSR, DLSS, XeSS o NIS."));
        cbRes = Combo(L.T("1x - 1280x720 (como la consola)"), "1.25x - 1600x900 (Vulkan)", "1.5x - 1920x1080 (Vulkan)", "2x - 2560x1440", "2.5x - 3200x1800 (Vulkan)", "3x - 3840x2160 (4K)", "4x - 5120x2880", L.T("Personalizada"));
        Row(t, L.T("Resolución interna"), cbRes, L.T("A la que se dibuja el juego; es lo que más carga la GPU. Se usa con la calidad «Manual»."));
        tbSharp = Slider(0, 100);
        Row(t, L.T("Nitidez"), tbSharp, L.T("Realce de bordes de CAS, FSR y NIS. DLSS y XeSS no la usan."));
        Header(t, L.T("Detalle"));
        ckTerrain = Check(L.T("Terreno HD"));
        Row(t, "", ckTerrain, L.T("El doble de detalle en el suelo que en la consola. Cuesta GPU."));
        ckFullFx = Check(L.T("Nubes, humo y explosiones a resolución completa"));
        Row(t, "", ckFullFx, L.T("El juego los dibuja a la mitad de resolución. Más nítidos, con algo menos de rendimiento."));
        ckRemaster = Check(L.T("Menús remasterizados"));
        Row(t, "", ckRemaster, L.T("Menús, hangar y briefings con texturas tres veces más detalladas. Se nota sobre todo en 4K."));
        cbAniso = Combo(L.T("Según el juego"), L.T("Desactivado"), "1x", "2x", "4x", "8x", "16x");
        Row(t, L.T("Filtrado anisotrópico"), cbAniso, L.T("Texturas más nítidas vistas en ángulo (pistas, terreno lejano). Casi gratis."));
        cbLod = Combo("1x (consola)", "1,5x", "2x", "3x", "4x");
        Row(t, L.T("Distancia de dibujado"), cbLod, L.T("Edificios y modelos conservan su detalle más lejos. Cuesta CPU y GPU."));
        cbExposure = Combo(L.T("Original"), L.T("Suave"), L.T("Muy suave"));
        Row(t, L.T("Adaptación del brillo"), cbExposure, L.T("La exposición automática del juego aclara u oscurece la imagen según la luz que se ve. Más suave: los cambios de brillo son más lentos."));
        Advanced(t);
        nuScaleX = Num(1, 8); nuScaleY = Num(1, 8);
        nuScaleX.ValueChanged += delegate { ScaleTyped(); };
        nuScaleY.ValueChanged += delegate { ScaleTyped(); };
        var xy = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        xy.Controls.Add(nuScaleX); xy.Controls.Add(new Label { Text = "x  (ancho)   ", AutoSize = true, Margin = new Padding(4, 7, 4, 0) });
        xy.Controls.Add(nuScaleY); xy.Controls.Add(new Label { Text = "y  (alto)", AutoSize = true, Margin = new Padding(4, 7, 4, 0) });
        Row(t, L.T("Escala personalizada"), xy, L.T("Para pantallas ultrapanorámicas: p. ej. 3 de ancho y 2 de alto para 1440p 21:9."));
        cbRes.SelectedIndexChanged += delegate { SyncScaleBoxes(); };
        ckDither = Check(L.T("Tramado de color"));
        Row(t, "", ckDither, L.T("Reduce las bandas en degradados como el cielo."));
        ckEffectFix = Check(L.T("Corregir el parpadeo de nubes y postcombustión"));
        Row(t, "", ckEffectFix, L.T("Actívalo solo si ves parpadear las nubes o la postcombustión."));
        Header(t, L.T("Correcciones del juego"));
        Note(t, L.T("Todas activadas por defecto. Desactivar una devuelve el fallo original, para comparar."));
        ckFixScale = Check(L.T("Mosaico al escalar")); Row(t, "", ckFixScale, L.T("Quita la cuadrícula que aparece al subir la resolución interna."));
        ckFixSwz = Check(L.T("Mosaico y rayas de texturas")); Row(t, "", ckFixSwz, L.T("Ordena bien las texturas que se veían con rayas."));
        ckFixDof = Check(L.T("Profundidad de campo")); Row(t, "", ckFixDof, L.T("Corrige el desenfoque del fondo en las cinemáticas."));
        ckFixWater = Check(L.T("Líneas brillantes sobre el agua")); Row(t, "", ckFixWater, L.T("Quita las líneas claras del mar."));
        ckFixTrails = Check(L.T("Estelas invisibles")); Row(t, "", ckFixTrails, L.T("Muestra las estelas de misiles y aviones."));
        ckFixFlicker = Check(L.T("Parpadeo de luces")); Row(t, "", ckFixFlicker, L.T("Las luces y destellos se atenúan al taparse en vez de encenderse y apagarse."));
        ckFixFlare = Check(L.T("Rectángulo alrededor del sol")); Row(t, "", ckFixFlare, L.T("Quita el recuadro del destello del sol."));
        foreach (var c in new[] { cbEffect, cbQuality, cbRes, cbAniso, cbLod }) c.SelectedIndexChanged += delegate { MatchProfile(); };
        foreach (var c in new[] { ckTerrain, ckFullFx, ckRemaster }) c.CheckedChanged += delegate { MatchProfile(); };
        return Page(L.T("Gráficos"), t);
    }

    TabPage DisplayTab()
    {
        var t = Grid();
        Header(t, L.T("Ventana"));
        cbWindow = Combo(L.T("Ventana"), L.T("Pantalla completa sin bordes"));
        Row(t, L.T("Modo"), cbWindow, L.T("Sin bordes: cambia de programa al instante. F11 lo cambia durante el juego."));
        nuW = Num(640, 16384); nuH = Num(360, 16384);
        var wh = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        wh.Controls.Add(nuW); wh.Controls.Add(new Label { Text = "x", AutoSize = true, Margin = new Padding(4, 7, 4, 0) }); wh.Controls.Add(nuH);
        var bNative = SmallButton(L.T("La del monitor"), delegate { Size s = Display.Native(); nuW.Value = s.Width; nuH.Value = s.Height; });
        bNative.Margin = new Padding(10, 1, 0, 0);
        wh.Controls.Add(bNative);
        Row(t, L.T("Tamaño de la ventana"), wh, L.T("Ancho y alto en píxeles."));
        ckWide = Check(L.T("Ultrapanorámico en las misiones"));
        Row(t, "", ckWide, L.T("Ensancha el campo de visión en 21:9 y 32:9. Menús y hangar siguen en 16:9."));
        cbFov = Combo(L.T("Original"), "+10 %", "+20 %", "+30 %", "+40 %", "+50 %", "-10 %");
        Row(t, L.T("Campo de visión"), cbFov, L.T("Amplía la vista en las misiones. Las cinemáticas, los menús y el hangar no cambian."));
        Header(t, "HDR");
        ckHdr = Check(L.T("Salida HDR10"));
        Row(t, "", ckHdr, L.T("Necesita una pantalla HDR y el HDR de Windows activado. Las luces fuertes del juego se expanden hasta el brillo máximo."));
        cbHdrPaper = Combo("200 nits", "100 nits", "150 nits", "250 nits", "300 nits", "400 nits");
        Row(t, L.T("Brillo del blanco"), cbHdrPaper, L.T("Brillo de la imagen normal del juego. 200 es lo habitual; súbelo si se ve apagada."));
        cbHdrPeak = Combo("1000 nits", "400 nits", "600 nits", "800 nits", "1500 nits", "2000 nits", "4000 nits");
        Row(t, L.T("Brillo máximo de la pantalla"), cbHdrPeak, L.T("El de tu pantalla (sale en sus datos o en la Calibración HDR de Windows)."));
        Header(t, L.T("Fluidez"));
        ckUnlock = Check(L.T("Desbloquear FPS en vuelo"));
        Row(t, "", ckUnlock, L.T("Vuela por encima de los 30 FPS de la consola."));
        cbFps = Combo(L.T("60 FPS (monitor de 60 Hz)"), L.T("Automático (el refresco del monitor)"), L.T("30 FPS (como la consola)"),
                      L.T("75 FPS (monitor de 75 Hz)"), L.T("90 FPS (monitor de 90 Hz)"), L.T("120 FPS (monitor de 120 Hz)"),
                      L.T("144 FPS (monitor de 144 Hz)"));
        Row(t, L.T("FPS objetivo"), cbFps, L.T("Se aplica en vuelo (menús y cinemáticas van a 60). Para ver más de 60 FPS, el monitor debe estar a esa frecuencia en Windows."));
        cbSync = Combo(L.T("Desactivada (mínima latencia)"), L.T("Mailbox (sin tearing, poca latencia)"),
                       L.T("FIFO (VSync clásico)"), L.T("Adaptativa (VSync; tearing solo si un cuadro llega tarde)"));
        Row(t, L.T("Sincronización vertical"), cbSync, L.T("Evita el corte horizontal de la imagen (tearing). Desactivada: mejor con G-Sync/FreeSync. FIFO: la más regular."));
        cbReflex = Combo(L.T("Desactivado"), L.T("Activado"), "Activado + Boost");
        Row(t, L.T("NVIDIA Reflex"), cbReflex, L.T("Reduce el retraso del mando con tarjetas NVIDIA. Boost sube además los relojes de la GPU, solo mientras va al límite."));
        ckFrameGen = Check(L.T("Generación de cuadros (AMD FSR 3)"));
        Row(t, "", ckFrameGen, L.T("Crea un cuadro entre cada dos del juego, en vuelo y con FSR 3.1.6, DLSS o XeSS. Necesita un monitor con el doble de Hz que los FPS del juego (si no, se pausa sola). Añade retraso al mando."));
        ckCine60 = Check(L.T("Cinemáticas del motor a 60 FPS"));
        Row(t, "", ckCine60, L.T("Cámara y personajes se calculan en cada cuadro, al ritmo del sonido. Desactivada: 30 FPS, como en la consola. Necesita «Desbloquear FPS en vuelo»."));
        Advanced(t);
        ckWideCine = Check(L.T("Ultrapanorámico también en las cinemáticas"));
        Row(t, "", ckWideCine, L.T("Están preparadas para 16:9: pueden verse los bordes del decorado."));
        ckLetterbox = Check(L.T("Barras negras si la imagen no llena la pantalla"));
        Row(t, "", ckLetterbox, L.T("Conserva el 16:9 sin deformar la imagen."));
        ckDynVblank = Check(L.T("Menús y cinemáticas a su ritmo original (60 Hz)"));
        Row(t, "", ckDynVblank, L.T("Evita que vayan acelerados cuando el vuelo corre más rápido."));
        ckCineClamp = Check(L.T("Cinemáticas del motor a su velocidad original"));
        Row(t, "", ckCineClamp, L.T("Solo con las cinemáticas a 30 FPS: evita que vayan al doble de velocidad."));
        ckTearing = Check(L.T("Permitir G-Sync / FreeSync"));
        Row(t, "", ckTearing, L.T("Refresco variable del monitor cuando la sincronización está desactivada."));
        ckVsync = Check(L.T("Esperas de la GPU emulada sin gastar CPU"));
        Row(t, "", ckVsync, L.T("Desactivado, la espera ocupa un núcleo a cambio de un poco de rapidez."));
        cbLatency = Combo(L.T("1 cuadro (mínima latencia)"), "2 cuadros", L.T("3 cuadros (más estable)"));
        Row(t, L.T("Cuadros en cola"), cbLatency, L.T("Menos cuadros responden antes; más cuadros dan un ritmo más estable."));
        nuCursor = Num(0, 60);
        Row(t, L.T("Ocultar el puntero tras (s)"), nuCursor, L.T("0 = no ocultarlo nunca."));
        string lsExe = Lossless.FindExe();
        ckLossless = Check(lsExe != null ? L.T("Abrir Lossless Scaling al jugar") : L.T("Abrir Lossless Scaling al jugar (no está instalado)"));
        ckLossless.Enabled = lsExe != null;
        if (lsExe != null)
            Row(t, L.T("Lossless Scaling"), ckLossless, L.T("Se abre con «") + L.T(Edition.Play) + L.T("». En Lossless Scaling, crea un perfil para Garuda.exe con «Auto Scale» activado y elige la generación de cuadros (LSFG) que quieras."));
        else
        {
            // Con la ventana estrecha el botón baja a la línea siguiente (antes se salía por la derecha).
            var lsRow = new FlowLayoutPanel { AutoSize = true, WrapContents = true, Margin = new Padding(0), Tag = "stretch" };
            lsRow.Controls.Add(ckLossless);
            lsRow.Controls.Add(SmallButton(L.T("Ver en Steam"), delegate { try { Process.Start("steam://store/993090"); } catch { } }));
            Row(t, L.T("Lossless Scaling"), lsRow, L.T("No se encontró en tus bibliotecas de Steam. Es un programa de pago de terceros."));
        }
        return Page(L.T("Pantalla"), t);
    }

    // ------------------------------------------------------------ acciones
    void SyncScaleBoxes()
    {
        // Siempre activas (desactivadas se leían mal: gris sobre gris). Escribir otro valor
        // pasa la resolución a "Personalizada" (ScaleTyped).
        bool custom = cbRes.SelectedIndex == Scales.Length;
        syncingScale = true;
        if (!custom && cbRes.SelectedIndex >= 0) nuScaleX.Value = nuScaleY.Value = (int)Scales[cbRes.SelectedIndex];
        syncingScale = false;
    }

    bool syncingScale;
    double customScale;

    void ScaleTyped()
    {
        if (syncingScale) return;
        int x = (int)nuScaleX.Value, y = (int)nuScaleY.Value;
        int preset = x == y ? Array.IndexOf(Scales, (double)x) : -1;
        int want = preset >= 0 ? preset : Scales.Length;
        if (cbRes.SelectedIndex != want) cbRes.SelectedIndex = want;
    }

    void PickWingman()
    {
        string antes = tbPw.Text;
        PickFolder(tbPw, L.T("Carpeta de Project Wingman"));
        if (tbPw.Text == antes || tbPw.Text.Length == 0 || Launcher.IsWingman(tbPw.Text)) return;
        MessageBox.Show(this, L.T("En esa carpeta no está Project Wingman (falta ProjectWingman\\Content\\Paks)."), Text,
                        MessageBoxButtons.OK, MessageBoxIcon.Information);
        tbPw.Text = antes;
    }

    void PickIso()
    {
        using (var d = new OpenFileDialog { Filter = L.T("Imagen de disco (*.iso)|*.iso|Todos los archivos|*.*"), Title = L.T("ISO de Ace Combat 6") })
        {
            if (tbIso.Text.Length > 0) try { d.InitialDirectory = Path.GetDirectoryName(tbIso.Text); } catch { }
            if (d.ShowDialog(this) == DialogResult.OK) tbIso.Text = d.FileName;
        }
    }

    void PickFolder(TextBox box, string title)
    {
        using (var d = new FolderBrowserDialog { Description = title })
        {
            if (box.Text.Length > 0 && Directory.Exists(box.Text)) d.SelectedPath = box.Text;
            if (d.ShowDialog(this) == DialogResult.OK) box.Text = d.SelectedPath;
        }
    }

    string SavesRoot()
    {
        if (tbSaves.Text.Length > 0) return tbSaves.Text;
        string s = cfg.GetString("user_data_root", "");
        return s.Length > 0 ? s.Replace('/', '\\') : DefaultSaves;
    }

    void OpenSaves() { OpenFolder(SavesRoot()); }

    void OpenFolder(string dir)
    {
        try { Directory.CreateDirectory(dir); Process.Start("explorer.exe", "\"" + dir + "\""); }
        catch (Exception e) { MessageBox.Show(this, L.T("No se pudo abrir la carpeta:\n") + e.Message, Text); }
    }

    string InputPath()
    {
        string p = cfg.GetString("ac6_kbm_config", "ac6_input.toml").Replace('/', '\\');
        return Path.IsPathRooted(p) ? p : Path.Combine(root, p);
    }

    void EditKeys()
    {
        string p = InputPath();
        if (!File.Exists(p))
        {
            MessageBox.Show(this, L.T("Todavía no existe ") + Path.GetFileName(p) + L.T(".\n\nActiva el teclado y ratón, guarda y abre el juego una vez: ") +
                            L.T("se crea con las teclas por defecto."), Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }
        try { Process.Start("notepad.exe", "\"" + p + "\""); }
        catch (Exception e) { MessageBox.Show(this, e.Message, Text); }
    }

    void PlayAndClose()
    {
        try { Hide(); Launcher.Play(root, this); Close(); }
        catch (Exception e) { Show(); MessageBox.Show(this, L.T("No se pudo iniciar el juego:\n\n") + e.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    // Valores recomendados (gráficos y pantalla); el resto no cambia.
    void Recommended()
    {
        Size s = Display.Native();
        cbRes.SelectedIndex = Array.IndexOf(Scales, s.Height >= 2160 ? 2.0 : 1.0);
        cbQuality.SelectedIndex = 0;
        cbEffect.SelectedIndex = s.Height > 720 * Scales[cbRes.SelectedIndex] ? 2 : 0;
        tbSharp.Value = 50;
        ckDither.Checked = false; cbExposure.SelectedIndex = 0;
        cbAniso.SelectedIndex = 6;
        ckTerrain.Checked = true; ckFullFx.Checked = false; ckEffectFix.Checked = false; ckRemaster.Checked = true;
        foreach (var c in new[] { ckFixScale, ckFixSwz, ckFixDof, ckFixWater, ckFixTrails, ckFixFlare, ckFixFlicker }) c.Checked = true;
        cbWindow.SelectedIndex = 1; nuW.Value = s.Width; nuH.Value = s.Height;
        ckWide.Checked = false; cbFov.SelectedIndex = 0; ckHdr.Checked = false; cbHdrPaper.SelectedIndex = 0; cbHdrPeak.SelectedIndex = 0; ckWideCine.Checked = true; ckLetterbox.Checked = true;
        ckUnlock.Checked = true; cbFps.SelectedIndex = 0; ckDynVblank.Checked = true; ckCine60.Checked = true; ckCineClamp.Checked = true;
        ckVsync.Checked = true; ckTearing.Checked = true; cbLatency.SelectedIndex = 0; cbSync.SelectedIndex = 1;
        nuCursor.Value = 3;
        // Perfil gráfico y FPS según el hardware de esta PC (sin abrir el juego), como al compilar.
        try
        {
            var plan = PcEstimate.Choose(PcEstimate.Detect());
            ApplyProfile(plan.Profile);
            if (plan.Rtx && plan.Profile.Effect == "fsr3") cbEffect.SelectedIndex = Array.IndexOf(Effects, "dlss");
            cbFps.SelectedIndex = IndexOf(FpsTargets, (double)plan.Fps, 0);
            ckUnlock.Checked = true;
            cfg.SetString("ac6_pc_profile", plan.Profile.Id);
            cfg.SetString("ac6_pc_profile_note", plan.Note);
            cfg.SetString("ac6_pc_hardware", PcEstimate.Fingerprint(PcEstimate.Detect()));
            MarkMeasuredProfile();
            if (plan.MoreHz > 0)
                MessageBox.Show(this, string.Format(L.T("Tu monitor admite {0} Hz y Windows lo tiene a menos. Ponlo a {0} Hz en Configuración > Pantalla > Pantalla avanzada y pulsa otra vez «Valores recomendados» para jugar a {1} FPS."),
                                                    plan.MoreHz, plan.MoreFps), Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        catch { }
    }

    // ------------------------------------------------------------ cargar / guardar
    static int IndexOf<T>(T[] arr, T v, int def) { int i = Array.IndexOf(arr, v); return i < 0 ? def : i; }
    static decimal Clamp(decimal v, NumericUpDown n) { return Math.Max(n.Minimum, Math.Min(n.Maximum, v)); }

    void LoadAll()
    {
        cfg = new Toml(Launcher.TomlPath(root));
        if (cfg.Exists && PcEstimate.RefreshForThisPc(cfg)) cfg.Save();
        loadedFile = cfg.Copy();
        if (!cfg.Exists) Display.FirstRun(cfg, root);
        input = new Toml(InputPath());

        tbIso.Text = cfg.GetString("game_iso", "").Replace('/', '\\');
        if (tbIso.Text.Length == 0) tbIso.Text = Launcher.FindIso(root) ?? "";
        tbDlc.Text = cfg.GetString("dlc_dir", "").Replace('/', '\\');
        tbPw.Text = cfg.GetString("project_wingman_dir", "").Replace('/', '\\');
        tbSaves.Text = SavesRoot();
        {
            int ul = (int)cfg.GetInt("user_language", 1);
            int disc = Array.IndexOf(DiscLangs, cfg.GetString("ac6_disc_text_language", "").ToLowerInvariant());
            int[] viejos = { 0, 0, 1, 5, 4, 2, 6 };   // por user_language (3, 4 y 6: versiones anteriores)
            cbLang.SelectedIndex = disc >= 3 ? disc : (ul >= 0 && ul < viejos.Length ? viejos[ul] : 0);
        }
        ckPerf.Checked = cfg.GetBool("ac6_performance_mode", true);
        cbWait.SelectedIndex = Math.Max(0, Math.Min(cbWait.Items.Count - 1, cfg.GetInt("ac6_gpu_wait_yield", 0)));
        ckSkipIntro.Checked = cfg.GetBool("ac6_skip_intro", false);
        ckQuickSlots.Checked = cfg.GetBool("ac6_quick_slots", true);
        ckQuickRetry.Checked = cfg.GetBool("ac6_quick_retry", true);
        ckMedia.Checked = cfg.GetBool("ac6_media_keys", true);
        ckSession.Checked = cfg.GetBool("ac6_session_log", true);
        ckStamp.Checked = cfg.GetBool("show_build_stamp", false);
        ckFps.Checked = cfg.GetBool("show_fps", false);
        cbFpsCorner.SelectedIndex = Math.Max(0, Math.Min(3, cfg.GetInt("show_fps_corner", 1)));
        cbFpsCorner.Enabled = ckFps.Checked;

        int shared = cfg.GetInt("resolution_scale", 1);
        int sx = cfg.GetInt("draw_resolution_scale_x", shared), sy = cfg.GetInt("draw_resolution_scale_y", shared);
        nuScaleX.Value = Clamp(sx, nuScaleX); nuScaleY.Value = Clamp(sy, nuScaleY);
        double vk = cfg.GetDouble("ac6_vk_scale", 0.0);
        double cur = vk > 0 ? vk : sx == sy ? sx : -1;
        customScale = vk > 0 && Array.IndexOf(Scales, vk) < 0 ? vk : 0;   // otro valor puesto a mano: se conserva
        cbRes.SelectedIndex = Array.IndexOf(Scales, cur) >= 0 ? Array.IndexOf(Scales, cur) : Scales.Length;
        cbQuality.SelectedIndex = Math.Max(0, Array.IndexOf(Qualities, cfg.GetString("ac6_upscale_quality", "manual")));
        SyncScaleBoxes();
        string eff = cfg.GetString("present_effect", "bilinear");
        cbEffect.SelectedIndex = IndexOf(Effects, eff, 0);
        // nitidez: CAS 0..1 adicional; FSR, reducción en pasos 2..0 (0 = la más nítida)
        double sharp = eff == "fsr" ? 1.0 - cfg.GetDouble("present_fsr_sharpness_reduction", 0.2) / 2.0
                     : eff == "fsr3" ? cfg.GetDouble("ac6_fsr3_sharpness", 0.5)
                     : eff == "nis" ? cfg.GetDouble("ac6_nis_sharpness", 0.5)
                                    : cfg.GetDouble("present_cas_additional_sharpness", 0.0);
        tbSharp.Value = Math.Max(0, Math.Min(100, (int)Math.Round(sharp * 100)));
        cbExposure.SelectedIndex = IndexOf(ExposureSpeeds, cfg.GetDouble("ac6_exposure_speed", 1.0), 0);
        ckDither.Checked = cfg.GetBool("present_dither", false);
        cbAniso.SelectedIndex = IndexOf(Aniso, cfg.GetInt("anisotropic_override", 3), 4);
        cbLod.SelectedIndex = IndexOf(LodScales, cfg.GetDouble("ac6_lod_scale", 1.0), 0);
        ckTerrain.Checked = cfg.GetBool("ac6_terrain_hd", true);
        ckFullFx.Checked = cfg.GetBool("ac6_fullres_effects", false);
        ckEffectFix.Checked = cfg.GetBool("ac6_effect_mode_fix", false);
        ckRemaster.Checked = cfg.GetBool("ac6_remaster", true);
        ckFixScale.Checked = cfg.GetBool("ac6_fix_scaling", true);
        ckFixSwz.Checked = cfg.GetBool("ac6_fix_deswizzle", true);
        ckFixDof.Checked = cfg.GetBool("ac6_fix_dof", true);
        ckFixWater.Checked = cfg.GetBool("ac6_fix_water_line", true);
        ckFixTrails.Checked = cfg.GetBool("ac6_fix_trails", true);
        ckFixFlicker.Checked = cfg.GetBool("ac6_fix_flare_flicker", true);
        ckFixFlare.Checked = cfg.GetBool("ac6_flare_drop_quad2", true);

        cbWindow.SelectedIndex = cfg.GetBool("fullscreen", false) ? 1 : 0;
        nuW.Value = Clamp(cfg.GetInt("window_width", 1920), nuW);
        nuH.Value = Clamp(cfg.GetInt("window_height", 1080), nuH);
        ckWide.Checked = cfg.GetBool("ac6_widescreen", false);
        ckWideCine.Checked = cfg.GetBool("ac6_widescreen_cinematics", true);
        ckLetterbox.Checked = cfg.GetBool("present_letterbox", true);
        ckUnlock.Checked = cfg.GetBool("ac6_unlock_fps", true);
        cbFps.SelectedIndex = IndexOf(FpsTargets, cfg.GetDouble("ac6_fps_target", 60), 0);
        cbFov.SelectedIndex = IndexOf(FovScales, Math.Round(cfg.GetDouble("ac6_fov_scale", 1.0), 2), 0);
        ckHdr.Checked = cfg.GetBool("ac6_hdr", false);
        cbHdrPaper.SelectedIndex = IndexOf(HdrPapers, Math.Round(cfg.GetDouble("ac6_hdr_paper_white", 200)), 0);
        cbHdrPeak.SelectedIndex = IndexOf(HdrPeaks, Math.Round(cfg.GetDouble("ac6_hdr_peak", 1000)), 0);
        ckDynVblank.Checked = cfg.GetBool("ac6_dynamic_vblank", true);
        ckCine60.Checked = cfg.GetBool("ac6_cutscene_60", true);
        ckCineClamp.Checked = cfg.GetBool("ac6_cutscene_clamp", true);
        ckVsync.Checked = cfg.GetBool("vsync", true);
        cbReflex.SelectedIndex = Math.Max(0, Array.IndexOf(ReflexModes, cfg.GetString("ac6_reflex", "off")));
        ckFrameGen.Checked = cfg.GetBool("ac6_frame_generation", false);
        cbSync.SelectedIndex = IndexOf(SyncModes, cfg.GetString("present_sync", "mailbox"), 1);
        ckLossless.Checked = ckLossless.Enabled && Lossless.Wanted(root);
        ckTearing.Checked = cfg.GetBool("d3d12_allow_variable_refresh_rate_and_tearing", true);
        cbLatency.SelectedIndex = Math.Max(0, Math.Min(2, cfg.GetInt("d3d12_max_frame_latency", 1) - 1));
        nuCursor.Value = Clamp((decimal)cfg.GetDouble("ac6_cursor_hide_seconds", 3.0), nuCursor);
        MatchProfile();

        ckKbm.Checked = cfg.GetBool("ac6_kbm_enabled", false);
        ckEscQuit.Checked = cfg.GetBool("ac6_escape_quits", true);
        ckEndQuit.Checked = cfg.GetBool("ac6_end_quits", true);
        ckPadQuit.Checked = cfg.GetBool("ac6_pad_quit_combo", true);
        ckPadless.Checked = cfg.GetBool("ac6_kbm_padless", true);
        tbSensX.Value = Math.Max(1, Math.Min(50, (int)Math.Round(input.GetDouble("sensitivity_x", 1.5, "mouse") * 10)));
        tbSensY.Value = Math.Max(1, Math.Min(50, (int)Math.Round(input.GetDouble("sensitivity_y", 1.5, "mouse") * 10)));
        ckInvX.Checked = input.GetBool("invert_x", false, "mouse");
        ckInvY.Checked = input.GetBool("invert_y", true, "mouse");
        ckMute2.Checked = cfg.GetBool("audio_mute", false);
        lbVersion.Text = VersionText();
        LoadControls();
        LoadAmmo();
        LoadMods();
        ckTexSwaps.Checked = cfg.GetBool("ac6_texture_swaps_enabled", false);
        ckTexReplace.Checked = cfg.GetBool("ac6_texture_swaps_replace_enabled", false);
        MarkMeasuredProfile();
        loadedForm = FormValues(cfg);
        loadedInput = InputText();
        lastText = ReadText(Launcher.TomlPath(root));
    }

    // Lo que esta ventana escribe en ac6recomp.toml, en cfg y sin tocar nada más (sirve también para comparar).
    void WriteCfg()
    {
        {
            if (tbIso.Text.Length > 0) cfg.SetString("game_iso", tbIso.Text); else cfg.Remove("game_iso");
            if (tbDlc.Text.Length > 0) cfg.SetString("dlc_dir", tbDlc.Text); else cfg.Remove("dlc_dir");
            if (tbPw.Text.Length > 0) cfg.SetString("project_wingman_dir", tbPw.Text); else cfg.Remove("project_wingman_dir");
            cfg.SetInt("user_language", Langs[cbLang.SelectedIndex]);
            if (DiscLangs[cbLang.SelectedIndex].Length > 0) cfg.SetString("ac6_disc_text_language", DiscLangs[cbLang.SelectedIndex]);
            else cfg.Remove("ac6_disc_text_language");
            cfg.SetBool("ac6_performance_mode", ckPerf.Checked);
            cfg.SetInt("ac6_gpu_wait_yield", cbWait.SelectedIndex);
            cfg.SetBool("ac6_skip_intro", ckSkipIntro.Checked);
            cfg.SetBool("ac6_quick_slots", ckQuickSlots.Checked);
            cfg.SetBool("ac6_quick_retry", ckQuickRetry.Checked);
            cfg.SetBool("ac6_media_keys", ckMedia.Checked);
            cfg.SetBool("ac6_session_log", ckSession.Checked);
            cfg.SetBool("show_build_stamp", ckStamp.Checked);
            cfg.SetBool("show_fps", ckFps.Checked);
            cfg.SetInt("show_fps_corner", cbFpsCorner.SelectedIndex);

            cfg.SetInt("draw_resolution_scale_x", (int)nuScaleX.Value);
            cfg.SetInt("draw_resolution_scale_y", (int)nuScaleY.Value);
            double vkScale = cbRes.SelectedIndex < Scales.Length ? Scales[cbRes.SelectedIndex] : customScale;
            if (vkScale != Math.Floor(vkScale) || (customScale > 0 && cbRes.SelectedIndex == Scales.Length)) cfg.SetDouble("ac6_vk_scale", vkScale);
            else cfg.Remove("ac6_vk_scale");
            cfg.SetString("ac6_vk_renderer", "todo");
            cfg.SetString("ac6_graphics_backend", "vulkan");
            if (cbQuality.SelectedIndex > 0) cfg.SetString("ac6_upscale_quality", Qualities[cbQuality.SelectedIndex]);
            else cfg.Remove("ac6_upscale_quality");
            cfg.Remove("resolution_scale");   // X e Y mandan; evita valores contradictorios
            string eff = Effects[cbEffect.SelectedIndex];
            cfg.SetString("present_effect", eff);
            double sharp = tbSharp.Value / 100.0;
            if (eff == "fsr") cfg.SetDouble("present_fsr_sharpness_reduction", Math.Round((1.0 - sharp) * 2.0, 2));
            else if (eff == "cas") cfg.SetDouble("present_cas_additional_sharpness", Math.Round(sharp, 2));
            else if (eff == "fsr3") cfg.SetDouble("ac6_fsr3_sharpness", Math.Round(sharp, 2));
            else if (eff == "nis") cfg.SetDouble("ac6_nis_sharpness", Math.Round(sharp, 2));
            cfg.SetBool("present_dither", ckDither.Checked);
            cfg.SetInt("anisotropic_override", Aniso[cbAniso.SelectedIndex]);
            if (cbLod.SelectedIndex > 0) cfg.SetDouble("ac6_lod_scale", LodScales[cbLod.SelectedIndex]); else cfg.Remove("ac6_lod_scale");
            cfg.SetBool("ac6_terrain_hd", ckTerrain.Checked);
            cfg.SetBool("ac6_fullres_effects", ckFullFx.Checked);
            cfg.SetBool("ac6_effect_mode_fix", ckEffectFix.Checked);
            cfg.SetBool("ac6_remaster", ckRemaster.Checked);
            cfg.SetBool("ac6_fix_scaling", ckFixScale.Checked);
            cfg.SetBool("ac6_fix_deswizzle", ckFixSwz.Checked);
            cfg.SetBool("ac6_fix_dof", ckFixDof.Checked);
            cfg.SetBool("ac6_fix_water_line", ckFixWater.Checked);
            cfg.SetBool("ac6_fix_trails", ckFixTrails.Checked);
            cfg.SetBool("ac6_fix_flare_flicker", ckFixFlicker.Checked);
            cfg.SetBool("ac6_flare_drop_quad2", ckFixFlare.Checked);

            cfg.SetBool("fullscreen", cbWindow.SelectedIndex == 1);
            cfg.SetInt("window_width", (int)nuW.Value);
            cfg.SetInt("window_height", (int)nuH.Value);
            cfg.SetBool("ac6_widescreen", ckWide.Checked);
            cfg.SetBool("ac6_widescreen_cinematics", ckWideCine.Checked);
            cfg.SetBool("present_letterbox", ckLetterbox.Checked);
            cfg.SetBool("ac6_unlock_fps", ckUnlock.Checked);
            double fpsTarget = FpsTargets[cbFps.SelectedIndex];
            double simulationCeiling = cfg.GetDouble("ac6_max_sim_fps", 60);
            // Techo de la simulación: el objetivo si pasa de 60; en automático, 240 (el juego elige el refresco
            // del monitor por debajo de ese techo); con 60 o 30, 60.
            double ceiling = fpsTarget > 60 ? fpsTarget : fpsTarget == 0 ? 240 : 60;
            if (simulationCeiling != ceiling) cfg.SetDouble("ac6_max_sim_fps", ceiling);
            cfg.SetDouble("ac6_fps_target", fpsTarget);
        cfg.SetDouble("ac6_fov_scale", FovScales[Math.Max(0, cbFov.SelectedIndex)]);
        cfg.SetBool("ac6_hdr", ckHdr.Checked);
        cfg.SetDouble("ac6_hdr_paper_white", HdrPapers[Math.Max(0, cbHdrPaper.SelectedIndex)]);
        cfg.SetDouble("ac6_hdr_peak", HdrPeaks[Math.Max(0, cbHdrPeak.SelectedIndex)]);
            cfg.SetBool("ac6_dynamic_vblank", ckDynVblank.Checked);
            cfg.SetDouble("ac6_exposure_speed", ExposureSpeeds[cbExposure.SelectedIndex]);
            cfg.SetBool("ac6_cutscene_60", ckCine60.Checked);
            cfg.SetBool("ac6_cutscene_clamp", ckCineClamp.Checked);
            cfg.SetBool("vsync", ckVsync.Checked);
            cfg.SetString("present_sync", SyncModes[cbSync.SelectedIndex]);
            cfg.SetString("ac6_reflex", ReflexModes[cbReflex.SelectedIndex]);
            cfg.SetBool("ac6_frame_generation", ckFrameGen.Checked);
            cfg.SetBool("d3d12_allow_variable_refresh_rate_and_tearing", ckTearing.Checked);
            cfg.SetInt("d3d12_max_frame_latency", cbLatency.SelectedIndex + 1);
            cfg.SetDouble("ac6_cursor_hide_seconds", (double)nuCursor.Value);

            cfg.SetBool("ac6_kbm_enabled", ckKbm.Checked);
            cfg.SetBool("ac6_escape_quits", ckEscQuit.Checked);
            cfg.SetBool("ac6_end_quits", ckEndQuit.Checked);
            cfg.SetBool("ac6_pad_quit_combo", ckPadQuit.Checked);
            cfg.SetBool("ac6_kbm_padless", ckPadless.Checked);
                cfg.SetBool("audio_mute", ckMute2.Checked);
            if (string.Equals(Path.GetFullPath(tbSaves.Text).TrimEnd('\\'), Path.GetFullPath(DefaultSaves).TrimEnd('\\'),
                              StringComparison.OrdinalIgnoreCase)) cfg.Remove("user_data_root");
            else cfg.SetString("user_data_root", tbSaves.Text);
            SaveAmmo();
            // Cheats retirados (28/11/2026): sin archivo, el motor del juego no aplica nada.
            cfg.Remove("ac6_cheats_file");
            cfg.SetBool("ac6_texture_swaps_enabled", ckTexSwaps.Checked);
            cfg.SetBool("ac6_texture_swaps_replace_enabled", ckTexReplace.Checked);
            SaveControls();
        }
    }

    bool SaveAll()
    {
        try
        {
            if (ckLossless.Enabled) Lossless.SetWanted(root, ckLossless.Checked);
            foreach (string viejo in new[] { "cheats.txt", "cheats-activos.txt" })
                try { File.Delete(Path.Combine(root, viejo)); } catch { }
            SaveInput();
            bool external = SaveMerged();
            SaveMods();
            // El archivo traía cambios de fuera (menú F4, medición del compilador): la ventana los muestra.
            if (external) LoadAll();
            return true;
        }
        catch (Exception e)
        {
            MessageBox.Show(this, L.T("No se pudo guardar la configuración:\n\n") + e.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return false;
        }
    }

    // ------------------------------------------------------------ sincronización con el menú F4
    // El menú F4 del juego guarda en el mismo ac6recomp.toml aunque esta ventana esté abierta, y el compilador
    // escribe ahí el perfil medido para esta PC. Por eso no se guarda el archivo entero tal como se leyó: se
    // combina con el que haya en ese momento. Gana lo que se cambió en esta ventana; lo demás queda como lo dejó
    // el otro. Si el archivo cambia por fuera y aquí no hay nada sin guardar, la ventana se recarga sola.
    Toml loadedFile;                            // el archivo tal como se leyó
    Dictionary<string, string> loadedForm;      // lo que esta ventana habría escrito justo después de leerlo
    string loadedInput, lastText;
    FileSystemWatcher watcher;
    System.Windows.Forms.Timer watchDelay;

    // Lo que escribiría la ventana sobre una copia de t (claves de la raíz).
    Dictionary<string, string> FormValues(Toml t)
    {
        var keep = cfg;
        cfg = t.Copy();
        try { WriteCfg(); return cfg.Root(); }
        finally { cfg = keep; }
    }

    static string Get(Dictionary<string, string> d, string k) { string v; return d.TryGetValue(k, out v) ? v : null; }

    static bool SameMap(Dictionary<string, string> a, Dictionary<string, string> b)
    {
        return a.Count == b.Count && a.All(kv => Get(b, kv.Key) == kv.Value);
    }

    bool HasUnsavedEdits()
    {
        if (loadedForm == null) return false;
        return !SameMap(FormValues(cfg), loadedForm) || InputText() != loadedInput || ModFoldersChanged();
    }

    static string ReadText(string path)
    {
        try { return File.Exists(path) ? File.ReadAllText(path) : ""; }
        catch (IOException) { return null; }
    }

    // Guarda combinando con el archivo actual. Devuelve true si el archivo había cambiado desde que se leyó.
    bool SaveMerged()
    {
        string path = Launcher.TomlPath(root);
        var disk = new Toml(path);
        var mine = FormValues(cfg);
        var form0 = loadedForm ?? new Dictionary<string, string>();
        var file0 = loadedFile != null ? loadedFile.Root() : new Dictionary<string, string>();
        var theirs = disk.Root();
        bool external = !SameMap(file0, theirs);
        var keys = new HashSet<string>(mine.Keys);
        keys.UnionWith(form0.Keys);
        keys.UnionWith(file0.Keys);
        foreach (string k in keys)
        {
            string m = Get(mine, k), f = Get(form0, k), b = Get(file0, k), t = Get(theirs, k);
            // Cambiada aquí: gana esta ventana. Sin cambiar aquí, solo se escribe lo que la ventana completa por su
            // cuenta (valores que faltaban) y solo si nadie tocó la clave por fuera.
            bool write = m != f || (f != b && t == b);
            if (!write || m == t) continue;
            if (m == null) disk.Remove(k); else disk.SetRaw(k, m);
        }
        disk.Save();
        cfg = disk;
        loadedFile = disk.Copy();
        loadedForm = FormValues(cfg);
        lastText = ReadText(path);
        return external;
    }

    void WatchConfig()
    {
        watchDelay = new System.Windows.Forms.Timer { Interval = 400 };
        watchDelay.Tick += delegate { watchDelay.Stop(); ExternalChange(); };
        try
        {
            watcher = new FileSystemWatcher(root, "ac6recomp.toml") {
                NotifyFilter = NotifyFilters.LastWrite | NotifyFilters.FileName | NotifyFilters.Size };
            FileSystemEventHandler h = delegate
            {
                try { BeginInvoke((Action)delegate { watchDelay.Stop(); watchDelay.Start(); }); } catch { }
            };
            watcher.Changed += h;
            watcher.Created += h;
            watcher.Renamed += delegate(object s, RenamedEventArgs e) { h(s, e); };
            watcher.EnableRaisingEvents = true;
        }
        catch (Exception e) { Debug.WriteLine("Sin vigilancia de ac6recomp.toml: " + e.Message); }
        FormClosed += delegate { if (watcher != null) watcher.Dispose(); watchDelay.Dispose(); };
    }

    void ExternalChange()
    {
        string text = ReadText(Launcher.TomlPath(root));
        if (text == null) { watchDelay.Start(); return; }   // aún se está escribiendo
        if (text == lastText || IsDisposed) return;
        // Con cambios sin guardar no se pisa nada: al guardar se combinan con los del archivo.
        if (HasUnsavedEdits()) return;
        LoadAll();
    }

    // "--roundtrip": carga la configuración en la ventana y la vuelve a guardar
    public bool RoundTrip() { return SaveAll(); }
}

static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        string root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        // El launcher está en la carpeta principal y el juego en «juego».
        if (!File.Exists(Launcher.Exe(root)))
            root = Path.Combine(root, "juego");
        Directory.CreateDirectory(root);
        // Idioma de los textos: el del juego; sin configuración, el de Windows (o el que eligió el setup).
        int idioma = Array.IndexOf(args, "--idioma");
        string forzado = idioma >= 0 && idioma + 1 < args.Length ? args[idioma + 1].ToLowerInvariant() : null;
        try
        {
            var t = new Toml(Launcher.TomlPath(root));
            L.En = forzado != null ? forzado == "en"
                 : t.Exists ? !L.SpanishFor(t.GetInt("user_language", 1), t.GetString("ac6_disc_text_language", ""))
                 : !L.SystemIsSpanish;
        }
        catch { L.En = !L.SystemIsSpanish; }
        // El setup guarda la ISO que eligió el usuario (con los valores de primera vez si no hay configuración)
        // y el idioma elegido en el setup (--idioma es|en).
        if (args.Length > 1 && args[0] == "--fijar-iso")
        {
            try { Launcher.SaveIso(root, args[1], forzado != null); return 0; } catch { return 1; }
        }
        if (args.Length > 0 && args[0] == "--roundtrip")
        {
            using (var f = new ConfigForm(args.Length > 1 ? args[1] : root)) return f.RoundTrip() ? 0 : 1;
        }
        if (args.Length > 1 && args[0] == "--firewall-regla") return Firewall.HasRule(args[1]) ? 0 : 1;   // solo consulta
        if (args.Length > 1 && args[0] == "--bajar-microsoft")   // pruebas: baja las bibliotecas de Microsoft a esa carpeta
        {
            string rep = args[1].TrimEnd(Path.DirectorySeparatorChar) + ".log";
            Action<string> w = l => File.AppendAllText(rep, l + Environment.NewLine);
            try { MsKit.Download(args[1], w, (f, t) => w(string.Format("{0:0}% {1}", f * 100, t)), () => false); return 0; }
            catch (Exception ex) { w(ex.ToString()); return 1; }
        }
        // Ajustes para esta PC sin abrir el juego: --medir [juego] [informe] los aplica; --estimar «GPU|VRAM MB|CPU|hilos|
        // RAM GB|AnchoxAlto|Hz» [informe] solo calcula para un equipo descrito (pruebas). --medir-en-juego: la medición
        // en vuelo (calibración del modelo; abre el juego oculto).
        if (args.Length > 0 && (args[0] == "--medir" || args[0] == "--estimar" || args[0] == "--medir-en-juego"))
        {
            bool estimar = args[0] == "--estimar";
            string rep = args.Length > 2 ? args[2] : Path.Combine(Path.GetTempPath(), "ac6-medicion.log");
            Action<string> w = l => File.AppendAllText(rep, l + Environment.NewLine);
            try
            {
                if (args[0] == "--medir-en-juego")
                {
                    Builder.Init(args.Length > 1 ? args[1] : root);
                    return PcBenchmark.Run(Builder.Root, w, (f, t) => { }, () => false, p => { }) != null ? 0 : 1;
                }
                PcEstimate.Hardware hw;
                if (estimar)
                {
                    var d = args[1].Split('|');
                    var wh = d[5].Split('x');
                    hw = new PcEstimate.Hardware { Gpu = d[0], VramMB = int.Parse(d[1]), Cpu = d[2], Threads = int.Parse(d[3]),
                        RamGB = double.Parse(d[4], CultureInfo.InvariantCulture), Width = int.Parse(wh[0]), Height = int.Parse(wh[1]),
                        Hz = int.Parse(d[6]) };
                }
                else
                {
                    Builder.Init(args.Length > 1 ? args[1] : root);
                    hw = PcEstimate.Detect();
                }
                var plan = PcEstimate.Choose(hw);
                w(PcEstimate.Describe(hw, plan));
                if (!estimar) PcEstimate.Apply(Builder.Root, plan);
                return 0;
            }
            catch (Exception ex) { w(ex.ToString()); return 1; }
        }
        if (args.Length > 0 && args[0] == "--compilar")   // compila e instala sin ventana (pruebas)
        {
            Builder.Init(args.Length > 1 ? args[1] : root);
            if (!Builder.SourceAvailable || Builder.MissingTools().Any(m => m.WingetId != Builder.MsDownload)) return 2;
            try { new BuildJob { Progress = delegate { } }.Run(); return 0; }
            catch { return 1; }
        }
        if (args.Length > 1 && args[0] == "--scroll-preview")
        {
            using (var f = new ConfigForm(args.Length > 2 ? args[2] : root)) {
                int at = Array.IndexOf(args, "--tamano");
                var size = Size.Empty;
                if (at > 0 && at + 1 < args.Length)
                {
                    var wh = args[at + 1].Split('x');
                    size = new Size(int.Parse(wh[0]), int.Parse(wh[1]));
                }
                f.ScrollPreview(args[1], args.Contains("--en-pantalla"), size);
            }
            return 0;
        }
        if (args.Length > 1 && args[0] == "--revisar")
        {
            var size = Size.Empty;
            if (args.Length > 2) { var wh = args[2].Split('x'); size = new Size(int.Parse(wh[0]), int.Parse(wh[1])); }
            using (var f = new ConfigForm(args.Length > 3 ? args[3] : root)) return f.Review(args[1], size) > 0 ? 3 : 0;
        }
        if (args.Length > 1 && args[0] == "--config-preview")
        {
            using (var f = new ConfigForm(args.Length > 2 ? args[2] : root)) f.Preview(args[1]);
            return 0;
        }
        // "--jugar" (acceso directo al juego): abre Garuda.exe sin pasar por el launcher. Si falta algo (primera
        // vez, contenido sin generar o sin configuración), se prepara igual que tras el instalador.
        // "--primera-vez" (lo pasa el instalador al terminar): solo la ventana de compilación y, al acabar, la
        // pregunta de si entrar al juego.
        // "--steam" (lo pasa el instalador): añade el juego a la biblioteca de Steam. "--steam-prueba <carpeta>": lo
        // mismo sobre una carpeta de Steam de pruebas, sin cerrar ni abrir Steam.
        if (args.Length > 0 && (args[0] == "--steam" || (args[0] == "--steam-prueba" && args.Length > 1)))
        {
            try
            {
                string msg = SteamLink.Add(Application.ExecutablePath, null, args[0] == "--steam" ? null : args[1]);
                if (args[0] == "--steam") MessageBox.Show(msg, Edition.Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
                return 0;
            }
            catch (Exception e)
            {
                if (args[0] == "--steam") MessageBox.Show(L.T("No se pudo añadir el juego a Steam:\n\n") + e.Message, Edition.Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                else Console.Error.WriteLine(e);
                return 1;
            }
        }
        if (args.Contains("--probar-carga")) { Splash.Show(4000, null); return 0; }   // pruebas: solo la imagen de inicio
        bool primera = args.Contains("--primera-vez");
        if (args.Contains("--jugar") || primera)
        {
            Builder.Init(root);
            bool listo = File.Exists(Launcher.Exe(root)) && File.Exists(Launcher.TomlPath(root)) &&
                         (!Builder.SourceAvailable || Builder.MissingContent().Count == 0);
            if (listo && !primera)
            {
                try { Launcher.Play(root, null); return 0; }
                catch (Exception e) { MessageBox.Show(L.T("No se pudo iniciar el juego:\n\n") + e.Message, Edition.Title, MessageBoxButtons.OK, MessageBoxIcon.Error); }
            }
            else if (Builder.SourceAvailable && PrimeraVez(root, listo)) return 0;
        }
        Application.Run(new ConfigForm(root));
        return 0;
    }

    // Prepara el juego solo con la ventana de compilación (sin el launcher detrás) y, si sale bien, pregunta si entrar.
    // Falso si no se pudo (falta algo o falló): entonces se abre el launcher para arreglarlo.
    static bool PrimeraVez(string root, bool listo)
    {
        var t = new Toml(Launcher.TomlPath(root));
        if (!t.Exists) { Display.FirstRun(t, root); t.Save(); }
        if (!listo)
        {
            if (Builder.MissingTools().Any(m => m.WingetId != Builder.MsDownload)) return false;   // el launcher dice qué falta
            // El controlador de la tarjeta gráfica trae Vulkan (vulkan-1.dll): sin él no funcionan el juego, la
            // remasterización de texturas ni la precarga de shaders.
            if (!File.Exists(Path.Combine(Environment.SystemDirectory, "vulkan-1.dll")))
            {
                MessageBox.Show(L.T("Esta PC no tiene Vulkan: instala el controlador más reciente de tu tarjeta gráfica (NVIDIA, AMD o Intel) y vuelve a abrir el juego."),
                                Edition.Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return true;
            }
            bool noExe = !File.Exists(Launcher.Exe(root));
            string reason = noExe ? L.T("Primera vez en esta PC: se compila Garuda.exe para este procesador y se prepara el contenido desde tu ISO.")
                                  : L.T("Texturas HD") + (Builder.WantsSpanish() ? L.T(" y traducción") : "") + L.T(" desde tu disco; lo que ya existe se omite.");
            using (var f = new BuildForm(reason, !noExe) { AskToPlay = true, StartPosition = FormStartPosition.CenterScreen, ShowInTaskbar = true })
            {
                try { f.Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
                Application.Run(f);
                if (!f.Ok) return false;
                if (!f.PlayRequested) return true;
            }
        }
        else if (MessageBox.Show(L.T("¿Iniciar juego ahora?"), Edition.Title, MessageBoxButtons.YesNo,
                                 MessageBoxIcon.Question) != DialogResult.Yes)
            return true;
        try { Launcher.Play(root, null); }
        catch (Exception e) { MessageBox.Show(L.T("No se pudo iniciar el juego:\n\n") + e.Message, Edition.Title, MessageBoxButtons.OK, MessageBoxIcon.Error); }
        return true;
    }
}

static class Edition
{
    public const string Title = "Ace Combat 6 · Vulkan", Play = "JUGAR", Dev = "AC6Recomp-vulkan", Engine = "todo";
}
