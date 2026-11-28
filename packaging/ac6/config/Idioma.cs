// Idioma del launcher y del setup: español o inglés.
//
// Los textos están escritos en español en el código y pasan por L.T("..."); con el inglés se buscan en
// ingles.json (recurso AC6.Ingles.json: { "texto en español": "English text" }). Lo que no esté en el
// diccionario se queda en español, así que un texto nuevo sin traducir se ve pero no rompe nada.
//
// El idioma sale del idioma del juego: «Español (neutro)» (user_language = 5) o el texto en español del
// disco (ac6_disc_text_language = "spanish") ponen todo en español; cualquier otro, en inglés. Sin
// configuración todavía, manda el idioma de Windows.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text;
using System.Web.Script.Serialization;

static class L
{
    public static bool En;
    static Dictionary<string, string> map;

    public static string T(string es)
    {
        if (!En || string.IsNullOrEmpty(es)) return es;
        if (map == null) Load();
        string en;
        return map.TryGetValue(es, out en) ? en : es;
    }

    static void Load()
    {
        map = new Dictionary<string, string>(StringComparer.Ordinal);
        try
        {
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("AC6.Ingles.json"))
            {
                if (s == null) return;
                using (var r = new StreamReader(s, Encoding.UTF8))
                {
                    var d = new JavaScriptSerializer { MaxJsonLength = int.MaxValue }
                        .Deserialize<Dictionary<string, string>>(r.ReadToEnd());
                    foreach (var kv in d) map[kv.Key.Replace("\r\n", "\n")] = kv.Value.Replace("\r\n", "\n");
                }
            }
        }
        catch { }
    }

    // Sin elección todavía: el idioma de Windows.
    public static bool SystemIsSpanish
    {
        get { return CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "es"; }
    }

    // Idioma del juego (ac6recomp.toml) -> idioma de los textos.
    public static bool SpanishFor(long userLanguage, string discText)
    {
        return userLanguage == 5 || string.Equals(discText, "spanish", StringComparison.OrdinalIgnoreCase);
    }
}
