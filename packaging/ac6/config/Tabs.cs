// AC6Recomp -- pestañas de Configurar AC6.exe que siguen a las de Blaze (AC5):
// Controles (teclas y mando), Munición y dinero, Cheats, Mods, y lo que se
// añade a Juego (carpeta de partidas, audio, compilación). C# 5.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

// ---------------------------------------------------------------- teclas
static class Keys6
{
    // Acciones de ac6_input.toml: [sección] clave, nombre en pantalla
    public static readonly string[][] Flight = {
        new[] { "pitch_down", "Bajar el morro" }, new[] { "pitch_up", "Subir el morro" },
        new[] { "roll_left", "Alabeo izquierda" }, new[] { "roll_right", "Alabeo derecha" },
        new[] { "yaw_left", "Guiñada izquierda (LB)" }, new[] { "yaw_right", "Guiñada derecha (RB)" },
        new[] { "accelerate", "Acelerar (RT)" }, new[] { "decelerate", "Frenar (LT)" },
        new[] { "fire_machine_gun", "Cañón (A)" }, new[] { "fire_missile", "Misil / arma especial (B)" },
        new[] { "change_weapon", "Cambiar arma (Back)" }, new[] { "camera_control", "Mantener: ratón mueve la cámara" },
        new[] { "camera_up", "Cámara arriba" }, new[] { "camera_down", "Cámara abajo" },
        new[] { "camera_left", "Cámara izquierda" }, new[] { "camera_right", "Cámara derecha" },
        new[] { "autopilot", "Piloto automático (LB+RB)" }, new[] { "high_g", "Giro alto G (LT+RT)" },
        new[] { "change_view", "Cambiar vista (RS)" }, new[] { "switch_radar_map", "Radar / mapa (X)" },
        new[] { "switch_targets", "Cambiar blanco (Y)" }, new[] { "pause", "Pausa (Start)" },
        new[] { "wingman_up", "Escuadrón: cruceta arriba" }, new[] { "wingman_down", "Escuadrón: cruceta abajo" },
        new[] { "wingman_left", "Escuadrón: cruceta izquierda" }, new[] { "wingman_right", "Escuadrón: cruceta derecha" },
        new[] { "gear", "Tren de aterrizaje (LS)" } };
    public static readonly string[][] Menu = {
        new[] { "up", "Menú: arriba" }, new[] { "down", "Menú: abajo" }, new[] { "left", "Menú: izquierda" },
        new[] { "right", "Menú: derecha" }, new[] { "confirm", "Menú: aceptar (A)" }, new[] { "cancel", "Menú: volver (B)" },
        new[] { "start", "Menú: Start" }, new[] { "back", "Menú: Back" } };

    // Windows -> nombres que entiende el runtime (ParseKeyName / keybinds.cpp)
    public static string Name(Keys k)
    {
        if (k >= Keys.A && k <= Keys.Z) return k.ToString();
        if (k >= Keys.D0 && k <= Keys.D9) return ((int)(k - Keys.D0)).ToString();
        if (k >= Keys.F1 && k <= Keys.F12) return k.ToString();
        if (k >= Keys.NumPad0 && k <= Keys.NumPad9) return "Numpad" + (int)(k - Keys.NumPad0);
        switch (k)
        {
            case Keys.Oemtilde: return "Backtick"; case Keys.OemMinus: return "Minus"; case Keys.Oemplus: return "Plus";
            case Keys.Oemcomma: return "Comma"; case Keys.OemPeriod: return "Period"; case Keys.OemSemicolon: return "Semicolon";
            case Keys.OemQuestion: return "Slash"; case Keys.OemPipe: return "Backslash"; case Keys.OemOpenBrackets: return "LBracket";
            case Keys.OemCloseBrackets: return "RBracket"; case Keys.OemQuotes: return "Quote";
            case Keys.Escape: return "Escape"; case Keys.Enter: return "Enter"; case Keys.Space: return "Space"; case Keys.Tab: return "Tab";
            case Keys.Back: return "Backspace"; case Keys.Delete: return "Delete"; case Keys.Insert: return "Insert";
            case Keys.Home: return "Home"; case Keys.End: return "End"; case Keys.PageUp: return "PageUp"; case Keys.PageDown: return "PageDown";
            case Keys.Left: return "Left"; case Keys.Right: return "Right"; case Keys.Up: return "Up"; case Keys.Down: return "Down";
            case Keys.LShiftKey: case Keys.RShiftKey: case Keys.ShiftKey: return "Shift";
            case Keys.LControlKey: return "LeftControl"; case Keys.RControlKey: return "RightControl";
            case Keys.LMenu: return "LeftAlt"; case Keys.RMenu: return "RightAlt";
            case Keys.Add: return "NumpadPlus"; case Keys.Subtract: return "NumpadMinus";
            case Keys.Multiply: return "NumpadStar"; case Keys.Divide: return "NumpadSlash";
            case Keys.CapsLock: return "CapsLock";
        }
        return null;
    }

    static readonly Dictionary<string, string> Pretty = new Dictionary<string, string> {
        { "Mouse1", "Clic izq." }, { "Mouse2", "Clic der." }, { "Mouse3", "Clic central" }, { "Mouse4", "Ratón atrás" },
        { "Mouse5", "Ratón adelante" }, { "MouseWheelUp", "Rueda arriba" }, { "MouseWheelDown", "Rueda abajo" },
        { "LeftControl", "Ctrl izq." }, { "RightControl", "Ctrl der." }, { "LeftAlt", "Alt izq." }, { "RightAlt", "Alt der." },
        { "Space", "Espacio" }, { "Escape", "Esc" }, { "Backspace", "Retroceso" }, { "Delete", "Supr" },
        { "Left", "Izquierda" }, { "Right", "Derecha" }, { "Up", "Arriba" }, { "Down", "Abajo" }, { "Home", "Inicio" },
        { "End", "Fin" }, { "PageUp", "RePág" }, { "PageDown", "AvPág" }, { "Enter", "Intro" } };

    public static string Show(string n)
    {
        if (string.IsNullOrEmpty(n)) return "-";
        string p; if (Pretty.TryGetValue(n, out p)) return p;
        if (n.StartsWith("Numpad")) return "Num " + n.Substring(6);
        return n;
    }

    public static List<string> ParseArray(string raw)
    {
        var l = new List<string>();
        if (raw == null) return l;
        foreach (Match m in Regex.Matches(raw, "\"([^\"]*)\"")) l.Add(m.Groups[1].Value);
        return l;
    }

    public static string ToArray(IEnumerable<string> keys)
    {
        return "[" + string.Join(", ", keys.Where(k => !string.IsNullOrEmpty(k)).Select(k => "\"" + k + "\"").ToArray()) + "]";
    }

    // El mismo archivo por defecto que escribe el runtime (ac6_kbm_input.cpp, kDefaultConfigToml).
    public const string DefaultFile =
        "[mouse]\n# mode \"steer\": the mouse flies the plane; \"off\": no mouse steering.\nmode = \"steer\"\n" +
        "steer_model = \"velocity\"\nsensitivity_x = 1.5\nsensitivity_y = 1.5\ninvert_x = false\ninvert_y = true\n" +
        "smoothing = 0.035\ncurve_exponent = 1.0\ndeadzone = 0.0\nanti_deadzone = 0.15\nrecenter = 3.0\n\n" +
        "[menu]\ninstances = [0, 1, 3, 4]\nup      = [\"W\", \"Up\"]\ndown    = [\"S\", \"Down\"]\nleft    = [\"A\", \"Left\"]\n" +
        "right   = [\"D\", \"Right\"]\nconfirm = [\"Space\", \"Mouse1\"]\ncancel  = [\"Escape\", \"Backspace\", \"Mouse2\"]\n" +
        "start   = [\"Enter\"]\nback    = [\"Tab\"]\n\n" +
        "[flight]\npitch_down    = [\"1\"]\npitch_up      = [\"3\"]\nroll_left     = [\"A\"]\nroll_right    = [\"D\"]\n" +
        "yaw_left      = [\"Q\"]\nyaw_right     = [\"E\"]\naccelerate    = [\"W\"]\ndecelerate    = [\"S\"]\n" +
        "fire_machine_gun = [\"Mouse1\", \"LeftControl\"]\nfire_missile     = [\"Mouse2\", \"Space\"]\n" +
        "change_weapon    = [\"MouseWheelUp\", \"MouseWheelDown\", \"C\"]\ncamera_control   = [\"LeftAlt\"]\n" +
        "camera_up     = [\"Numpad8\"]\ncamera_down   = [\"Numpad2\"]\ncamera_left   = [\"Numpad4\"]\ncamera_right  = [\"Numpad6\"]\n" +
        "autopilot     = [\"Z\", \"X\"]\nhigh_g        = [\"2\"]\nchange_view   = [\"V\"]\nswitch_radar_map = [\"R\"]\n" +
        "switch_targets   = [\"Tab\"]\npause         = [\"Escape\"]\nwingman_up    = [\"Up\"]\nwingman_down  = [\"Down\"]\n" +
        "wingman_left  = [\"Left\"]\nwingman_right = [\"Right\"]\ngear          = [\"G\"]\n";
}

// Captura una tecla, un botón del ratón o la rueda.
class KeyCapture : Form
{
    public string Result;        // null = cancelado, "" = sin tecla
    public KeyCapture(string action)
    {
        Text = "Asignar tecla";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = MinimizeBox = false;
        ClientSize = new Size(420, 170);
        KeyPreview = true;
        var area = new Label {
            Text = "Pulsa una tecla, un botón del ratón o mueve la rueda\nsobre este recuadro para \"" + action + "\".",
            TextAlign = ContentAlignment.MiddleCenter, BorderStyle = BorderStyle.FixedSingle };
        area.SetBounds(12, 12, 396, 100);
        area.MouseDown += (s, e) =>
        {
            string n = e.Button == MouseButtons.Left ? "Mouse1" : e.Button == MouseButtons.Right ? "Mouse2" :
                       e.Button == MouseButtons.Middle ? "Mouse3" : e.Button == MouseButtons.XButton1 ? "Mouse4" :
                       e.Button == MouseButtons.XButton2 ? "Mouse5" : null;
            if (n != null) { Result = n; Close(); }
        };
        MouseWheel += (s, e) => { Result = e.Delta > 0 ? "MouseWheelUp" : "MouseWheelDown"; Close(); };
        var clear = new Button { Text = "Dejar sin tecla", TabStop = false };
        clear.SetBounds(150, 124, 130, 30);
        clear.Click += delegate { Result = ""; Close(); };
        var cancel = new Button { Text = "Cancelar", TabStop = false };
        cancel.SetBounds(290, 124, 118, 30);
        cancel.Click += delegate { Result = null; Close(); };
        Controls.AddRange(new Control[] { area, clear, cancel });
        Theme.StyleDialog(this);
        foreach (Control c in Controls) if (c is Button) Theme.StyleButton((Button)c, false);
    }
    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        Keys k = keyData & Keys.KeyCode;
        if (k == Keys.ControlKey) k = (GetAsyncKeyState(0xA3) & 0x8000) != 0 ? Keys.RControlKey : Keys.LControlKey;
        else if (k == Keys.Menu) k = (GetAsyncKeyState(0xA5) & 0x8000) != 0 ? Keys.RMenu : Keys.LMenu;
        string n = Keys6.Name(k);
        if (n == null) return true;
        Result = n;
        Close();
        return true;
    }
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern short GetAsyncKeyState(int vKey);
}

// ---------------------------------------------------------------- cheats
class Cheat
{
    public string Name = "";
    public bool Enabled;
    public List<string> Lines = new List<string>();   // "ADDR tipo valor"
}

static class Cheats
{
    static readonly string[] Types = { "byte", "short", "word", "float" };

    public static List<Cheat> Load(string path)
    {
        var list = new List<Cheat>();
        if (!File.Exists(path)) return list;
        Cheat cur = null;
        foreach (string raw in File.ReadAllLines(path))
        {
            string l = raw.Trim();
            if (l.Length == 0 || l.StartsWith("#") || l.StartsWith("//")) continue;
            if (l.StartsWith("[") && l.EndsWith("]")) { cur = new Cheat { Name = l.Substring(1, l.Length - 2).Trim() }; list.Add(cur); continue; }
            if (cur == null) continue;
            if (l.StartsWith("enabled=")) { cur.Enabled = l.Substring(8).Trim() == "1"; continue; }
            cur.Lines.Add(l);
        }
        return list;
    }

    public static void Save(string path, List<Cheat> list)
    {
        var sb = new StringBuilder();
        sb.AppendLine("# Biblioteca de cheats de AC6Recomp (Configurar AC6.exe).");
        sb.AppendLine("# Cada [sección] es un cheat; enabled=1 lo activa. Líneas: <dirección hex> <byte|short|word|float> <valor>");
        foreach (var c in list)
        {
            sb.AppendLine();
            sb.AppendLine("[" + c.Name + "]");
            sb.AppendLine("enabled=" + (c.Enabled ? "1" : "0"));
            foreach (var p in c.Lines) sb.AppendLine(p);
        }
        File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
    }

    // Los activos, en el archivo que lee el juego (ac6_cheats_file)
    public static int WriteActive(string path, List<Cheat> list, IEnumerable<string> extra)
    {
        var sb = new StringBuilder();
        sb.AppendLine("# Generado por Configurar AC6.exe: no editar (se reescribe al guardar).");
        int n = 0;
        foreach (var c in list.Where(x => x.Enabled && x.Lines.Count > 0))
        {
            sb.AppendLine("[" + c.Name + "]");
            foreach (var l in c.Lines) sb.AppendLine(l);
            n++;
        }
        foreach (var l in extra) { sb.AppendLine(l); }
        File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
        return n;
    }

    // Acepta "ADDR tipo valor" y códigos crudos "0aaaaaaa 000000vv" (byte), "1aaaaaaa 0000vvvv" (short), "2aaaaaaa vvvvvvvv" (word)
    public static List<string> Parse(string text, List<string> errors)
    {
        var res = new List<string>();
        int n = 0;
        foreach (string raw in text.Split('\n'))
        {
            n++;
            string l = raw.Trim();
            if (l.Length == 0 || l.StartsWith("#") || l.StartsWith("//")) continue;
            string[] w = l.Split(new[] { ' ', '\t', ',' }, StringSplitOptions.RemoveEmptyEntries);
            uint a, v; float f;
            if (w.Length == 3 && uint.TryParse(w[0], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out a) && Types.Contains(w[1].ToLowerInvariant()))
            {
                string t = w[1].ToLowerInvariant();
                bool ok = t == "float" ? float.TryParse(w[2], NumberStyles.Float, CultureInfo.InvariantCulture, out f)
                                       : uint.TryParse(w[2], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out v);
                if (!ok) { errors.Add("línea " + n + ": valor no válido (hex, o decimal con punto para float)"); continue; }
                res.Add(a.ToString("X8") + " " + t + " " + w[2].ToUpperInvariant());
                continue;
            }
            if (w.Length == 2 && w[0].Length == 8 && uint.TryParse(w[0], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out a)
                && uint.TryParse(w[1], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out v))
            {
                uint type = a >> 28, addr = a & 0x0FFFFFFF;
                string t = type == 0 ? "byte" : type == 1 ? "short" : type == 2 ? "word" : null;
                if (t == null) { errors.Add("línea " + n + ": tipo de código " + type.ToString("X") + " no admitido (solo 0, 1 y 2)"); continue; }
                // las direcciones de datos de AC6 empiezan por 4..8: el código crudo solo lleva 28 bits
                errors.Add("línea " + n + ": los códigos crudos de 28 bits no llevan la dirección completa de Xbox 360; escribe \"" +
                           (0x80000000 | addr).ToString("X8") + " " + t + " " + v.ToString("X") + "\" si es la de 0x8...");
                continue;
            }
            errors.Add("línea " + n + ": usa \"<dirección hex> <byte|short|word|float> <valor>\"");
        }
        return res;
    }
}

partial class ConfigForm
{
    // ============================================================ JUEGO (añadidos)
    CheckBox ckMute2;
    Label lbVersion;

    void GameExtras(TableLayoutPanel t)
    {
        var pick = Theme.MakeButton("Cambiar…", false, 90);
        pick.Click += delegate { ChangeSavesDir(); };
        var def = Theme.MakeButton("Por defecto", false, 90);
        def.Click += delegate { ChangeSavesDir(DefaultSaves); };
        var f = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        f.Controls.Add(pick); f.Controls.Add(def);
        Row(t, "", f, "Cambia la carpeta donde el juego guarda las partidas. Si la nueva está vacía, ofrece copiar las actuales; la carpeta anterior nunca se modifica.");

        Header(t, "Audio");
        ckMute2 = Check("Silenciar el juego");
        Row(t, "", ckMute2, "El juego arranca sin sonido.");

        Header(t, "Versión");
        lbVersion = new Label { AutoSize = true, MaximumSize = new Size(560, 0), ForeColor = Theme.Muted };
        Row(t, "Versión instalada", lbVersion, null);
        // Compilador por PC (Builder.cs): -march=native y ajustes según el hardware.
        Builder.Init(root);
        lbBuild = new Label { AutoSize = true, MaximumSize = new Size(560, 0), ForeColor = Theme.Muted };
        Row(t, "Compilación", lbBuild, null);
        var build = Theme.MakeButton("Compilar e instalar para esta PC", false, 250);
        build.Enabled = Builder.SourceAvailable;
        build.Click += delegate { BuildNow(); lbVersion.Text = VersionText(); };
        var logs = Theme.MakeButton("Ver registros", false, 120);
        logs.Click += delegate
        {
            Directory.CreateDirectory(Builder.LogsDir);
            Process.Start("explorer.exe", "\"" + Builder.LogsDir + "\"");
        };
        var bf = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        bf.Controls.Add(build); bf.Controls.Add(logs);
        Row(t, "", bf, build.Enabled ? "Compila Garuda.exe para el procesador y la tarjeta gráfica de esta PC y lo instala aquí. La primera vez tarda bastante; " +
                                       "las siguientes solo recompilan lo que cambió."
                                     : "Esta copia no tiene el código fuente al lado (" + Edition.Dev + ").");
        if (Payload.Id != null)
        {
            var clean = Theme.MakeButton("Borrar archivos de compilación", false, 250);
            Action show = () =>
            {
                long b = Payload.CacheBytes(root);
                clean.Enabled = b > 0;
                clean.Text = b > 0 ? string.Format("Borrar archivos de compilación ({0:0.0} GB)", b / 1073741824.0) : "Sin archivos de compilación";
            };
            clean.Click += delegate
            {
                if (MessageBox.Show(this, "Se borra la carpeta de compilación (" + Payload.Dir(root) + ").\n\nEl juego instalado no cambia; " +
                                          "la próxima compilación volverá a empezar de cero.", Text, MessageBoxButtons.OKCancel,
                                    MessageBoxIcon.Question) != DialogResult.OK) return;
                try { Payload.Clean(root); }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); }
                show();
            };
            show();
            Row(t, "", clean, "Se guardan tras compilar para que la siguiente compilación sea mucho más rápida.");
        }
        RefreshBuild();
    }

    string DevTool(string name)
    {
        return Path.Combine(Path.GetDirectoryName(root.TrimEnd('\\')), Edition.Dev, "herramientas", name);
    }

    string VersionText()
    {
        string exe = Launcher.Exe(root);
        if (!File.Exists(exe)) return "No está Garuda.exe en esta carpeta.";
        var fi = new FileInfo(exe);
        return string.Format("Garuda.exe del {0:dd/MM/yyyy HH:mm} ({1:0.0} MB)", fi.LastWriteTime, fi.Length / 1048576.0);
    }

    // Cambia la carpeta de partidas (user_data_root). Copia sin sobrescribir y solo si
    // la nueva está vacía; la carpeta anterior no se toca.
    void ChangeSavesDir(string dir = null)
    {
        if (dir == null)
        {
            using (var d = new FolderBrowserDialog { Description = "Carpeta donde guardar las partidas de AC6", ShowNewFolderButton = true })
            {
                d.SelectedPath = tbSaves.Text;
                if (d.ShowDialog(this) != DialogResult.OK) return;
                dir = d.SelectedPath;
            }
        }
        string old = tbSaves.Text;
        if (string.Equals(Path.GetFullPath(dir).TrimEnd('\\'), Path.GetFullPath(old).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase)) return;
        try
        {
            Directory.CreateDirectory(dir);
            bool oldHas = Directory.Exists(old) && Directory.EnumerateFileSystemEntries(old).Any();
            bool newHas = Directory.EnumerateFileSystemEntries(dir).Any();
            if (oldHas && !newHas &&
                MessageBox.Show(this, "¿Copiar tus partidas actuales a la nueva carpeta?\n\n" + old + "\n→ " + dir +
                                "\n\nLa carpeta anterior no se modifica.", Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes)
                CopyTree(old, dir);
            else if (newHas)
                MessageBox.Show(this, "La carpeta elegida ya tiene contenido; el juego usará esas partidas.", Text);
        }
        catch (Exception e) { MessageBox.Show(this, "No se pudo usar esa carpeta:\n" + e.Message, Text); return; }
        tbSaves.Text = Path.GetFullPath(dir);
    }

    static void CopyTree(string from, string to)
    {
        foreach (string d in Directory.GetDirectories(from, "*", SearchOption.AllDirectories))
            Directory.CreateDirectory(Path.Combine(to, d.Substring(from.Length).TrimStart('\\')));
        foreach (string f in Directory.GetFiles(from, "*", SearchOption.AllDirectories))
        {
            string dst = Path.Combine(to, f.Substring(from.Length).TrimStart('\\'));
            if (!File.Exists(dst)) File.Copy(f, dst);
        }
    }

    // ============================================================ CONTROLES
    readonly Dictionary<string, List<string>> binds = new Dictionary<string, List<string>>();
    readonly Dictionary<string, Button[]> bindButtons = new Dictionary<string, Button[]>();
    TrackBar tbDzL, tbDzR, tbPadSens, tbTrigDz;
    ComboBox cbInvL, cbInvR;
    static readonly string[] PadButtons = { "A", "B", "X", "Y", "LB", "RB", "BACK", "START", "LS", "RS", "UP", "DOWN", "LEFT", "RIGHT" };
    static readonly string[] PadNames = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "Clic stick izq. (LS)", "Clic stick der. (RS)",
                                          "Cruceta arriba", "Cruceta abajo", "Cruceta izquierda", "Cruceta derecha" };
    readonly ComboBox[] remapBoxes = new ComboBox[14];

    TabPage ControlsTab()
    {
        var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true };
        // Arriba y a todo el ancho del panel: crece hacia abajo (scroll) y se estira de lado.
        var outer = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 1,
                                           Dock = DockStyle.Top, Padding = new Padding(0, 0, 12, 12) };
        outer.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        scroll.Controls.Add(outer);

        // --- mando
        var t = Grid();
        t.Dock = DockStyle.None; t.AutoScroll = false; t.AutoSize = true; t.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        t.Anchor = AnchorStyles.Left | AnchorStyles.Right;   // la columna de controles se estira
        Header(t, "Mando");
        Note(t, "Los mandos XInput (Xbox) funcionan sin configurar nada. Esto ajusta cómo los lee el juego.");
        tbDzL = Slider(0, 50); Row(t, "Zona muerta stick izquierdo", tbDzL, "0 = la del juego. Súbela si el avión se mueve solo.");
        tbDzR = Slider(0, 50); Row(t, "Zona muerta stick derecho", tbDzR, "0 = la del juego. Súbela si la cámara se mueve sola.");
        tbPadSens = Slider(50, 200); Row(t, "Sensibilidad de los sticks", tbPadSens, "100 = original.");
        tbTrigDz = Slider(0, 50); Row(t, "Zona muerta de gatillos", tbTrigDz, "Cuánto hay que apretar el gatillo para que cuente.");
        string[] inv = { "No", "Izquierda/derecha", "Arriba/abajo", "Ambos" };
        cbInvL = Combo(inv); Row(t, "Invertir stick izquierdo", cbInvL, "Cambia el sentido del avión (stick izquierdo).");
        cbInvR = Combo(inv); Row(t, "Invertir stick derecho", cbInvR, "Cambia el sentido de la cámara (stick derecho).");
        Advanced(t);
        Header(t, "Reasignar botones del mando");
        for (int i = 0; i < PadButtons.Length; i++)
        {
            var c = Combo(PadNames);
            remapBoxes[i] = c;
            Row(t, "Botón " + PadNames[i] + " hace", c, null);
        }
        var resetPad = Theme.MakeButton("Botones originales", false, 160);
        resetPad.Click += delegate { for (int i = 0; i < remapBoxes.Length; i++) remapBoxes[i].SelectedIndex = i; };
        Row(t, "", resetPad, null);
        FoldAdvanced(t);
        outer.Controls.Add(t);

        // --- teclado y ratón
        var k = Grid();
        k.Dock = DockStyle.None; k.AutoScroll = false; k.AutoSize = true; k.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        k.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        Header(k, "Teclado y ratón");
        ckKbm = Check("Activar teclado y ratón (controles estilo AC7)"); Row(k, "", ckKbm, "Vuela con el ratón y el teclado; las teclas se eligen más abajo.");
        ckEndQuit = Check("Fin (End) cierra el juego, también con teclado y ratón"); Row(k, "", ckEndQuit, "Salida rápida del juego, con guardado normal.");
        ckPadQuit = Check("Mando: BACK (Select) mantenido 3 s cierra el juego"); Row(k, "", ckPadQuit, "Salir sin soltar el mando.");
        ckEscQuit = Check("ESC cierra el juego"); Row(k, "", ckEscQuit, "Con teclado y ratón activado, ESC es la pausa y no cierra el juego.");
        ckPadless = Check("Mando virtual si no hay ninguno conectado"); Row(k, "", ckPadless, "Necesario para jugar solo con teclado y ratón.");
        tbSensX = Slider(1, 50); Row(k, "Sensibilidad horizontal del ratón", tbSensX, "Cuánto vira la cámara o el avión al mover el ratón a los lados.");
        tbSensY = Slider(1, 50); Row(k, "Sensibilidad vertical del ratón", tbSensY, "Cuánto cabecea al mover el ratón arriba o abajo.");
        ckInvX = Check("Invertir eje horizontal"); Row(k, "", ckInvX, "Mover el ratón a la derecha vira a la izquierda.");
        ckInvY = Check("Ratón abajo = morro abajo"); Row(k, "", ckInvY, "Como una palanca de avión invertida.");
        outer.Controls.Add(k);

        var g = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 3, Padding = new Padding(2, 4, 8, 4) };
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 260));
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 140));
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 140));
        foreach (string h in new[] { "Acción", "Tecla 1", "Tecla 2" })
            g.Controls.Add(new Label { Text = h, Font = Theme.Section, ForeColor = Theme.Accent2, Tag = "header", AutoSize = true });
        foreach (var sec in new[] { "flight", "menu" })
            foreach (var a in sec == "flight" ? Keys6.Flight : Keys6.Menu)
            {
                string id = sec + "." + a[0], label = a[1];
                g.Controls.Add(new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(3, 7, 3, 3) });
                var bs = new Button[2];
                for (int s = 0; s < 2; s++)
                {
                    var b = Theme.MakeButton("-", false, 132);
                    b.Height = 28;
                    int slot = s;
                    b.Click += delegate { CaptureKey(id, label, slot); };
                    bs[s] = b;
                    g.Controls.Add(b);
                }
                bindButtons[id] = bs;
            }
        outer.Controls.Add(g);
        var resetKeys = Theme.MakeButton("Teclas por defecto", false, 160);
        resetKeys.Click += delegate { LoadBindings(new Toml(null, Keys6.DefaultFile)); };
        outer.Controls.Add(resetKeys);
        return PageRaw("Controles", scroll);
    }

    void CaptureKey(string id, string label, int slot)
    {
        using (var d = new KeyCapture(label))
        {
            d.ShowDialog(this);
            if (d.Result == null) return;
            var l = binds[id];
            while (l.Count <= slot) l.Add("");
            l[slot] = d.Result;
            ShowBinding(id);
        }
    }

    void ShowBinding(string id)
    {
        var l = binds[id];
        for (int s = 0; s < 2; s++) bindButtons[id][s].Text = Keys6.Show(s < l.Count ? l[s] : "");
        // más de dos teclas: se conservan y se indica
        if (l.Count(x => x.Length > 0) > 2) bindButtons[id][1].Text += " (+" + (l.Count(x => x.Length > 0) - 2) + ")";
    }

    void LoadBindings(Toml src)
    {
        foreach (var sec in new[] { "flight", "menu" })
            foreach (var a in sec == "flight" ? Keys6.Flight : Keys6.Menu)
            {
                string id = sec + "." + a[0];
                binds[id] = Keys6.ParseArray(src.Raw(a[0], sec));
                ShowBinding(id);
            }
    }

    void LoadControls()
    {
        tbDzL.Value = Math.Max(0, Math.Min(50, cfg.GetInt("ac6_pad_deadzone_left", 0)));
        tbDzR.Value = Math.Max(0, Math.Min(50, cfg.GetInt("ac6_pad_deadzone_right", 0)));
        tbPadSens.Value = Math.Max(50, Math.Min(200, cfg.GetInt("ac6_pad_sensitivity", 100)));
        tbTrigDz.Value = Math.Max(0, Math.Min(50, cfg.GetInt("ac6_pad_trigger_deadzone", 0)));
        cbInvL.SelectedIndex = Math.Max(0, Math.Min(3, cfg.GetInt("ac6_pad_invert_left", 0)));
        cbInvR.SelectedIndex = Math.Max(0, Math.Min(3, cfg.GetInt("ac6_pad_invert_right", 0)));
        for (int i = 0; i < remapBoxes.Length; i++) remapBoxes[i].SelectedIndex = i;
        foreach (string item in cfg.GetString("ac6_pad_remap", "").Split(';'))
        {
            int eq = item.IndexOf('=');
            if (eq <= 0) continue;
            int from = Array.IndexOf(PadButtons, item.Substring(0, eq).Trim().ToUpperInvariant());
            int to = Array.IndexOf(PadButtons, item.Substring(eq + 1).Trim().ToUpperInvariant());
            if (from >= 0 && to >= 0) remapBoxes[from].SelectedIndex = to;
        }
        LoadBindings(input.Exists ? input : new Toml(null, Keys6.DefaultFile));
    }

    void SaveControls()
    {
        cfg.SetInt("ac6_pad_deadzone_left", tbDzL.Value);
        cfg.SetInt("ac6_pad_deadzone_right", tbDzR.Value);
        cfg.SetInt("ac6_pad_sensitivity", tbPadSens.Value);
        cfg.SetInt("ac6_pad_trigger_deadzone", tbTrigDz.Value);
        cfg.SetInt("ac6_pad_invert_left", cbInvL.SelectedIndex);
        cfg.SetInt("ac6_pad_invert_right", cbInvR.SelectedIndex);
        var remap = new List<string>();
        for (int i = 0; i < remapBoxes.Length; i++)
            if (remapBoxes[i].SelectedIndex != i) remap.Add(PadButtons[i] + "=" + PadButtons[remapBoxes[i].SelectedIndex]);
        if (remap.Count > 0) cfg.SetString("ac6_pad_remap", string.Join(";", remap.ToArray())); else cfg.Remove("ac6_pad_remap");

        // ac6_input.toml: se crea con los valores por defecto si aún no existe
        if (!input.Exists) input = new Toml(InputPath(), Keys6.DefaultFile);
        foreach (var kv in binds)
        {
            string sec = kv.Key.Substring(0, kv.Key.IndexOf('.')), key = kv.Key.Substring(kv.Key.IndexOf('.') + 1);
            input.SetRaw(key, Keys6.ToArray(kv.Value), sec);
        }
        input.SetDouble("sensitivity_x", tbSensX.Value / 10.0, "mouse");
        input.SetDouble("sensitivity_y", tbSensY.Value / 10.0, "mouse");
        input.SetBool("invert_x", ckInvX.Checked, "mouse");
        input.SetBool("invert_y", ckInvY.Checked, "mouse");
        input.Save();
    }

    // ============================================================ CHEATS
    List<Cheat> cheats = new List<Cheat>();
    CheckedListBox clCheats;
    TextBox tbCheatCodes;
    string CheatsPath { get { return Path.Combine(root, "cheats.txt"); } }
    string ActiveCheatsPath { get { return Path.Combine(root, "cheats-activos.txt"); } }

    TabPage CheatsTab()
    {
        var split = new SplitContainer { Dock = DockStyle.Fill, FixedPanel = FixedPanel.Panel1, SplitterWidth = 6 };
        // El divisor se recoloca con cada cambio de tamaño: lista a la izquierda (38 %, entre
        // 200 y 320 px) y editor a la derecha. Antes solo se colocaba una vez y con la ventana
        // estrecha el editor tapaba la lista.
        split.SizeChanged += delegate
        {
            if (split.Width < 460) return;
            int d = Math.Max(200, Math.Min(320, split.Width * 38 / 100));
            if (split.SplitterDistance != d) split.SplitterDistance = d;
        };
        var left = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 3 };
        left.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        left.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        left.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        var listHelp = new Label { Text = "Marca los cheats que quieres activos. El juego los aplica en marcha (relee el archivo al guardar).",
                                   AutoSize = true, MaximumSize = new Size(270, 0) };
        left.SizeChanged += delegate { listHelp.MaximumSize = new Size(Math.Max(150, left.ClientSize.Width - 10), 0); };
        left.Controls.Add(listHelp, 0, 0);
        clCheats = new CheckedListBox { Dock = DockStyle.Fill, CheckOnClick = true };
        clCheats.ItemCheck += (s, e) => { if (e.Index >= 0 && e.Index < cheats.Count) cheats[e.Index].Enabled = e.NewValue == CheckState.Checked; };
        clCheats.SelectedIndexChanged += delegate { ShowCheat(); };
        left.Controls.Add(clCheats, 0, 1);
        var buttons = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill };
        var bAdd = Theme.MakeButton("Nuevo", false, 80); bAdd.Click += delegate { AddCheat(); };
        var bDel = Theme.MakeButton("Eliminar", false, 80); bDel.Click += delegate { DeleteCheat(); };
        var bImp = Theme.MakeButton("Importar…", false, 90); bImp.Click += delegate { ImportCheats(); };
        buttons.Controls.AddRange(new Control[] { bAdd, bDel, bImp });
        left.Controls.Add(buttons, 0, 2);
        split.Panel1.Controls.Add(left);

        var right = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 3 };
        right.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        right.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        right.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        var codesHelp = new Label {
            Text = "Códigos del cheat: una escritura por línea, \"<dirección hex> <byte|short|word|float> <valor>\". " +
                   "Ejemplo: 8294A0C0 word 0000270F. Direcciones de la memoria de Xbox 360 (big-endian); se escriben unas " +
                   "60 veces por segundo. Solo sirven para datos: el código del juego está recompilado.",
            AutoSize = true, MaximumSize = new Size(440, 0) };
        // los textos se ajustan al ancho de su panel (fijos, empujaban el editor fuera del borde)
        right.SizeChanged += delegate { codesHelp.MaximumSize = new Size(Math.Max(150, right.ClientSize.Width - 10), 0); };
        right.Controls.Add(codesHelp, 0, 0);
        tbCheatCodes = new TextBox { Multiline = true, ScrollBars = ScrollBars.Vertical, Font = new Font("Consolas", 9.5f), Dock = DockStyle.Fill };
        right.Controls.Add(tbCheatCodes, 0, 1);
        var bApply = Theme.MakeButton("Aplicar códigos al cheat", false, 190);
        bApply.Click += delegate { ApplyCodes(); };
        right.Controls.Add(bApply, 0, 2);
        split.Panel2.Controls.Add(right);
        return PageRaw("Cheats", split);
    }

    void RefreshCheats(int select)
    {
        clCheats.Items.Clear();
        foreach (var c in cheats) clCheats.Items.Add(c.Name + "  (" + c.Lines.Count + ")", c.Enabled);
        if (select >= 0 && select < cheats.Count) clCheats.SelectedIndex = select;
        ShowCheat();
    }

    void ShowCheat()
    {
        int i = clCheats.SelectedIndex;
        tbCheatCodes.Text = i >= 0 && i < cheats.Count ? string.Join("\r\n", cheats[i].Lines.ToArray()) : "";
    }

    void AddCheat()
    {
        string name = Prompt("Nombre del cheat", "Nuevo cheat");
        if (string.IsNullOrEmpty(name)) return;
        cheats.Add(new Cheat { Name = name.Replace("[", "(").Replace("]", ")") });
        RefreshCheats(cheats.Count - 1);
        tbCheatCodes.Focus();
    }

    void DeleteCheat()
    {
        int i = clCheats.SelectedIndex;
        if (i < 0) return;
        if (MessageBox.Show(this, "¿Eliminar \"" + cheats[i].Name + "\"?", Text, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
        cheats.RemoveAt(i);
        RefreshCheats(Math.Min(i, cheats.Count - 1));
    }

    bool ApplyCodes()
    {
        int i = clCheats.SelectedIndex;
        if (i < 0) return true;
        var errors = new List<string>();
        var p = Cheats.Parse(tbCheatCodes.Text, errors);
        if (errors.Count > 0)
        {
            MessageBox.Show(this, "No se aplicaron los códigos:\n\n" + string.Join("\n", errors.Take(10).ToArray()), Text);
            return false;
        }
        cheats[i].Lines = p;
        RefreshCheats(i);
        return true;
    }

    void ImportCheats()
    {
        using (var d = new OpenFileDialog { Filter = "Cheats de AC6Recomp (*.txt)|*.txt|Todos los archivos|*.*" })
        {
            if (d.ShowDialog(this) != DialogResult.OK) return;
            var added = Cheats.Load(d.FileName);
            foreach (var c in added) c.Enabled = false;
            cheats.AddRange(added);
            RefreshCheats(cheats.Count - 1);
            MessageBox.Show(this, "Importados: " + added.Count + " cheat(s). Actívalos marcándolos en la lista.", Text);
        }
    }

    string Prompt(string title, string def)
    {
        using (var f = new Form { Text = title, FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent,
                                  ClientSize = new Size(360, 90), MaximizeBox = false, MinimizeBox = false })
        {
            var tb = new TextBox { Text = def }; tb.SetBounds(12, 14, 336, 24);
            var ok = new Button { Text = "Aceptar", DialogResult = DialogResult.OK }; ok.SetBounds(192, 52, 75, 26);
            var no = new Button { Text = "Cancelar", DialogResult = DialogResult.Cancel }; no.SetBounds(273, 52, 75, 26);
            f.Controls.AddRange(new Control[] { tb, ok, no });
            f.AcceptButton = ok; f.CancelButton = no;
            Theme.StyleDialog(f);
            return f.ShowDialog(this) == DialogResult.OK ? tb.Text.Trim() : null;
        }
    }

    // ============================================================ MODS
    readonly CheckedListBox modList = new CheckedListBox { Dock = DockStyle.Fill, CheckOnClick = true };
    const int IntroModIndex = 0, MissileModIndex = 1, HealthModIndex = 2, SpeedModIndex = 3,
              TargetHealthModIndex = 4, BuiltInModCount = 5;
    readonly List<string> modDirs = new List<string>();
    string ModsDir { get { return Path.Combine(SavesRoot(), "mods"); } }
    string ModsOffDir { get { return Path.Combine(SavesRoot(), "mods-desactivados"); } }

    // Mods, munición y guiado en una sola página (antes eran dos con remisiones entre ellas).
    TabPage ModsTab()
    {
        var t = Grid();
        Header(t, "Mods instalados");
        var help = new Label { Text = "Marca los mods que quieras usar. Los de la carpeta de mods se activan o desactivan al guardar.",
                               AutoSize = true, Tag = "muted", Font = Theme.Hint, ForeColor = Theme.Muted, MaximumSize = new Size(760, 0),
                               Margin = new Padding(3, 0, 3, 6) };
        t.Controls.Add(help);
        t.SetColumnSpan(help, 2);
        // Alto fijo dentro de un panel: la tabla reserva su fila (la lista sola pedía la altura de cero elementos).
        modList.Dock = DockStyle.Fill;
        modList.IntegralHeight = false;
        var holder = new Panel { Height = 124, Anchor = AnchorStyles.Left | AnchorStyles.Right, MinimumSize = new Size(300, 124),
                                 MaximumSize = new Size(860, 124), Margin = new Padding(3, 0, 3, 4) };
        holder.Controls.Add(modList);
        t.Controls.Add(holder);
        t.SetColumnSpan(holder, 2);
        modList.ItemCheck += delegate(object sender, ItemCheckEventArgs e) {
            if (e.Index == IntroModIndex) ckSkipIntro.Checked = e.NewValue == CheckState.Checked;
        };
        ckSkipIntro.CheckedChanged += delegate {
            if (modList.Items.Count > IntroModIndex)
                modList.SetItemChecked(IntroModIndex, ckSkipIntro.Checked);
        };
        var f = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0, 0, 0, 4) };
        f.Controls.Add(SmallButton("Abrir carpeta de mods", delegate { OpenFolder(ModsDir); }));
        f.Controls.Add(SmallButton("Actualizar lista", LoadModFolders));
        t.Controls.Add(f);
        t.SetColumnSpan(f, 2);
        AmmoRows(t);
        Header(t, "Texturas propias");
        ckTexSwaps = Check("Activar el sistema de texturas (volcado y reemplazo)");
        Row(t, "", ckTexSwaps, "Desactivado por defecto: comprueba el disco en cada carga de textura.");
        ckTexReplace = Check("Cargar texturas de reemplazo (.dds)");
        Row(t, "", ckTexReplace, "Usa tus texturas en lugar de las del juego.");
        return Page("Mods", t);
    }

    void LoadMods()
    {
        modList.Items.Clear();
        modList.Items.Add("Saltar la intro hasta la pantalla de título", ckSkipIntro.Checked);
        bool hasMissileAdjustments = tbMissileGuidance.Value > 0 || tbMissileLockRange.Value > 0;
        modList.Items.Add("Guiado y alcance de misiles", cfg.GetBool("ac6_missile_mod_enabled", hasMissileAdjustments));
        modList.Items.Add("Barra de vida del avión", cfg.GetBool("ac6_health_bar", false));
        modList.Items.Add("Barra de velocidad del avión", cfg.GetBool("ac6_speed_bar", false));
        modList.Items.Add("Barras de vida de aliados y enemigos", cfg.GetBool("ac6_target_health_bars", false));
        LoadModFolders();
    }

    void LoadModFolders()
    {
        while (modList.Items.Count > BuiltInModCount)
            modList.Items.RemoveAt(BuiltInModCount);
        modDirs.Clear();
        foreach (var pair in new[] { new { Dir = ModsDir, On = true }, new { Dir = ModsOffDir, On = false } })
        {
            if (!Directory.Exists(pair.Dir)) continue;
            foreach (string d in Directory.GetDirectories(pair.Dir).OrderBy(x => x))
            {
                string id = Path.GetFileName(d);
                if (id.StartsWith(".")) continue;
                modDirs.Add(d);
                modList.Items.Add(id, pair.On);
            }
        }
    }

    void SaveMods()
    {
        for (int i = 0; i < modDirs.Count; i++)
        {
            string d = modDirs[i];
            bool on = modList.GetItemChecked(i + BuiltInModCount);
            string want = Path.Combine(on ? ModsDir : ModsOffDir, Path.GetFileName(d));
            if (string.Equals(d, want, StringComparison.OrdinalIgnoreCase) || Directory.Exists(want)) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(want));
            Directory.Move(d, want);
            modDirs[i] = want;
        }
    }

    // ============================================================ MUNICIÓN
    readonly CheckBox ammoMaster = new DarkCheckBox {
        Text = "Activar opciones de munición", AutoSize = true };
    CheckBox ckInfGun, ckInfMissiles, ckInfSpecial;
    TrackBar tbExtraGun, tbExtraMissiles, tbExtraSpecial, tbMissileGuidance, tbMissileLockRange;
    readonly List<Control> ammoControls = new List<Control>();

    Control Percent(TrackBar tb)
    {
        var value = new Label { AutoSize = true, Margin = new Padding(3, 8, 3, 3) };
        tb.ValueChanged += delegate { value.Text = "+" + tb.Value + "%"; };
        tb.Width = 250;
        var f = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        f.Controls.Add(tb); f.Controls.Add(value);
        value.Text = "+0%";
        return f;
    }

    void AmmoRows(TableLayoutPanel t)
    {
        Header(t, "Munición");
        t.Controls.Add(ammoMaster);
        t.SetColumnSpan(ammoMaster, 2);
        ammoMaster.CheckedChanged += delegate { foreach (var c in ammoControls) c.Enabled = ammoMaster.Checked; };
        ckInfGun = Check("Cañón infinito"); Row(t, "", ckInfGun, "En Fácil y Normal el cañón ya es infinito; esto lo hace infinito también en Difícil, Experto y As.");
        tbExtraGun = new TrackBar { Minimum = 0, Maximum = 500, TickFrequency = 50, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var eg = Percent(tbExtraGun);
        Row(t, "Cañón extra", eg, "Proyectiles de más al cargar el armamento en las dificultades con cañón limitado (p. ej. +100% = 1600 en vez de 800 con el F-16C en Difícil). No hace falta con «Cañón infinito».");
        ckInfMissiles = Check("Misiles comunes infinitos"); Row(t, "", ckInfMissiles, "Los misiles estándar no se acaban.");
        ckInfSpecial = Check("Arma especial infinita (bombas, QAAM, XMAA...)"); Row(t, "", ckInfSpecial, "El arma especial no se acaba.");
        tbExtraMissiles = new TrackBar { Minimum = 0, Maximum = 150, TickFrequency = 15, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var em = Percent(tbExtraMissiles);
        Row(t, "Misiles comunes extra", em, "Se suma al cargar el armamento, hasta un total de 9999.");
        tbExtraSpecial = new TrackBar { Minimum = 0, Maximum = 500, TickFrequency = 50, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var es = Percent(tbExtraSpecial);
        Row(t, "Arma especial extra", es, "Se suma al cargar el armamento, hasta un total de 9999.");
        ammoControls.AddRange(new Control[] { ckInfGun, eg, ckInfMissiles, ckInfSpecial, em, es });
        Header(t, "Guiado");
        tbMissileGuidance = new TrackBar { Minimum = 0, Maximum = 200, TickFrequency = 25, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        Row(t, "Guiado de misiles comunes", Percent(tbMissileGuidance), "+0% usa el guiado original. Sube la barra para aumentar el giro y el ángulo de seguimiento.");
        tbMissileLockRange = new TrackBar { Minimum = 0, Maximum = 200, TickFrequency = 25, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        Row(t, "Alcance de fijación", Percent(tbMissileLockRange), "Aumenta la distancia a la que puedes fijar blancos con el arma seleccionada.");
    }

    void LoadAmmo()
    {
        tbMissileLockRange.Value = Math.Max(100, Math.Min(300, cfg.GetInt("ac6_missile_lock_range_percent", 100))) - 100;
        tbMissileGuidance.Value = Math.Max(100, Math.Min(300, cfg.GetInt("ac6_missile_guidance_percent", 100))) - 100;
        ckInfGun.Checked = cfg.GetBool("ac6_ammo_infinite_gun", false);
        ckInfMissiles.Checked = cfg.GetBool("ac6_ammo_infinite_missiles", false);
        ckInfSpecial.Checked = cfg.GetBool("ac6_ammo_infinite_special", false);
        tbExtraGun.Value = Math.Max(0, Math.Min(500, cfg.GetInt("ac6_ammo_extra_gun", 0)));
        tbExtraMissiles.Value = Math.Max(0, Math.Min(150, cfg.GetInt("ac6_ammo_extra_missiles", 0)));
        tbExtraSpecial.Value = Math.Max(0, Math.Min(500, cfg.GetInt("ac6_ammo_extra_special", 0)));
        ammoMaster.Checked = ckInfGun.Checked || ckInfMissiles.Checked ||
            ckInfSpecial.Checked || tbExtraGun.Value > 0 || tbExtraMissiles.Value > 0 || tbExtraSpecial.Value > 0;
        foreach (var c in ammoControls) c.Enabled = ammoMaster.Checked;
    }

    void SaveAmmo()
    {
        cfg.SetBool("ac6_health_bar", modList.GetItemChecked(HealthModIndex));
        cfg.SetBool("ac6_speed_bar", modList.GetItemChecked(SpeedModIndex));
        cfg.SetBool("ac6_target_health_bars", modList.GetItemChecked(TargetHealthModIndex));
        cfg.SetBool("ac6_missile_mod_enabled", modList.GetItemChecked(MissileModIndex));
        cfg.SetInt("ac6_missile_lock_range_percent", 100 + tbMissileLockRange.Value);
        cfg.SetInt("ac6_missile_guidance_percent", 100 + tbMissileGuidance.Value);
        bool on = ammoMaster.Checked;
        cfg.SetBool("ac6_ammo_infinite_gun", on && ckInfGun.Checked);
        cfg.SetBool("ac6_ammo_infinite_missiles", on && ckInfMissiles.Checked);
        cfg.SetBool("ac6_ammo_infinite_special", on && ckInfSpecial.Checked);
        cfg.SetInt("ac6_ammo_extra_gun", on ? tbExtraGun.Value : 0);
        cfg.SetInt("ac6_ammo_extra_missiles", on ? tbExtraMissiles.Value : 0);
        cfg.SetInt("ac6_ammo_extra_special", on ? tbExtraSpecial.Value : 0);
    }

    TabPage PageRaw(string title, Control content)
    {
        var p = new TabPage(title);
        p.Controls.Add(content);
        return p;
    }
}
