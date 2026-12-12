// Extracción en paralelo de un zip incluido como recurso (el código del port en el launcher, las herramientas
// en el instalador). ZipArchive no admite varios hilos: cada hilo abre su propia copia del recurso (está mapeado
// en memoria, abrirlo otra vez no cuesta nada) y todos se reparten las entradas con un contador común. Con miles
// de archivos pequeños lo que más tarda es crear cada archivo (y el análisis del antivirus), y eso sí escala con
// los hilos.
//
// C# 5 / .NET Framework 4.5 o posterior (lo compilan build-config.ps1 y crear-setup.ps1).
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Threading;

static class ParallelUnzip
{
    // open: una copia nueva del zip. target: ruta donde va la entrada, o null para saltarla (se llama desde
    // varios hilos). after: al terminar de escribir la entrada (fecha del archivo, por ejemplo).
    // progress(hechas, total): desde el hilo que llama, unas 6 veces por segundo.
    public static void Run(Func<Stream> open, Func<ZipArchiveEntry, string> target, Action<ZipArchiveEntry, string> after,
                           Action<int, int> progress, Func<bool> cancel)
    {
        int total;
        using (var s = open())
        using (var z = new ZipArchive(s, ZipArchiveMode.Read))
            total = z.Entries.Count;
        if (total == 0) return;

        int hilos = Math.Max(1, Math.Min(Math.Min(Environment.ProcessorCount, 8), total / 32 + 1));
        int next = -1, done = 0;
        Exception error = null;
        var dirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var workers = new Thread[hilos];
        for (int w = 0; w < hilos; w++)
        {
            workers[w] = new Thread(() =>
            {
                try
                {
                    var buf = new byte[1 << 17];
                    using (var s = open())
                    using (var z = new ZipArchive(s, ZipArchiveMode.Read))
                    {
                        var entries = z.Entries;
                        for (;;)
                        {
                            if (Volatile.Read(ref error) != null || cancel()) return;
                            int i = Interlocked.Increment(ref next);
                            if (i >= entries.Count) return;
                            var e = entries[i];
                            string f = e.FullName.EndsWith("/") ? null : target(e);
                            if (f != null)
                            {
                                string d = Path.GetDirectoryName(f);
                                lock (dirs) if (dirs.Add(d)) Directory.CreateDirectory(d);
                                using (var input = e.Open())
                                using (var o = new FileStream(f, FileMode.Create, FileAccess.Write, FileShare.None, 1,
                                                              FileOptions.SequentialScan))
                                {
                                    if (e.Length > 0) o.SetLength(e.Length);   // reserva el tamaño de una vez
                                    int r;
                                    while ((r = input.Read(buf, 0, buf.Length)) > 0) o.Write(buf, 0, r);
                                }
                                if (after != null) after(e, f);
                            }
                            Interlocked.Increment(ref done);
                        }
                    }
                }
                catch (Exception ex) { Interlocked.CompareExchange(ref error, ex, null); }
            }) { IsBackground = true, Name = "unzip" };
            workers[w].Start();
        }
        foreach (var t in workers)
            while (!t.Join(150))
                if (progress != null) progress(Volatile.Read(ref done), total);
        if (error != null) throw error;
        if (cancel()) throw new OperationCanceledException();
        if (progress != null) progress(total, total);
    }
}
