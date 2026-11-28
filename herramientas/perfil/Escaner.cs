// Escáner de memoria del juego para ingeniería inversa (propio). Solo lee.
// La memoria del juego (Xbox 360, big-endian) está en el proceso a partir de
// 0x200000000 (ver los informes de crash: "Guest map: host base").
//
//   Escaner.exe <pid> nuevo   <u8|u16|u32|f32> <valor> <salida.bin>
//   Escaner.exe <pid> filtrar <u8|u16|u32|f32> <valor|=|!|-|+|-1|+1> <entrada.bin> <salida.bin>
//        valor: igual a ese número;  '=' sin cambios;  '!' cambió;  '-' bajó;  '+' subió;
//        '-1' bajó exactamente 1;  '+1' subió exactamente 1
//   Escaner.exe <pid> mostrar <entrada.bin> [máx]
//   Escaner.exe <pid> leer    <dirección hex> <bytes>
// Las listas .bin guardan (dirección del juego, valor anterior) por candidato.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;

static class Escaner
{
    const ulong GuestBase = 0x200000000UL, GuestSize = 0x120000000UL;   // 4,5 GB
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr read);
    [DllImport("kernel32.dll")] static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr addr, out MBI mbi, IntPtr len);
    [StructLayout(LayoutKind.Sequential)]
    struct MBI { public IntPtr BaseAddress, AllocationBase; public uint AllocationProtect; public IntPtr RegionSize; public uint State, Protect, Type; }
    static IntPtr proc;

    static int Size(string t) { return t == "u8" ? 1 : t == "u16" ? 2 : 4; }

    static double Value(byte[] b, int o, string t)
    {
        switch (t)
        {
            case "u8": return b[o];
            case "u16": return (b[o] << 8) | b[o + 1];
            case "u32": return (uint)((b[o] << 24) | (b[o + 1] << 16) | (b[o + 2] << 8) | b[o + 3]);
            default:
                var f = new byte[] { b[o + 3], b[o + 2], b[o + 1], b[o] };
                return BitConverter.ToSingle(f, 0);
        }
    }

    static bool Read(ulong guest, byte[] buf, int len)
    {
        IntPtr n;
        return ReadProcessMemory(proc, (IntPtr)(long)(GuestBase + guest), buf, (IntPtr)len, out n) && (long)n == len;
    }

    static IEnumerable<KeyValuePair<ulong, ulong>> Regions()
    {
        ulong a = GuestBase, end = GuestBase + GuestSize;
        while (a < end)
        {
            MBI m;
            if (VirtualQueryEx(proc, (IntPtr)(long)a, out m, (IntPtr)Marshal.SizeOf(typeof(MBI))) == IntPtr.Zero) break;
            ulong b = (ulong)(long)m.BaseAddress, s = (ulong)(long)m.RegionSize;
            bool ok = m.State == 0x1000 && (m.Protect & 0xEE) != 0 && (m.Protect & 0x100) == 0;   // committed, readable, no guard
            if (ok) yield return new KeyValuePair<ulong, ulong>(Math.Max(b, a) - GuestBase, Math.Min(b + s, end) - Math.Max(b, a));
            a = b + s;
        }
    }

    static void Save(string path, List<KeyValuePair<uint, double>> c)
    {
        using (var w = new BinaryWriter(File.Create(path)))
            foreach (var kv in c) { w.Write(kv.Key); w.Write(kv.Value); }
    }

    static List<KeyValuePair<uint, double>> Load(string path)
    {
        var c = new List<KeyValuePair<uint, double>>();
        using (var r = new BinaryReader(File.OpenRead(path)))
            while (r.BaseStream.Position < r.BaseStream.Length) c.Add(new KeyValuePair<uint, double>(r.ReadUInt32(), r.ReadDouble()));
        return c;
    }

    static bool Match(string op, double old, double now)
    {
        double v;
        switch (op)
        {
            case "=": return now == old;
            case "!": return now != old;
            case "-": return now < old;
            case "+": return now > old;
            case "-1": return Math.Abs(old - now - 1) < 1e-6;
            case "+1": return Math.Abs(now - old - 1) < 1e-6;
        }
        return double.TryParse(op, NumberStyles.Float, CultureInfo.InvariantCulture, out v) && Math.Abs(now - v) < 1e-4;
    }

    static int Main(string[] a)
    {
        if (a.Length < 3) { Console.Error.WriteLine("ver el comentario de Escaner.cs"); return 2; }
        proc = OpenProcess(0x0410, false, int.Parse(a[0]));   // QUERY_INFORMATION | VM_READ
        if (proc == IntPtr.Zero) { Console.Error.WriteLine("no se pudo abrir el proceso"); return 1; }
        string cmd = a[1];
        if (cmd == "nuevo")
        {
            string t = a[2]; int sz = Size(t);
            double want = double.Parse(a[3], CultureInfo.InvariantCulture);
            var res = new List<KeyValuePair<uint, double>>();
            var buf = new byte[1 << 20];
            ulong scanned = 0;
            foreach (var r in Regions())
            {
                for (ulong off = 0; off < r.Value; off += (ulong)buf.Length)
                {
                    int len = (int)Math.Min((ulong)buf.Length, r.Value - off);
                    if (!Read(r.Key + off, buf, len)) continue;
                    scanned += (ulong)len;
                    for (int i = 0; i + sz <= len; i += sz)   // alineado al tamaño
                        if (Math.Abs(Value(buf, i, t) - want) < 1e-4) res.Add(new KeyValuePair<uint, double>((uint)(r.Key + off + (ulong)i), want));
                }
            }
            Save(a[4], res);
            Console.WriteLine("{0} candidatos en {1:0} MB leídos", res.Count, scanned / 1048576.0);
        }
        else if (cmd == "filtrar")
        {
            string t = a[2], op = a[3]; int sz = Size(t);
            var c = Load(a[4]); var res = new List<KeyValuePair<uint, double>>();
            var b = new byte[4];
            foreach (var kv in c)
            {
                if (!Read(kv.Key, b, sz)) continue;
                double now = Value(b, 0, t);
                if (Match(op, kv.Value, now)) res.Add(new KeyValuePair<uint, double>(kv.Key, now));
            }
            Save(a[5], res);
            Console.WriteLine("{0} de {1} candidatos", res.Count, c.Count);
        }
        else if (cmd == "punteros")
        {
            // valores u32 (big-endian) dentro de [lo, hi]: quién apunta a una estructura
            uint lo = uint.Parse(a[2], NumberStyles.HexNumber), hi = uint.Parse(a[3], NumberStyles.HexNumber);
            var buf = new byte[1 << 20];
            int found = 0;
            foreach (var r in Regions())
                for (ulong off = 0; off < r.Value; off += (ulong)buf.Length)
                {
                    int len = (int)Math.Min((ulong)buf.Length, r.Value - off);
                    if (!Read(r.Key + off, buf, len)) continue;
                    for (int i = 0; i + 4 <= len; i += 4)
                    {
                        uint v = (uint)((buf[i] << 24) | (buf[i + 1] << 16) | (buf[i + 2] << 8) | buf[i + 3]);
                        if (v >= lo && v <= hi && found++ < 200)
                            Console.WriteLine("{0:X8} -> {1:X8} (+0x{2:X})", r.Key + off + (ulong)i, v, v - lo);
                    }
                }
            Console.WriteLine("({0} en total)", found);
        }
        else if (cmd == "mostrar")
        {
            var c = Load(a[2]); int max = a.Length > 3 ? int.Parse(a[3]) : 40;
            for (int i = 0; i < c.Count && i < max; i++) Console.WriteLine("{0:X8}  {1}", c[i].Key, c[i].Value);
            Console.WriteLine("({0} en total)", c.Count);
        }
        else if (cmd == "leer")
        {
            ulong addr = ulong.Parse(a[2], NumberStyles.HexNumber); int len = int.Parse(a[3]);
            var b = new byte[len];
            if (!Read(addr, b, len)) { Console.Error.WriteLine("no se pudo leer"); return 1; }
            for (int i = 0; i < len; i += 16)
            {
                var sb = new System.Text.StringBuilder();
                sb.AppendFormat("{0:X8}  ", addr + (ulong)i);
                for (int j = i; j < i + 16 && j < len; j++) sb.AppendFormat("{0:X2} ", b[j]);
                Console.WriteLine(sb.ToString());
            }
        }
        return 0;
    }
}
