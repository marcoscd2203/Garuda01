"""Pinturas de los DLC de AC6 que tenga el usuario (paquetes STFS de la carpeta dlc del juego). Solo lectura.

Cada paquete «AIRCRAFT DATA <PACKnn>» lleva `dlcolorname.dat` («DCN», un byte de cantidad y registros de 34 bytes:
avión, pintura y el nombre en 32 bytes) y una entrada FHM por pintura, comprimida como las del disco (deflate con el
xor de `ac6_formatos.xor_pad`; la clave, el byte bajo del número del recurso, se busca probando las 256).
"""
import sys
import zlib
from pathlib import Path

HERR = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERR / 'traduccion'), str(HERR)]
from ac6_formatos import fhm_get, fhm_kids, xor_pad  # noqa: E402
import stfs  # noqa: E402


def _nombres(dcn: bytes) -> list:
    """[(avión, pintura, nombre)] de un dlcolorname.dat."""
    if dcn[:3] != b'DCN':
        return []
    out = []
    for k in range(dcn[3]):
        r = dcn[4 + 34 * k:4 + 34 * (k + 1)]
        if len(r) == 34:
            out.append((r[0], r[1], r[2:].split(b'\0')[0].decode('latin-1')))
    return out


def _fhm(blob: bytes):
    for clave in range(256):
        try:
            if zlib.decompressobj(-15).decompress(xor_pad(blob[:4096], clave), 4)[:4] == b'FHM ':
                return zlib.decompress(xor_pad(blob, clave), -15)
        except zlib.error:
            pass
    return None


def pintura(carpeta, avion: int, nombre: str, modelo: bytes):
    """La entrada FHM de la pintura DLC `nombre` del avión `avion` (orden del hangar, 8 = F-15E), o None si el usuario
    no tiene ese DLC. Dentro del paquete se reconoce por la forma: la de ese avión tiene los mismos tamaños de los
    hijos (0, 0..2) que su pintura del disco `modelo` (los otros aviones del paquete son otros)."""
    if not carpeta or not Path(carpeta).is_dir():
        return None
    forma = [len(k) for k in fhm_kids(fhm_get(modelo, (0,)))[:3]]
    for p in sorted(Path(carpeta).rglob('*')):
        if not p.is_file() or p.stat().st_size < 0x10000:
            continue
        try:
            pkg = stfs.Stfs(str(p))
            archivos = [e for e in pkg.files() if not e['dir']]
        except Exception:
            continue
        dcn = next((pkg.read(e) for e in archivos if e['name'] == 'dlcolorname.dat'), b'')
        if not any(a == avion and n.startswith(nombre) for a, _, n in _nombres(dcn)):
            continue
        for e in archivos:
            if e['size'] < 0x40000:
                continue
            f = _fhm(pkg.read(e))
            if f and [len(k) for k in fhm_kids(fhm_get(f, (0,)))[:3]] == forma:
                return f
    return None
