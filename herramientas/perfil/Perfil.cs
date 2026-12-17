// Perfilador por muestreo para AC6Recomp (propio).
// Uso: Perfil.exe <pid> <segundos> <salida.csv> [hz]
// Suspende cada hilo del proceso ~hz veces por segundo, lee su RIP y lo vuelve a
// reanudar. Escribe: hilo, nombre del hilo, rva (dentro de Garuda.exe o "fuera"),
// muestras. Además un resumen por hilo con su tiempo de CPU.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

static class Perfil {
    const uint THREAD_SUSPEND_RESUME = 0x0002, THREAD_GET_CONTEXT = 0x0008, THREAD_QUERY_LIMITED_INFORMATION = 0x0800;
    const uint CONTEXT_CONTROL = 0x00100001;

    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenThread(uint access, bool inherit, uint id);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll")] static extern uint SuspendThread(IntPtr h);
    [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool GetThreadContext(IntPtr h, IntPtr ctx);
    [DllImport("kernel32.dll")] static extern int GetThreadDescription(IntPtr h, out IntPtr desc);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr p);
    [DllImport("winmm.dll")] static extern uint timeBeginPeriod(uint ms);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr p, IntPtr addr, byte[] buf, IntPtr size, out IntPtr read);
    const int CTX_RSP = 0x98;

    // CONTEXT de x64: 1232 bytes, alineado a 16. ContextFlags en +0x30, Rip en +0xF8.
    const int CTX_SIZE = 1232, CTX_FLAGS = 0x30, CTX_RIP = 0xF8;

    static string ThreadName(IntPtr h) {
        IntPtr p;
        if (GetThreadDescription(h, out p) < 0 || p == IntPtr.Zero) return "";
        string s = Marshal.PtrToStringUni(p) ?? "";
        LocalFree(p);
        return s;
    }

    static int Niveles = 1;  // retornos de Garuda.exe que se apuntan para las muestras en una DLL
    static int Main(string[] args) {
        if (args.Length < 3) { Console.Error.WriteLine("Perfil.exe <pid> <segundos> <salida.csv> [hz]"); return 2; }
        int pid = int.Parse(args[0]);
        double secs = double.Parse(args[1], System.Globalization.CultureInfo.InvariantCulture);
        int hz = args.Length > 3 ? int.Parse(args[3]) : 1000;
        Niveles = args.Length > 4 ? int.Parse(args[4]) : 1;
        var proc = Process.GetProcessById(pid);
        ulong modBase = (ulong)proc.MainModule.BaseAddress.ToInt64();
        ulong modEnd = modBase + (ulong)proc.MainModule.ModuleMemorySize;
        timeBeginPeriod(1);
        // Módulos cargados (para atribuir las muestras fuera de Garuda.exe a su DLL).
        var mods = new List<Tuple<ulong, ulong, string>>();
        foreach (ProcessModule pm in proc.Modules) {
            ulong b = (ulong)pm.BaseAddress.ToInt64();
            mods.Add(Tuple.Create(b, b + (ulong)pm.ModuleMemorySize, pm.ModuleName));
        }
        var modIndex = new Dictionary<long, string>();  // clave negativa -> "dll" o "dll<-0xRVA"
        var stackBuf = new byte[8 * 96];

        IntPtr raw = Marshal.AllocHGlobal(CTX_SIZE + 16);
        IntPtr ctx = new IntPtr((raw.ToInt64() + 15) & ~15L);
        var counts = new Dictionary<long, Dictionary<long, int>>();  // tid -> rva -> n
        var names = new Dictionary<long, string>();
        var cpu0 = new Dictionary<long, TimeSpan>();
        var handles = new Dictionary<int, IntPtr>();
        foreach (ProcessThread t in proc.Threads) { try { cpu0[t.Id] = t.TotalProcessorTime; } catch { } }

        var sw = Stopwatch.StartNew();
        long samples = 0;
        double period = 1000.0 / hz, next = 0;
        while (sw.Elapsed.TotalSeconds < secs) {
            proc.Refresh();
            foreach (ProcessThread t in proc.Threads) {
                IntPtr h;
                if (!handles.TryGetValue(t.Id, out h)) {
                    h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, false, (uint)t.Id);
                    handles[t.Id] = h;
                    if (h != IntPtr.Zero) names[t.Id] = ThreadName(h);
                }
                if (h == IntPtr.Zero) continue;
                // Solo hilos que están corriendo o listos: los que esperan no gastan CPU.
                try { if (t.ThreadState == System.Diagnostics.ThreadState.Wait) continue; } catch { continue; }
                if (SuspendThread(h) == 0xFFFFFFFF) continue;
                Marshal.WriteInt32(ctx, CTX_FLAGS, (int)CONTEXT_CONTROL);
                bool ok = GetThreadContext(h, ctx);
                ulong rip = ok ? (ulong)Marshal.ReadInt64(ctx, CTX_RIP) : 0;
                ResumeThread(h);
                if (!ok) continue;
                long rva = (rip >= modBase && rip < modEnd) ? (long)(rip - modBase) : -1;
                if (rva < 0) {
                    int mi = mods.FindIndex(x => rip >= x.Item1 && rip < x.Item2);
                    string mname = mi >= 0 ? mods[mi].Item3 : "";
                    // Primer retorno dentro de Garuda.exe en la pila: quién llamó a la DLL.
                    ulong rsp = (ulong)Marshal.ReadInt64(ctx, CTX_RSP);
                    IntPtr got;
                    // Hasta 3 retornos (17/12/2026): el primero solo dice «operator new», no quién pidió la memoria.
                    // Es un recorrido aproximado de la pila: puede colarse un retorno viejo.
                    string key = mname;
                    if (ReadProcessMemory(proc.Handle, new IntPtr((long)rsp), stackBuf, new IntPtr(stackBuf.Length), out got)) {
                        int found = 0;
                        for (int k = 0; k + 8 <= got.ToInt64() && found < Niveles; k += 8) {
                            ulong v = BitConverter.ToUInt64(stackBuf, k);
                            if (v >= modBase && v < modEnd) { key += "<-0x" + (v - modBase).ToString("X"); ++found; }
                        }
                    }
                    rva = -2 - (long)(uint)key.GetHashCode();
                    modIndex[rva] = key;
                }
                Dictionary<long, int> m;
                if (!counts.TryGetValue(t.Id, out m)) counts[t.Id] = m = new Dictionary<long, int>();
                int n; m.TryGetValue(rva, out n); m[rva] = n + 1;
                samples++;
            }
            next += period;
            double wait = next - sw.Elapsed.TotalMilliseconds;
            if (wait > 0) Thread.Sleep((int)Math.Ceiling(wait));
        }
        double elapsed = sw.Elapsed.TotalSeconds;

        var outp = new StringBuilder("hilo,nombre,rva,muestras\n");
        foreach (var kv in counts)
            foreach (var r in kv.Value)
                outp.AppendFormat("{0},\"{1}\",{2},{3}\n", kv.Key, Get(names, kv.Key).Replace("\"", "'"),
                                  r.Key < 0 ? "fuera:" + Get(modIndex, r.Key) : "0x" + r.Key.ToString("X"), r.Value);
        File.WriteAllText(args[2], outp.ToString(), Encoding.UTF8);

        var hilos = new StringBuilder("hilo,nombre,cpu_nucleos,muestras\n");
        proc.Refresh();
        foreach (ProcessThread t in proc.Threads) {
            TimeSpan a, b;
            try { b = t.TotalProcessorTime; } catch { continue; }
            if (!cpu0.TryGetValue(t.Id, out a)) a = TimeSpan.Zero;
            int ns = 0; Dictionary<long, int> m;
            if (counts.TryGetValue(t.Id, out m)) foreach (var v in m.Values) ns += v;
            hilos.AppendFormat(System.Globalization.CultureInfo.InvariantCulture,
                               "{0},\"{1}\",{2:0.000},{3}\n", t.Id, Get(names, t.Id).Replace("\"", "'"),
                               (b - a).TotalSeconds / elapsed, ns);
        }
        File.WriteAllText(Path.ChangeExtension(args[2], null) + "-hilos.csv", hilos.ToString(), Encoding.UTF8);
        foreach (var h in handles.Values) if (h != IntPtr.Zero) CloseHandle(h);
        Console.WriteLine("{0} muestras en {1:0.0} s ({2} rondas); base 0x{3:X}", samples, elapsed,
                          (long)(elapsed * hz), modBase);
        return 0;
    }

    static string Get(Dictionary<long, string> d, long k) { string s; return d.TryGetValue(k, out s) ? s : ""; }
}
