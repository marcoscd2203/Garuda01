"""Lectura de entradas de DATA00/01.PAC del disco extraído (sin dependencias externas)."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'traduccion'))
from ac6_formatos import read_tbl, pac_decompress, xor_pad  # noqa: E402

DISCO = Path(__file__).resolve().parents[2] / 'extraido' / 'disco'


class Disco:
    def __init__(self, carpeta: Path = DISCO):
        self.tbl_raw = (carpeta / 'DATA.TBL').read_bytes()
        self.packs, self.entries = read_tbl(self.tbl_raw)
        self.fh = {False: open(carpeta / 'DATA00.PAC', 'rb'), True: open(carpeta / 'DATA01.PAC', 'rb')}

    def entry(self, i: int) -> bytes:
        e = self.entries[i]
        f = self.fh[e.data01]
        f.seek(e.offset)
        blob = f.read(e.csize)
        return xor_pad(blob, i) if e.raw else pac_decompress(blob, i)
