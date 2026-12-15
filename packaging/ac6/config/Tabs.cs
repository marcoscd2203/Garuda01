// AC6Recomp -- pestañas de Configurar AC6.exe que siguen a las de Blaze (AC5):
// Controles (teclas y mando), Munición y dinero, Mods, y lo que se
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
        new[] { "pitch_down", L.T("Bajar el morro") }, new[] { "pitch_up", L.T("Subir el morro") },
        new[] { "roll_left", L.T("Alabeo izquierda") }, new[] { "roll_right", L.T("Alabeo derecha") },
        new[] { "yaw_left", L.T("Guiñada izquierda (LB)") }, new[] { "yaw_right", L.T("Guiñada derecha (RB)") },
        new[] { "accelerate", L.T("Acelerar (RT)") }, new[] { "decelerate", L.T("Frenar (LT)") },
        new[] { "fire_machine_gun", L.T("Cañón (A)") }, new[] { "fire_missile", L.T("Misil / arma especial (B)") },
        new[] { "change_weapon", L.T("Cambiar arma (Back)") }, new[] { "camera_control", L.T("Mantener: ratón mueve la cámara") },
        new[] { "camera_up", L.T("Cámara arriba") }, new[] { "camera_down", L.T("Cámara abajo") },
        new[] { "camera_left", L.T("Cámara izquierda") }, new[] { "camera_right", L.T("Cámara derecha") },
        new[] { "autopilot", L.T("Piloto automático (LB+RB)") }, new[] { "high_g", L.T("Giro alto G (LT+RT)") },
        new[] { "change_view", L.T("Cambiar vista (RS)") }, new[] { "switch_radar_map", L.T("Radar / mapa (X)") },
        new[] { "switch_targets", L.T("Cambiar blanco (Y)") }, new[] { "pause", L.T("Pausa (Start)") },
        new[] { "wingman_up", L.T("Escuadrón: cruceta arriba") }, new[] { "wingman_down", L.T("Escuadrón: cruceta abajo") },
        new[] { "wingman_left", L.T("Escuadrón: cruceta izquierda") }, new[] { "wingman_right", L.T("Escuadrón: cruceta derecha") },
        new[] { "gear", L.T("Tren de aterrizaje (LS)") } };
    public static readonly string[][] Menu = {
        new[] { "up", L.T("Menú: arriba") }, new[] { "down", L.T("Menú: abajo") }, new[] { "left", L.T("Menú: izquierda") },
        new[] { "right", L.T("Menú: derecha") }, new[] { "confirm", L.T("Menú: aceptar (A)") }, new[] { "cancel", L.T("Menú: volver (B)") },
        new[] { "start", L.T("Menú: Start") }, new[] { "back", L.T("Menú: Back") } };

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
        { "Mouse1", L.T("Clic izq.") }, { "Mouse2", L.T("Clic der.") }, { "Mouse3", L.T("Clic central") }, { "Mouse4", L.T("Ratón atrás") },
        { "Mouse5", L.T("Ratón adelante") }, { "MouseWheelUp", L.T("Rueda arriba") }, { "MouseWheelDown", L.T("Rueda abajo") },
        { "LeftControl", L.T("Ctrl izq.") }, { "RightControl", L.T("Ctrl der.") }, { "LeftAlt", L.T("Alt izq.") }, { "RightAlt", L.T("Alt der.") },
        { "Space", L.T("Espacio") }, { "Escape", L.T("Esc") }, { "Backspace", L.T("Retroceso") }, { "Delete", L.T("Supr") },
        { "Left", L.T("Izquierda") }, { "Right", L.T("Derecha") }, { "Up", L.T("Arriba") }, { "Down", L.T("Abajo") }, { "Home", L.T("Inicio") },
        { "End", L.T("Fin") }, { "PageUp", L.T("RePág") }, { "PageDown", L.T("AvPág") }, { "Enter", L.T("Intro") } };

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
        Text = L.T("Asignar tecla");
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = MinimizeBox = false;
        ClientSize = new Size(420, 170);
        KeyPreview = true;
        var area = new Label {
            Text = L.T("Pulsa una tecla, un botón del ratón o mueve la rueda\nsobre este recuadro para \"") + action + "\".",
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
        var clear = new Button { Text = L.T("Dejar sin tecla"), TabStop = false };
        clear.SetBounds(150, 124, 130, 30);
        clear.Click += delegate { Result = ""; Close(); };
        var cancel = new Button { Text = L.T("Cancelar"), TabStop = false };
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


partial class ConfigForm
{
    // ============================================================ JUEGO (añadidos)
    CheckBox ckMute2;
    Label lbVersion;

    void GameExtras(TableLayoutPanel t)
    {
        Header(t, L.T("Audio"));
        ckMute2 = Check(L.T("Silenciar el juego"));
        Row(t, "", ckMute2, L.T("El juego arranca sin sonido."));

        Header(t, L.T("Accesos directos"));
        var sc = new FlowLayoutPanel { AutoSize = true, WrapContents = true, Margin = new Padding(0), Tag = "stretch" };
        sc.Controls.Add(SmallButton(L.T("En el escritorio"), delegate { MakeShortcut(false, false); }));
        sc.Controls.Add(SmallButton(L.T("En el menú Inicio"), delegate { MakeShortcut(true, false); }));
        Row(t, L.T("Crear acceso directo"), sc, L.T("Abre este launcher, con su icono. Si ya existe, se actualiza."));
        var sp = new FlowLayoutPanel { AutoSize = true, WrapContents = true, Margin = new Padding(0), Tag = "stretch" };
        sp.Controls.Add(SmallButton(L.T("En el escritorio"), delegate { MakeShortcut(false, true); }));
        sp.Controls.Add(SmallButton(L.T("En el menú Inicio"), delegate { MakeShortcut(true, true); }));
        Row(t, L.T("Acceso directo al juego"), sp, L.T("Abre el juego directamente, sin pasar por el launcher, con la configuración guardada. Si falta preparar algo, se abre el launcher."));
        var st = SmallButton(L.T("Añadir a la biblioteca de Steam"), delegate
        {
            try { MessageBox.Show(this, SteamLink.Add(Application.ExecutablePath, this), Text, MessageBoxButtons.OK, MessageBoxIcon.Information); }
            catch (Exception ex) { MessageBox.Show(this, L.T("No se pudo añadir el juego a Steam:\n\n") + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); }
        });
        st.Enabled = SteamLink.Installed;
        Row(t, "Steam", st, SteamLink.Installed
            ? L.T("Lo añade como juego que no es de Steam, con su portada, su cabecera, su logo y su icono. Abre el juego directamente. Steam se cierra un momento si está abierto.")
            : L.T("Steam no está instalado en esta PC."));

        Header(t, L.T("Versión"));
        lbVersion = new Label { AutoSize = true, MaximumSize = new Size(560, 0), ForeColor = Theme.Muted };
        Row(t, L.T("Versión instalada"), lbVersion, null);
        // Compilador por PC (Builder.cs): -march=native y ajustes según el hardware.
        Builder.Init(root);
        lbBuild = new Label { AutoSize = true, MaximumSize = new Size(560, 0), ForeColor = Theme.Muted };
        Row(t, L.T("Compilación"), lbBuild, null);
        var build = Theme.MakeButton(L.T("Compilar e instalar para esta PC"), false, 250);
        build.Enabled = Builder.SourceAvailable;
        build.Click += delegate { BuildNow(); lbVersion.Text = VersionText(); };
        var logs = Theme.MakeButton(L.T("Ver registros"), false, 120);
        logs.Click += delegate
        {
            Directory.CreateDirectory(Builder.LogsDir);
            Process.Start("explorer.exe", "\"" + Builder.LogsDir + "\"");
        };
        var bf = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        bf.Controls.Add(build); bf.Controls.Add(logs);
        Row(t, "", bf, build.Enabled ? L.T("Compila Garuda.exe para el procesador y la tarjeta gráfica de esta PC y lo instala aquí. La primera vez tarda bastante. ") +
                                       L.T("Al terminar borra todo lo que no hace falta para jugar.")
                                     : L.T("Esta copia no tiene el código fuente al lado (") + Edition.Dev + ").");
        RefreshBuild();

        // La licencia de DLSS pide nombrar el SDK y las marcas de NVIDIA en los créditos y en «acerca de».
        Header(t, L.T("Créditos y licencias"));
        var credits = new Label { AutoSize = true, MaximumSize = new Size(560, 0), ForeColor = Theme.Muted, Text =
            L.T("Port de fans, sin fines comerciales, basado en AC6_recomp (sal063) y ReXGlue SDK (derivado de Xenia), con plume y XenosRecomp. Ace Combat 6 y sus marcas pertenecen a Bandai Namco Entertainment.") + "\n\n" +
            L.T("Este juego usa NVIDIA DLSS. NVIDIA, el logotipo de NVIDIA, GeForce RTX y DLSS son marcas comerciales o marcas registradas de NVIDIA Corporation. También usa AMD FidelityFX Super Resolution 3.1 e Intel XeSS.") };
        Row(t, L.T("Créditos"), credits, null);
        var lic = Theme.MakeButton(L.T("Ver licencias"), false, 150);
        lic.Click += delegate
        {
            string dir = Path.Combine(Builder.Root, "licencias");
            if (Directory.Exists(dir)) Process.Start("explorer.exe", "\"" + dir + "\"");
            else MessageBox.Show(this, L.T("Las licencias se copian al compilar e instalar el juego."), Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
        };
        Row(t, "", lic, L.T("Las licencias completas, incluidas las condiciones de uso de DLSS, FSR y XeSS, están en la carpeta «licencias» del juego."));
    }

    const string ShortcutName = "Ace Combat 6 - Garuda01";   // el mismo que el instalador (Product.LinkName)
    const string OldShortcutName = "Ace Combat 6 Vulkan";    // hasta v2026.11.29

    // Acceso directo al launcher (este exe) en el escritorio o en el menú Inicio, con WScript.Shell (como el
    // instalador). Se pisa el que hubiera con el mismo nombre.
    [System.Runtime.InteropServices.DllImport("shell32.dll")]
    static extern void SHChangeNotify(int eventId, uint flags, IntPtr item1, IntPtr item2);

    // Icono del juego en HD (16 a 256 px, con el arte) junto al launcher, para los accesos directos: el
    // escritorio y el menú Inicio lo leen de este archivo a la resolución que necesiten.
    static string HdIcon(string dir)
    {
        string ico = Path.Combine(dir, ShortcutName + ".ico");
        try
        {
            using (var s = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("AC6.Config.Icon.ico"))
            {
                if (s == null) return Application.ExecutablePath;
                var b = new byte[s.Length]; s.Read(b, 0, b.Length);
                if (!File.Exists(ico) || new FileInfo(ico).Length != b.Length) File.WriteAllBytes(ico, b);
            }
            return ico;
        }
        catch { return Application.ExecutablePath; }
    }

    // Acceso que abre el juego sin el launcher («--jugar»). El desinstalador borra los dos nombres (español e inglés).
    static string PlayShortcutName { get { return ShortcutName + (L.En ? " (Play)" : " (Jugar)"); } }

    void MakeShortcut(bool startMenu, bool play)
    {
        string exe = Application.ExecutablePath;
        string dir = startMenu ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), ShortcutName)
                               : Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        string lnk = Path.Combine(dir, (play ? PlayShortcutName : ShortcutName) + ".lnk");
        // El acceso con el nombre de antes (y su carpeta del menú Inicio) se sustituye por este.
        try
        {
            string old = startMenu ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), OldShortcutName)
                                   : Path.Combine(dir, OldShortcutName + ".lnk");
            if (startMenu && Directory.Exists(old)) Directory.Delete(old, true);
            else if (!startMenu && File.Exists(old)) File.Delete(old);
        }
        catch { }
        object shell = null, link = null;
        try
        {
            Directory.CreateDirectory(dir);
            shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
            link = shell.GetType().InvokeMember("CreateShortcut", System.Reflection.BindingFlags.InvokeMethod, null, shell, new object[] { lnk });
            var lt = link.GetType();
            Action<string, object> set = (n, v) => lt.InvokeMember(n, System.Reflection.BindingFlags.SetProperty, null, link, new[] { v });
            set("TargetPath", exe);
            if (play) set("Arguments", "--jugar");
            set("WorkingDirectory", Path.GetDirectoryName(exe));
            set("IconLocation", HdIcon(Path.GetDirectoryName(exe)) + ",0");
            set("Description", play ? L.T("Ace Combat 6 · Garuda01 (abre el juego directamente)") : "Ace Combat 6 · Garuda01");
            lt.InvokeMember("Save", System.Reflection.BindingFlags.InvokeMethod, null, link, null);
            SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);   // SHCNE_ASSOCCHANGED: Windows recarga los iconos
            MessageBox.Show(this, L.T("Acceso directo creado:\n") + lnk, Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, L.T("No se pudo crear el acceso directo:\n") + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
        finally
        {
            if (link != null) System.Runtime.InteropServices.Marshal.FinalReleaseComObject(link);
            if (shell != null) System.Runtime.InteropServices.Marshal.FinalReleaseComObject(shell);
        }
    }

    string DevTool(string name)
    {
        return Path.Combine(Path.GetDirectoryName(root.TrimEnd('\\')), Edition.Dev, "herramientas", name);
    }

    string VersionText()
    {
        string exe = Launcher.Exe(root);
        if (!File.Exists(exe)) return L.T("No está Garuda.exe en esta carpeta.");
        var fi = new FileInfo(exe);
        return string.Format(L.T("Garuda.exe del {0:dd/MM/yyyy HH:mm} ({1:0.0} MB)"), fi.LastWriteTime, fi.Length / 1048576.0);
    }

    // Cambia la carpeta de partidas (user_data_root). Copia sin sobrescribir y solo si
    // la nueva está vacía; la carpeta anterior no se toca.
    void ChangeSavesDir(string dir = null)
    {
        if (dir == null)
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Carpeta donde guardar las partidas de AC6"), ShowNewFolderButton = true })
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
                MessageBox.Show(this, L.T("¿Copiar tus partidas actuales a la nueva carpeta?\n\n") + old + "\n→ " + dir +
                                L.T("\n\nLa carpeta anterior no se modifica."), Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes)
                CopyTree(old, dir);
            else if (newHas)
                MessageBox.Show(this, L.T("La carpeta elegida ya tiene contenido; el juego usará esas partidas."), Text);
        }
        catch (Exception e) { MessageBox.Show(this, L.T("No se pudo usar esa carpeta:\n") + e.Message, Text); return; }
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
    ComboBox cbInvL, cbInvR, cbGlyphs;
    // Valores de ac6_pad_glyphs (los mismos que el menú F4 del juego y la carpeta glifos/<estilo>).
    static readonly string[] GlyphValues = { "auto", "xbox360", "xboxseries", "playstation", "switch" };
    static readonly string[] PadButtons = { "A", "B", "X", "Y", "LB", "RB", "BACK", "START", "LS", "RS", "UP", "DOWN", "LEFT", "RIGHT" };
    static readonly string[] PadNames = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start", L.T("Clic stick izq. (LS)"), L.T("Clic stick der. (RS)"),
                                          L.T("Cruceta arriba"), L.T("Cruceta abajo"), L.T("Cruceta izquierda"), L.T("Cruceta derecha") };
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
        Header(t, L.T("Mando"));
        Note(t, L.T("Los mandos XInput (Xbox) funcionan sin configurar nada. Esto ajusta cómo los lee el juego."));
        cbGlyphs = Combo(new[] { L.T("Automático (el mando en uso)"), L.T("Xbox 360 (originales)"), "Xbox Series", "PlayStation", "Nintendo Switch" });
        Row(t, L.T("Iconos de botones"), cbGlyphs, L.T("Automático: los del mando que estés usando; un mando de Xbox 360 o el teclado dejan los originales."));
        tbDzL = Slider(0, 50); Row(t, L.T("Zona muerta stick izquierdo"), tbDzL, L.T("0 = la del juego. Súbela si el avión se mueve solo."));
        tbDzR = Slider(0, 50); Row(t, L.T("Zona muerta stick derecho"), tbDzR, L.T("0 = la del juego. Súbela si la cámara se mueve sola."));
        tbPadSens = Slider(50, 200); Row(t, L.T("Sensibilidad de los sticks"), tbPadSens, "100 = original.");
        tbTrigDz = Slider(0, 50); Row(t, L.T("Zona muerta de gatillos"), tbTrigDz, L.T("Cuánto hay que apretar el gatillo para que cuente."));
        string[] inv = { "No", "Izquierda/derecha", "Arriba/abajo", L.T("Ambos") };
        cbInvL = Combo(inv); Row(t, L.T("Invertir stick izquierdo"), cbInvL, L.T("Cambia el sentido del avión (stick izquierdo)."));
        cbInvR = Combo(inv); Row(t, L.T("Invertir stick derecho"), cbInvR, L.T("Cambia el sentido de la cámara (stick derecho)."));
        Advanced(t);
        Header(t, L.T("Reasignar botones del mando"));
        for (int i = 0; i < PadButtons.Length; i++)
        {
            var c = Combo(PadNames);
            remapBoxes[i] = c;
            Row(t, L.T("Botón ") + PadNames[i] + " hace", c, null);
        }
        var resetPad = Theme.MakeButton(L.T("Botones originales"), false, 160);
        resetPad.Click += delegate { for (int i = 0; i < remapBoxes.Length; i++) remapBoxes[i].SelectedIndex = i; };
        Row(t, "", resetPad, null);
        FoldAdvanced(t);
        outer.Controls.Add(t);

        // --- teclado y ratón
        var k = Grid();
        k.Dock = DockStyle.None; k.AutoScroll = false; k.AutoSize = true; k.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        k.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        Header(k, L.T("Teclado y ratón"));
        ckKbm = Check(L.T("Activar teclado y ratón (controles estilo AC7)")); Row(k, "", ckKbm, L.T("Vuela con el ratón y el teclado; las teclas se eligen más abajo."));
        ckPadQuit = Check(L.T("Mando: BACK (Select) mantenido 3 s cierra el juego")); Row(k, "", ckPadQuit, L.T("Salir sin soltar el mando."));
        ckEscQuit = Check(L.T("ESC cierra el juego")); Row(k, "", ckEscQuit, L.T("Con teclado y ratón activado, ESC es la pausa y no cierra el juego."));
        ckPadless = Check(L.T("Mando virtual si no hay ninguno conectado")); Row(k, "", ckPadless, L.T("Necesario para jugar solo con teclado y ratón."));
        tbSensX = Slider(1, 50); Row(k, L.T("Sensibilidad horizontal del ratón"), tbSensX, L.T("Cuánto vira la cámara o el avión al mover el ratón a los lados."));
        tbSensY = Slider(1, 50); Row(k, L.T("Sensibilidad vertical del ratón"), tbSensY, L.T("Cuánto cabecea al mover el ratón arriba o abajo."));
        ckInvX = Check(L.T("Invertir eje horizontal")); Row(k, "", ckInvX, L.T("Mover el ratón a la derecha vira a la izquierda."));
        ckInvY = Check(L.T("Ratón abajo = morro abajo")); Row(k, "", ckInvY, L.T("Como una palanca de avión invertida."));
        outer.Controls.Add(k);

        var g = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 3, Padding = new Padding(2, 4, 8, 4) };
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 260));
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 140));
        g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 140));
        foreach (string h in new[] { L.T("Acción"), "Tecla 1", "Tecla 2" })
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
        var resetKeys = Theme.MakeButton(L.T("Teclas por defecto"), false, 160);
        resetKeys.Click += delegate { LoadBindings(new Toml(null, Keys6.DefaultFile)); };
        outer.Controls.Add(resetKeys);
        return PageRaw(L.T("Controles"), scroll);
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
        cbGlyphs.SelectedIndex = Math.Max(0, Array.IndexOf(GlyphValues, cfg.GetString("ac6_pad_glyphs", "auto").Trim().ToLowerInvariant()));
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
        cfg.SetString("ac6_pad_glyphs", GlyphValues[Math.Max(0, cbGlyphs.SelectedIndex)]);
        cfg.SetInt("ac6_pad_invert_left", cbInvL.SelectedIndex);
        cfg.SetInt("ac6_pad_invert_right", cbInvR.SelectedIndex);
        var remap = new List<string>();
        for (int i = 0; i < remapBoxes.Length; i++)
            if (remapBoxes[i].SelectedIndex != i) remap.Add(PadButtons[i] + "=" + PadButtons[remapBoxes[i].SelectedIndex]);
        if (remap.Count > 0) cfg.SetString("ac6_pad_remap", string.Join(";", remap.ToArray())); else cfg.Remove("ac6_pad_remap");
    }

    // Teclado y ratón (ac6_input.toml) en t.
    void WriteInput(Toml t)
    {
        foreach (var kv in binds)
        {
            string sec = kv.Key.Substring(0, kv.Key.IndexOf('.')), key = kv.Key.Substring(kv.Key.IndexOf('.') + 1);
            t.SetRaw(key, Keys6.ToArray(kv.Value), sec);
        }
        t.SetDouble("sensitivity_x", tbSensX.Value / 10.0, "mouse");
        t.SetDouble("sensitivity_y", tbSensY.Value / 10.0, "mouse");
        t.SetBool("invert_x", ckInvX.Checked, "mouse");
        t.SetBool("invert_y", ckInvY.Checked, "mouse");
    }

    // Lo que se guardaría en ac6_input.toml (para saber si hay cambios sin guardar).
    string InputText()
    {
        var t = (input.Exists ? input : new Toml(InputPath(), Keys6.DefaultFile)).Copy();
        WriteInput(t);
        return t.Text;
    }

    void SaveInput()
    {
        // ac6_input.toml: se crea con los valores por defecto si aún no existe
        if (!input.Exists) input = new Toml(InputPath(), Keys6.DefaultFile);
        WriteInput(input);
        input.Save();
    }

    // Carpetas de mods activadas o desactivadas en la lista y aún sin mover.
    bool ModFoldersChanged()
    {
        for (int i = 0; i < modDirs.Count && i + BuiltInModCount < modList.Items.Count; i++)
        {
            bool on = modList.GetItemChecked(i + BuiltInModCount);
            bool inOn = string.Equals(Path.GetDirectoryName(modDirs[i]).TrimEnd('\\'), ModsDir.TrimEnd('\\'),StringComparison.OrdinalIgnoreCase);
            if (on != inOn) return true;
        }
        return false;
    }

    // ============================================================ MODS
    readonly CheckedListBox modList = new CheckedListBox { Dock = DockStyle.Fill, CheckOnClick = true };
    const int IntroModIndex = 0, MissileModIndex = 1, HealthModIndex = 2, SpeedModIndex = 3,
              TargetHealthModIndex = 4, StabilityModIndex = 5, BuiltInModCount = 6;
    readonly List<string> modDirs = new List<string>();
    string ModsDir { get { return Path.Combine(SavesRoot(), "mods"); } }
    string ModsOffDir { get { return Path.Combine(SavesRoot(), "mods-desactivados"); } }

    // Mods, munición y guiado en una sola página (antes eran dos con remisiones entre ellas).
    TabPage ModsTab()
    {
        var t = Grid();
        Header(t, L.T("Mods instalados"));
        var help = new Label { Text = L.T("Marca los mods que quieras usar. Los de la carpeta de mods se activan o desactivan al guardar."),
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
        f.Controls.Add(SmallButton(L.T("Abrir carpeta de mods"), delegate { OpenFolder(ModsDir); }));
        f.Controls.Add(SmallButton(L.T("Actualizar lista"), LoadModFolders));
        t.Controls.Add(f);
        t.SetColumnSpan(f, 2);
        AmmoRows(t);
        Header(t, L.T("Texturas propias (solo para crear mods)"));
        ckTexReplace = Check(L.T("Cargar mis texturas (.dds)"));
        Row(t, "", ckTexReplace, L.T("Usa tus DDS de mods\\<mod>\\textures u override\\textures en lugar de las del juego. La instalación no trae ninguno: para jugar, déjalo apagado (activado sin archivos no cambia nada)."));
        ckTexSwaps = Check(L.T("Volcar las texturas del juego (.dds)"));
        Row(t, "", ckTexSwaps, L.T("Guarda cada textura que carga el juego para poder editarla. Ocupa disco y no mejora la imagen: solo para hacer mods."));
        return Page(L.T("Mods"), t);
    }

    void LoadMods()
    {
        modList.Items.Clear();
        modList.Items.Add(L.T("Saltar la intro hasta la pantalla de título"), ckSkipIntro.Checked);
        bool hasMissileAdjustments = tbMissileGuidance.Value > 0 || tbMissileLockRange.Value > 0;
        modList.Items.Add(L.T("Guiado y alcance de misiles"), cfg.GetBool("ac6_missile_mod_enabled", hasMissileAdjustments));
        modList.Items.Add(L.T("Barra de vida del avión"), cfg.GetBool("ac6_health_bar", false));
        modList.Items.Add(L.T("Barra de velocidad del avión"), cfg.GetBool("ac6_speed_bar", false));
        modList.Items.Add(L.T("Barras de vida de aliados y enemigos"), cfg.GetBool("ac6_target_health_bars", false));
        modList.Items.Add(L.T("Más estabilidad del F-2A y el CFA-44 en giros de alta G"), cfg.GetBool("ac6_flight_stability", false));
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
        Text = L.T("Activar opciones de munición"), AutoSize = true };
    CheckBox ckInfGun, ckInfMissiles, ckInfSpecial;
    TrackBar tbExtraGun, tbExtraMissiles, tbExtraSpecial, tbMissileGuidance, tbMissileLockRange;
    NumericUpDown nuCredits;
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
        Header(t, L.T("Munición"));
        t.Controls.Add(ammoMaster);
        t.SetColumnSpan(ammoMaster, 2);
        ammoMaster.CheckedChanged += delegate { foreach (var c in ammoControls) c.Enabled = ammoMaster.Checked; };
        ckInfGun = Check(L.T("Cañón infinito")); Row(t, "", ckInfGun, L.T("En Fácil y Normal el cañón ya es infinito; esto lo hace infinito también en Difícil, Experto y As."));
        tbExtraGun = new TrackBar { Minimum = 0, Maximum = 500, TickFrequency = 50, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var eg = Percent(tbExtraGun);
        Row(t, L.T("Cañón extra"), eg, L.T("Proyectiles de más al cargar el armamento en las dificultades con cañón limitado (p. ej. +100% = 1600 en vez de 800 con el F-16C en Difícil). No hace falta con «Cañón infinito»."));
        ckInfMissiles = Check(L.T("Misiles comunes infinitos")); Row(t, "", ckInfMissiles, L.T("Los misiles estándar no se acaban."));
        ckInfSpecial = Check(L.T("Arma especial infinita (bombas, QAAM, XMAA...)")); Row(t, "", ckInfSpecial, L.T("El arma especial no se acaba."));
        tbExtraMissiles = new TrackBar { Minimum = 0, Maximum = 150, TickFrequency = 15, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var em = Percent(tbExtraMissiles);
        Row(t, L.T("Misiles comunes extra"), em, L.T("Se suma al cargar el armamento, hasta un total de 9999."));
        tbExtraSpecial = new TrackBar { Minimum = 0, Maximum = 500, TickFrequency = 50, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        var es = Percent(tbExtraSpecial);
        Row(t, L.T("Arma especial extra"), es, L.T("Se suma al cargar el armamento, hasta un total de 9999."));
        ammoControls.AddRange(new Control[] { ckInfGun, eg, ckInfMissiles, ckInfSpecial, em, es });
        Header(t, L.T("Créditos"));
        nuCredits = Num(0, 99999999);
        nuCredits.Width = 130;
        nuCredits.ThousandsSeparator = true;
        Row(t, L.T("Créditos de la campaña"), nuCredits,
            L.T("0 = los del juego, sin cambios (una campaña nueva empieza con 0). Con otra cantidad, tu cuenta del hangar pasa a tenerla al cargar la partida o empezar una campaña; comprar y vender la siguen cambiando."));
        Header(t, L.T("Guiado"));
        tbMissileGuidance = new TrackBar { Minimum = 0, Maximum = 200, TickFrequency = 25, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        Row(t, L.T("Guiado de misiles comunes"), Percent(tbMissileGuidance), L.T("+0% usa el guiado original. Sube la barra para aumentar el giro y el ángulo de seguimiento."));
        tbMissileLockRange = new TrackBar { Minimum = 0, Maximum = 200, TickFrequency = 25, LargeChange = 25, SmallChange = 5, AutoSize = false, Height = 32 };
        Row(t, L.T("Alcance de fijación"), Percent(tbMissileLockRange), L.T("Aumenta la distancia a la que puedes fijar blancos con el arma seleccionada."));
    }

    void LoadAmmo()
    {
        tbMissileLockRange.Value = Math.Max(100, Math.Min(300, cfg.GetInt("ac6_missile_lock_range_percent", 100))) - 100;
        tbMissileGuidance.Value = Math.Max(100, Math.Min(300, cfg.GetInt("ac6_missile_guidance_percent", 100))) - 100;
        nuCredits.Value = Math.Max(0, Math.Min(99999999, cfg.GetInt("ac6_credits", 0)));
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
        cfg.SetBool("ac6_flight_stability", modList.GetItemChecked(StabilityModIndex));
        cfg.SetBool("ac6_missile_mod_enabled", modList.GetItemChecked(MissileModIndex));
        cfg.SetInt("ac6_missile_lock_range_percent", 100 + tbMissileLockRange.Value);
        cfg.SetInt("ac6_missile_guidance_percent", 100 + tbMissileGuidance.Value);
        cfg.SetInt("ac6_credits", (int)nuCredits.Value);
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
