"""Lector de mallas NDXR de AC6 (NUD de Namco para Xbox 360, big-endian, version 0x0200).

Estructura (como NDP3):
  cabecera 0x30: 'NDXR', tamano, version u16, n_objetos u16, tipo u16, n_huesos u16,
                 tam_cabeceras u32 (desde 0x30), tam_indices u32, tam_vertices u32, tam_vert_extra u32,
                 esfera f32[4]
  objetos (0x30 c/u): f32[8] esfera/caja, nombre u32, ? u32, hueso_unico s16, n_poligonos u16, ofs_poligonos u32
  poligonos (0x30 c/u): ofs_ind, ofs_vert, ofs_extra, n_vert u16, tipo_vert u8, tipo_uv u8,
                        mat[4] u32, n_ind u16, tam_ind u8, bandera u8, 12 bytes
  despues: materiales, luego (0x30+tam_cabeceras) indices, vertices, extra y nombres.
"""
import struct, sys
from dataclasses import dataclass, field

def u16(b, o): return struct.unpack_from('>H', b, o)[0]
def u32(b, o): return struct.unpack_from('>I', b, o)[0]

def half(h):
    return struct.unpack('>e', struct.pack('>H', h))[0]

@dataclass
class Poli:
    ofs_ind: int; ofs_vert: int; ofs_extra: int; n_vert: int; tipo_vert: int; tipo_uv: int
    mats: list; n_ind: int; tam_ind: int; bandera: int; cab: int
    pos: list = field(default_factory=list); uv: list = field(default_factory=list)
    nrm: list = field(default_factory=list); huesos: list = field(default_factory=list)
    caras: list = field(default_factory=list)

@dataclass
class Objeto:
    nombre: str; esfera: tuple; extra: int; hueso: int; polis: list; cab: int

def zona(b):
    h = dict(tam=u32(b, 4), ver=u16(b, 8), nobj=u16(b, 10), tipo=u16(b, 12), nhue=u16(b, 14),
             cabs=u32(b, 16), ind=u32(b, 20), vert=u32(b, 24), extra=u32(b, 28))
    h['p_ind'] = 0x30 + h['cabs']
    h['p_vert'] = h['p_ind'] + h['ind']
    h['p_extra'] = h['p_vert'] + h['vert']
    h['p_nom'] = h['p_extra'] + h['extra']
    return h

def cstr(b, o):
    e = b.index(0, o); return b[o:e].decode('latin1')

def tam_vertice(tv, tuv):
    """Bytes por vertice en el bloque principal (sin huesos) y en el extra (con huesos)."""
    nt = tv & 0xF; ht = tv & 0xF0
    nrm = {0: 0, 1: 12, 2: 36, 3: 36, 6: 8, 7: 24}.get(nt)
    if nrm is None: raise ValueError(f'tipo de normal {nt:x}')
    if nt in (1, 2, 3): nrm += 4  # w de la posicion en flotante
    # tipo_uv 0x11 en AC6: una UV en float32 y sin color por vertice (comprobado con el F-2A)
    col = 0
    nuv = tuv >> 4
    assert tuv & 0xF == 1, f'tipo uv {tuv:x}'
    if ht == 0:
        return 12 + nrm + col + 8 * nuv, 0
    hue = {0x10: 32, 0x20: 16, 0x40: 8}[ht]
    return 12 + nrm, hue + col + 8 * nuv

def leer(b, geometria=True):
    if b[:4] != b'NDXR': raise ValueError('no es NDXR')
    h = zona(b)
    objs = []
    for i in range(h['nobj']):
        o = 0x30 + i * 0x30
        esf = struct.unpack_from('>8f', b, o)
        nom = cstr(b, h['p_nom'] + u32(b, o + 0x20))
        extra = u32(b, o + 0x24); hueso = struct.unpack_from('>h', b, o + 0x28)[0]
        npol = u16(b, o + 0x2a); ofsp = u32(b, o + 0x2c)
        polis = []
        for j in range(npol):
            p = ofsp + j * 0x30
            pl = Poli(u32(b, p), u32(b, p + 4), u32(b, p + 8), u16(b, p + 12), b[p + 14], b[p + 15],
                      list(struct.unpack_from('>4I', b, p + 16)), u16(b, p + 32), b[p + 34], b[p + 35], p)
            if geometria: leer_geo(b, h, pl)
            polis.append(pl)
        objs.append(Objeto(nom, esf, extra, hueso, polis, o))
    return h, objs

def leer_geo(b, h, pl):
    s1, s2 = tam_vertice(pl.tipo_vert, pl.tipo_uv)
    nt = pl.tipo_vert & 0xF; ht = pl.tipo_vert & 0xF0
    v0 = h['p_vert'] + pl.ofs_vert; e0 = h['p_extra'] + pl.ofs_extra
    nuv = pl.tipo_uv >> 4; ct = pl.tipo_uv & 0xF
    for k in range(pl.n_vert):
        o = v0 + k * s1
        pl.pos.append(struct.unpack_from('>3f', b, o))
        q = o + 12 + (4 if nt in (1, 2, 3) else 0)
        if nt in (6, 7):
            pl.nrm.append(tuple(half(u16(b, q + 2 * i)) for i in range(3)))
        elif nt in (1, 2, 3):
            pl.nrm.append(struct.unpack_from('>3f', b, q))
        if ht == 0:
            u = o + s1 - 8 * nuv
        else:
            eo = e0 + k * s2
            if ht == 0x40:
                pl.huesos.append((tuple(b[eo:eo + 4]), tuple(x / 255 for x in b[eo + 4:eo + 8])))
            u = eo + s2 - 8 * nuv
        if nuv:
            pl.uv.append(struct.unpack_from('>2f', b, u))
    ind = struct.unpack_from(f'>{pl.n_ind}H', b, h['p_ind'] + pl.ofs_ind)
    if pl.tam_ind == 0x40:  # lista de triangulos
        pl.caras = [ind[i:i + 3] for i in range(0, len(ind) - 2, 3)]
    else:  # tiras con 0xFFFF como corte
        par = False; a = c = None; caras = []
        tira = []
        for x in ind:
            if x == 0xFFFF:
                tira = []; continue
            tira.append(x)
            if len(tira) >= 3:
                t = tira[-3:]
                if len(tira) % 2 == 0: t = (t[1], t[0], t[2])
                if len(set(t)) == 3: caras.append(tuple(t))
        pl.caras = caras

def a_obj(objs, ruta, sin_hueso_unico=False):
    with open(ruta, 'w') as f:
        base = 1
        for ob in objs:
            for j, pl in enumerate(ob.polis):
                f.write(f'o {ob.nombre}_{j}\n')
                for p in pl.pos: f.write('v %f %f %f\n' % p)
                for u in pl.uv: f.write('vt %f %f\n' % (u[0], 1 - u[1]))
                for c in pl.caras:
                    if pl.uv: f.write('f ' + ' '.join(f'{x + base}/{x + base}' for x in c) + '\n')
                    else: f.write('f ' + ' '.join(str(x + base) for x in c) + '\n')
                base += len(pl.pos)

if __name__ == '__main__':
    b = open(sys.argv[1], 'rb').read()
    h, objs = leer(b)
    print(h)
    for ob in objs:
        print(ob.nombre, 'hueso', ob.hueso, 'extra', ob.extra,
              [(p.n_vert, hex(p.tipo_vert), hex(p.tipo_uv), p.n_ind, hex(p.tam_ind), [hex(m) for m in p.mats if m], len(p.caras)) for p in ob.polis])
    if len(sys.argv) > 2: a_obj(objs, sys.argv[2])
