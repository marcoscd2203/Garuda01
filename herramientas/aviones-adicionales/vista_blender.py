"""Vistas de comprobación de un avión del mod en Blender (renderizado de verdad, sin ventana).

Exporta el modelo propio montado (cuerpo, piezas mecánicas y cúpula) a OBJ con sus texturas, abre Blender en
modo -b con blender_escena.py y deja en CARPETA vista_*.png (lado, arriba, abajo, frente, tres cuartos,
atrás y la del piloto) y escena.blend para abrirlo a mano.

    python vista_blender.py CARPETA [--pintura 0|1|2] [--blender RUTA]
Blender: el de la Microsoft Store (blender-launcher.exe en WindowsApps) o --blender.
"""
import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

import cabina_propia  # noqa: E402
import construir  # noqa: E402
import harrier  # noqa: E402
import modelo_propio  # noqa: E402
import textura_propia as tp  # noqa: E402
import mecanica as me  # noqa: E402
import piezas as pz  # noqa: E402


def a_obj(m, ruta: Path):
    """Ejes de AC6 (x izquierda, y arriba, z morro) -> Blender (x derecha, y morro, z arriba): un giro."""
    p = np.stack([-m.pos[:, 0], m.pos[:, 2], m.pos[:, 1]], 1)
    n = np.stack([-m.nrm[:, 0], m.nrm[:, 2], m.nrm[:, 1]], 1)
    with open(ruta, 'w', encoding='utf-8') as f:
        f.write(''.join(f'v {a:.5f} {b:.5f} {c:.5f}\n' for a, b, c in p))
        f.write(''.join(f'vt {u:.5f} {1 - v:.5f}\n' for u, v in m.uv))
        f.write(''.join(f'vn {a:.4f} {b:.4f} {c:.4f}\n' for a, b, c in n))
        f.write(''.join(f'f {a}/{a}/{a} {b}/{b}/{b} {c}/{c}/{c}\n' for a, b, c in m.tris + 1))


def blender(ruta=None) -> list:
    if ruta:
        return [ruta]
    ln = Path(os.environ.get('LOCALAPPDATA', '')) / 'Microsoft' / 'WindowsApps' / 'blender-launcher.exe'
    if ln.exists():
        return [str(ln)]
    raise SystemExit('no se encontró Blender (instálalo o pasa --blender)')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('carpeta', type=Path)
    ap.add_argument('--pintura', type=int, default=0)
    ap.add_argument('--receta', type=Path, default=AQUI / 'recetas' / 'harrier.json')
    ap.add_argument('--blender')
    a = ap.parse_args()
    d = a.carpeta.resolve()
    d.mkdir(parents=True, exist_ok=True)
    (d / 'listo.txt').unlink(missing_ok=True)
    receta = json.loads(a.receta.read_text(encoding='utf-8'))

    av = modelo_propio.avion()
    mo = harrier.montar(av.cuerpo, av.dom, av.nombres, av.cupula, propio=True)
    tex = tp.Texturas(av)
    Image.fromarray(tex.difusa(receta['pinturas'][a.pintura])).save(d / 'difusa.png')
    dif_mec = construir.textura_mecanica()[0]
    Image.fromarray(dif_mec).save(d / 'mecanica.png')
    cd, _ = me.pintar_cristal()
    Image.fromarray(cd[..., :3]).save(d / 'cristal.png')
    a_obj(mo.cuerpo, d / 'cuerpo.obj')
    mallas = [{'obj': 'cuerpo.obj', 'textura': 'difusa.png'}]
    if mo.mecanica is not None:
        a_obj(mo.mecanica, d / 'mecanica.obj')
        mallas.append({'obj': 'mecanica.obj', 'textura': 'mecanica.png'})
    for ob, ((tex_, m),) in mo.piezas.items():
        lado = {o: s for s, a, b, *_ in harrier.APOYO_OBJETOS for o in (a, b)}
        if ob in lado:      # compuertas de los apoyos de ala: como quedan con el tren abajo
            g = harrier.APOYO_ENTORNADA * lado[ob]
            m = pz.mover(m, pz.giro((0, 0, 1), g), centro=mo.huesos[ob])
        a_obj(m, d / f'pieza{ob}.obj')
        mallas.append({'obj': f'pieza{ob}.obj', 'textura': 'difusa.png' if tex_ == 'pintura' else 'mecanica.png'})
    if mo.cristal is not None:
        a_obj(pz.unir(mo.cristal, mo.luces), d / 'cristal.obj')
        mallas.append({'obj': 'cristal.obj', 'textura': 'cristal.png', 'cristal': True})
    # Cabina: solo se ve en las vistas del piloto (como en el juego, donde el exterior no la lleva).
    g = cabina_propia.mallas()
    Image.fromarray(cabina_propia.atlas()[0]).save(d / 'cabina.png')
    for n in ('puesto', 'mfd'):
        a_obj(g[n], d / f'cabina_{n}.obj')
        mallas.append({'obj': f'cabina_{n}.obj', 'textura': 'cabina.png', 'cabina': True, 'emite': n == 'mfd'})
    (d / 'escena.json').write_text(json.dumps({'mallas': mallas, 'ojo': [0.0, 0.94, 6.0]}), encoding='utf-8')

    subprocess.Popen(blender(a.blender) + ['-b', '--factory-startup', '--python', str(AQUI / 'blender_escena.py'),
                                           '--', str(d)])
    # El lanzador de la Store vuelve enseguida: se espera a la marca que deja la escena.
    for _ in range(600):
        if (d / 'listo.txt').exists():
            print(f'vistas en {d}')
            return
        time.sleep(1)
    raise SystemExit('Blender no terminó en 10 minutos')


if __name__ == '__main__':
    main()
