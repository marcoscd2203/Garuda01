"""Lectura de entradas de DATA00/01.PAC de AC6: de una carpeta con los datos o directamente de la ISO."""
import sys
from pathlib import Path

HERR = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERR / 'traduccion'), str(HERR)]
from ac6_formatos import read_tbl, pac_decompress, xor_pad  # noqa: E402

DISCO = HERR.parent / 'extraido' / 'disco'
ARCHIVOS = ('DATA.TBL', 'DATA00.PAC', 'DATA01.PAC')


class Disco:
    def __init__(self, carpeta: Path = DISCO, iso: Path | None = None):
        if iso and not all((carpeta / n).exists() for n in ARCHIVOS):
            from xiso import Xiso
            x = Xiso(str(iso))
            tbl, pac0, pac1 = (x.abrir(n) for n in ARCHIVOS)
        else:
            tbl, pac0, pac1 = (open(carpeta / n, 'rb') for n in ARCHIVOS)
        self.tbl_raw = tbl.read()
        self.packs, self.entries = read_tbl(self.tbl_raw)
        self.fh = {False: pac0, True: pac1}

    def entry(self, i: int) -> bytes:
        e = self.entries[i]
        f = self.fh[e.data01]
        f.seek(e.offset)
        blob = f.read(e.csize)
        return xor_pad(blob, i) if e.raw else pac_decompress(blob, i)
