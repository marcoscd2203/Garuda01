// AC6Recomp: el juego en la biblioteca de Steam como «juego que no es de Steam», con su página (portada, cápsula,
// cabecera, logo e icono hechos con el arte del launcher: herramientas/arte-steam.py).
//
// Steam guarda esos accesos en userdata/<cuenta>/config/shortcuts.vdf (VDF binario) y las imágenes en
// userdata/<cuenta>/config/grid/<appid>{p,,_hero,_logo,_icon}.png. Steam reescribe shortcuts.vdf al cerrarse, así que
// hay que cerrarlo antes de tocarlo (se vuelve a abrir al terminar). Si el acceso ya existe, se actualiza.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;

static class SteamLink
{
    public const string AppName = "Ace Combat 6 - Garuda01";

    // Carpeta de Steam (HKCU\Software\Valve\Steam\SteamPath); null si no está instalado.
    public static string SteamDir()
    {
        try
        {
            using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
            {
                string p = k == null ? null : k.GetValue("SteamPath") as string;
                if (string.IsNullOrEmpty(p)) return null;
                p = Path.GetFullPath(p.Replace('/', '\\'));
                return Directory.Exists(Path.Combine(p, "userdata")) ? p : null;
            }
        }
        catch { return null; }
    }

    public static bool Installed { get { return SteamDir() != null; } }

    static bool Running() { return Process.GetProcessesByName("steam").Length > 0; }

    // Cuentas de Steam de esta PC (carpetas numéricas de userdata con config).
    static List<string> Accounts(string steam)
    {
        return Directory.GetDirectories(Path.Combine(steam, "userdata"))
                        .Where(d => Path.GetFileName(d).All(char.IsDigit) && Path.GetFileName(d) != "0")
                        .ToList();
    }

    // Identificador del acceso: el mismo cálculo que hace Steam (CRC32 de exe + nombre, con el bit alto).
    public static uint AppId(string exeQuoted, string name)
    {
        uint crc = 0xFFFFFFFF;
        foreach (byte b in Encoding.UTF8.GetBytes(exeQuoted + name))
        {
            crc ^= b;
            for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320u & (uint)-(int)(crc & 1));
        }
        return ~crc | 0x80000000;
    }

    // Añade (o actualiza) el juego en Steam. steamOverride: carpeta de Steam de pruebas (sin cerrar ni abrir Steam).
    // Devuelve el texto para el usuario; lanza si no se pudo.
    public static string Add(string launcherExe, IWin32Window owner, string steamOverride = null)
    {
        string steam = steamOverride ?? SteamDir();
        if (steam == null) throw new Exception(L.T("No se encontró Steam en esta PC."));
        var cuentas = Accounts(steam);
        if (cuentas.Count == 0) throw new Exception(L.T("Steam no tiene ninguna cuenta iniciada en esta PC: ábrelo e inicia sesión una vez."));
        bool reabrir = false;
        if (steamOverride == null && Running())
        {
            if (MessageBox.Show(owner, L.T("Para añadir el juego hay que cerrar Steam un momento (lo reescribe al cerrarse). ¿Cerrarlo ahora? Se vuelve a abrir al terminar."),
                                Edition.Title, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                return L.T("No se añadió: Steam sigue abierto.");
            Process.Start(new ProcessStartInfo(Path.Combine(steam, "steam.exe"), "-shutdown") { UseShellExecute = false });
            var limite = DateTime.Now.AddSeconds(40);
            while (Running() && DateTime.Now < limite) System.Threading.Thread.Sleep(500);
            if (Running()) throw new Exception(L.T("Steam no se cerró: ciérralo a mano y vuelve a intentarlo."));
            System.Threading.Thread.Sleep(1500);   // termina de escribir sus archivos
            reabrir = true;
        }
        string exe = "\"" + launcherExe + "\"";
        string dir = "\"" + Path.GetDirectoryName(launcherExe) + "\"";
        uint appid = AppId(exe, AppName);
        foreach (string cuenta in cuentas)
        {
            string config = Path.Combine(cuenta, "config"), grid = Path.Combine(config, "grid");
            Directory.CreateDirectory(grid);
            // Imágenes de la página del juego.
            string icono = Path.Combine(grid, appid + "_icon.png");
            Recurso("portada.png", Path.Combine(grid, appid + "p.png"));
            Recurso("capsula.png", Path.Combine(grid, appid + ".png"));
            Recurso("hero.png", Path.Combine(grid, appid + "_hero.png"));
            Recurso("logo.png", Path.Combine(grid, appid + "_logo.png"));
            Recurso("icono.png", icono);
            File.WriteAllText(Path.Combine(grid, appid + ".json"),
                              "{\"nVersion\":1,\"logoPosition\":{\"pinnedPosition\":\"BottomLeft\",\"nWidthPct\":42,\"nHeightPct\":50}}");
            // Acceso en shortcuts.vdf (con copia del anterior).
            string vdf = Path.Combine(config, "shortcuts.vdf");
            var raiz = File.Exists(vdf) ? Vdf.Read(File.ReadAllBytes(vdf)) : new Vdf.Node();
            var lista = raiz.Child("shortcuts");
            if (lista == null) { lista = new Vdf.Node(); raiz.Items.Add(new Vdf.Item(Vdf.Map, "shortcuts", lista)); }
            Vdf.Node e = null;
            foreach (var it in lista.Items)
            {
                var n = it.Value as Vdf.Node;
                if (n == null) continue;
                string ex = (n.Str("Exe") ?? n.Str("exe") ?? "").Trim('"');
                if (string.Equals(ex, launcherExe, StringComparison.OrdinalIgnoreCase) || n.Str("AppName") == AppName || n.Str("appname") == AppName)
                { e = n; break; }
            }
            if (e == null)
            {
                e = new Vdf.Node();
                int i = 0;
                while (lista.Items.Any(x => x.Key == i.ToString())) i++;
                lista.Items.Add(new Vdf.Item(Vdf.Map, i.ToString(), e));
            }
            e.Set(Vdf.Int, "appid", unchecked((int)appid));
            e.Set(Vdf.Str, "AppName", AppName);
            e.Set(Vdf.Str, "Exe", exe);
            e.Set(Vdf.Str, "StartDir", dir);
            e.Set(Vdf.Str, "icon", icono);
            e.Set(Vdf.Str, "ShortcutPath", "");
            e.Set(Vdf.Str, "LaunchOptions", "--jugar");
            if (e.Get("IsHidden") == null) e.Set(Vdf.Int, "IsHidden", 0);
            if (e.Get("AllowDesktopConfig") == null) e.Set(Vdf.Int, "AllowDesktopConfig", 1);
            if (e.Get("AllowOverlay") == null) e.Set(Vdf.Int, "AllowOverlay", 1);
            if (e.Get("OpenVR") == null) e.Set(Vdf.Int, "OpenVR", 0);
            if (e.Get("Devkit") == null) e.Set(Vdf.Int, "Devkit", 0);
            if (e.Get("DevkitGameID") == null) e.Set(Vdf.Str, "DevkitGameID", "");
            if (e.Get("DevkitOverrideAppID") == null) e.Set(Vdf.Int, "DevkitOverrideAppID", 0);
            if (e.Get("LastPlayTime") == null) e.Set(Vdf.Int, "LastPlayTime", 0);
            if (e.Get("FlatpakAppID") == null) e.Set(Vdf.Str, "FlatpakAppID", "");
            if (e.Child("tags") == null) e.Items.Add(new Vdf.Item(Vdf.Map, "tags", new Vdf.Node()));
            if (File.Exists(vdf)) File.Copy(vdf, vdf + ".antes-de-ac6", true);
            File.WriteAllBytes(vdf + ".tmp", Vdf.Write(raiz));
            if (File.Exists(vdf)) File.Delete(vdf);
            File.Move(vdf + ".tmp", vdf);
        }
        if (reabrir)
            try { Process.Start(new ProcessStartInfo(Path.Combine(steam, "steam.exe")) { UseShellExecute = true }); } catch { }
        return L.T("Listo: «") + AppName + L.T("» está en tu biblioteca de Steam, con su portada y su página.") +
               (reabrir ? L.T(" Steam se está volviendo a abrir.") : L.T(" Aparece al abrir Steam."));
    }

    static void Recurso(string nombre, string destino)
    {
        using (var s = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("AC6.Steam." + nombre))
        {
            if (s == null) return;
            using (var f = File.Create(destino)) s.CopyTo(f);
        }
    }
}

// VDF binario de Steam: 0x00 mapa (clave y elementos hasta 0x08), 0x01 texto, 0x02 entero de 32 bits; los demás
// tipos (0x03 float, 0x07 y 0x0A de 64 bits) se conservan tal cual.
static class Vdf
{
    public const byte Map = 0, Str = 1, Int = 2, End = 8;

    public sealed class Item
    {
        public byte Type;
        public string Key;
        public object Value;   // Node, string, int o byte[] (tipos que no se tocan)
        public Item(byte type, string key, object value) { Type = type; Key = key; Value = value; }
    }

    public sealed class Node
    {
        public readonly List<Item> Items = new List<Item>();
        public Item Get(string key) { return Items.FirstOrDefault(i => i.Key == key); }
        public Node Child(string key) { var i = Get(key); return i == null ? null : i.Value as Node; }
        public string Str(string key) { var i = Get(key); return i == null ? null : i.Value as string; }
        public void Set(byte type, string key, object value)
        {
            // Steam escribe las claves con mayúsculas o minúsculas según la versión: se respeta la que haya.
            var i = Items.FirstOrDefault(x => string.Equals(x.Key, key, StringComparison.OrdinalIgnoreCase));
            if (i == null) Items.Add(new Item(type, key, value));
            else { i.Type = type; i.Value = value; }
        }
    }

    public static Node Read(byte[] d)
    {
        int p = 0;
        var n = ReadNode(d, ref p);
        return n;
    }

    static string CStr(byte[] d, ref int p)
    {
        int s = p;
        while (p < d.Length && d[p] != 0) p++;
        string r = Encoding.UTF8.GetString(d, s, p - s);
        p++;
        return r;
    }

    static Node ReadNode(byte[] d, ref int p)
    {
        var n = new Node();
        while (p < d.Length)
        {
            byte t = d[p++];
            if (t == End) break;
            string k = CStr(d, ref p);
            switch (t)
            {
                case Map: n.Items.Add(new Item(t, k, ReadNode(d, ref p))); break;
                case Str: n.Items.Add(new Item(t, k, CStr(d, ref p))); break;
                case Int: n.Items.Add(new Item(t, k, BitConverter.ToInt32(d, p))); p += 4; break;
                case 3: n.Items.Add(new Item(t, k, d.Skip(p).Take(4).ToArray())); p += 4; break;
                case 7: case 10: n.Items.Add(new Item(t, k, d.Skip(p).Take(8).ToArray())); p += 8; break;
                default: throw new InvalidDataException("shortcuts.vdf: tipo " + t + " desconocido");
            }
        }
        return n;
    }

    public static byte[] Write(Node raiz)
    {
        var m = new MemoryStream();
        WriteNode(m, raiz);
        m.WriteByte(End);
        return m.ToArray();
    }

    static void Bytes(MemoryStream m, string s)
    {
        var b = Encoding.UTF8.GetBytes(s);
        m.Write(b, 0, b.Length);
        m.WriteByte(0);
    }

    static void WriteNode(MemoryStream m, Node n)
    {
        foreach (var i in n.Items)
        {
            m.WriteByte(i.Type);
            Bytes(m, i.Key);
            if (i.Value is Node) { WriteNode(m, (Node)i.Value); m.WriteByte(End); }
            else if (i.Value is string) Bytes(m, (string)i.Value);
            else if (i.Value is int) m.Write(BitConverter.GetBytes((int)i.Value), 0, 4);
            else { var b = (byte[])i.Value; m.Write(b, 0, b.Length); }
        }
    }
}
