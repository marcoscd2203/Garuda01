"""Fase 3 del renderer nativo: mapa dispositivo D3D del juego -> registros de la GPU.

Lee los dos censos de una misma prueba:
  - ac6_d3d_census_file (lado del juego): memoria del dispositivo D3D en cada draw.
  - ac6_cp_census_file (procesador de comandos): registros 0x2000-0x48FF por draw (en deltas).
Alinea los draws por su cantidad de índices/vértices y busca, para cada registro que cambia,
los campos del dispositivo (desplazamiento en bytes) que llevan su valor en los draws alineados.

  python -I herramientas/mapa_d3d.py <dispositivo.bin> <cp.bin> <salida.csv> [register_table.inc]
"""
import csv
import difflib
import re
import struct
import sys

import numpy as np

REG_FIRST, REG_END = 0x2000, 0x4900
EDRAM_COPY = 6


def read_guest(path):
    out = []
    with open(path, "rb") as f:
        data = f.read()
    pos = 0
    while pos + 36 <= len(data):
        magic, seq, kind, prim, count, device = struct.unpack_from("<6I", data, pos)
        if magic != 0x31575244:
            raise ValueError(f"registro del juego roto en {pos}")
        (t,) = struct.unpack_from("<Q", data, pos + 24)
        (n,) = struct.unpack_from("<I", data, pos + 32)
        mem = np.frombuffer(data, dtype=">u4", count=n // 4, offset=pos + 36).astype(np.uint32)
        out.append((kind, prim, count, device, t, mem))
        pos += 36 + n
    return out


def read_cp(path):
    out = []
    state = np.zeros(REG_END - REG_FIRST, dtype=np.uint32)
    with open(path, "rb") as f:
        data = f.read()
    pos = 0
    while pos + 32 <= len(data):
        magic, seq, prim, count, mode = struct.unpack_from("<5I", data, pos)
        if magic != 0x31445043:
            raise ValueError(f"registro del CP roto en {pos}")
        (t,) = struct.unpack_from("<Q", data, pos + 20)
        (n,) = struct.unpack_from("<I", data, pos + 28)
        pairs = np.frombuffer(data, dtype="<u4", count=n * 2, offset=pos + 32)
        if n:
            state[pairs[0::2] - REG_FIRST] = pairs[1::2]
        pos += 32 + n * 8
        out.append((prim, count, mode, t, state.copy()))
    return out


# Bloques de la sombra de registros del dispositivo (registro inicial, cuántos, desplazamiento).
BLOCKS = [
    (0x2000, 16, 0x2880), (0x2080, 3, 0x28C0), (0x2100, 21, 0x28CC), (0x2180, 5, 0x2920),
    (0x2200, 12, 0x2934), (0x2280, 21, 0x2964), (0x2300, 38, 0x29B8), (0x2380, 8, 0x2A50),
]


def predicted_offsets():
    out = {}
    for first, count, off in BLOCKS:
        for i in range(count):
            out[first + i] = off + 4 * i
    for r in range(0x4000, 0x4800):
        out[r] = 0x780 + 4 * (r - 0x4000)
    for r in range(0x4800, 0x48C0):
        out[r] = 0x480 + 4 * (r - 0x4800)
    return out


def register_names(path):
    names = {}
    if not path:
        return names
    pat = re.compile(r"XE_GPU_REGISTER\((0x[0-9A-Fa-f]+),\s*\w+,\s*(\w+)\)")
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = pat.search(line)
            if m:
                names[int(m.group(1), 16)] = m.group(2)
    return names


def name_of(names, r):
    if r in names:
        return names[r]
    if 0x4000 <= r < 0x4800:
        return f"ALU_CONST_{(r - 0x4000) // 4}.{'xyzw'[(r - 0x4000) % 4]}"
    if 0x4800 <= r < 0x4900:
        return f"FETCH_CONST_{(r - 0x4800) // 6}.{(r - 0x4800) % 6}"
    return ""


def main():
    guest_path, cp_path, out_path = sys.argv[1:4]
    names = register_names(sys.argv[4] if len(sys.argv) > 4 else "")
    guest = read_guest(guest_path)
    cp = [d for d in read_cp(cp_path) if d[2] != EDRAM_COPY]
    print(f"draws del juego: {len(guest)}; draws del CP (sin copias): {len(cp)}")
    if not guest or not cp:
        return

    # Alineación por cantidad y c218.x (la cámara): sin la cámara, los cuadros seguidos tienen la
    # misma secuencia de cantidades y se emparejan draws de cuadros distintos.
    cam_dev, cam_reg = (0x780 + 4 * (0x4368 - 0x4000)) // 4, 0x4368 - REG_FIRST
    g_counts = [(g[2], int(g[5][cam_dev])) for g in guest]
    c_counts = [(c[1], int(c[4][cam_reg])) for c in cp]
    sm = difflib.SequenceMatcher(None, g_counts, c_counts, autojunk=False)
    pairs = []
    for blk in sm.get_matching_blocks():
        if blk.size >= 4:  # solo tramos seguros
            pairs.extend((blk.a + k, blk.b + k) for k in range(blk.size))
    print(f"draws alineados: {len(pairs)} ({100.0 * len(pairs) / len(guest):.1f} % del juego)")
    if len(pairs) < 50:
        print("muy pocos draws alineados")
        return

    D = np.stack([guest[a][5] for a, _ in pairs])  # P x palabras del dispositivo
    R = np.stack([cp[b][4] for _, b in pairs])  # P x registros
    devices = sorted({guest[a][3] for a, _ in pairs})
    print(f"dispositivos: {[hex(d) for d in devices]}")

    varying = [r for r in range(R.shape[1]) if np.any(R[:, r] != R[0, r])]
    print(f"registros que cambian entre draws: {len(varying)}")
    d_vary = np.array([np.any(D[:, w] != D[0, w]) for w in range(D.shape[1])])

    rows = []
    for r in varying:
        col = R[:, r]
        eq = (D == col[:, None]).mean(axis=0)
        eq[~d_vary] = 0  # un campo constante no explica un registro que cambia
        best = np.argsort(-eq)[:3]
        hits = [(int(w) * 4, float(eq[w])) for w in best if eq[w] >= 0.90]
        reg = r + REG_FIRST
        distinct = len(np.unique(col))
        rows.append(
            {
                "registro": f"0x{reg:04X}",
                "nombre": name_of(names, reg),
                "valores_distintos": distinct,
                "campo": f"+0x{hits[0][0]:04X}" if hits else "",
                "acierto": f"{hits[0][1]:.3f}" if hits else "",
                "otros": " ".join(f"+0x{o:04X}:{p:.2f}" for o, p in hits[1:]),
            }
        )
    # Comprobación de la tabla de bloques (también registros que no cambian).
    blocks = predicted_offsets()
    bad = []
    for reg, off in sorted(blocks.items()):
        e = float((D[:, off // 4] == R[:, reg - REG_FIRST]).mean())
        if e < 0.99:
            bad.append((reg, off, e))
    print(f"tabla de bloques: {len(blocks)} registros, {len(blocks) - len(bad)} casan >= 99 %")
    for reg, off, e in bad[:60]:
        print(f"  no casa 0x{reg:04X} {name_of(names, reg)} +0x{off:04X} {e:.3f}")
    with open(out_path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    found = sum(1 for x in rows if x["campo"])
    print(f"registros con campo (>= 90 %): {found} de {len(rows)} -> {out_path}")


if __name__ == "__main__":
    main()
