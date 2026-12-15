"""Se ejecuta DENTRO de Blender (modo -b): importa las mallas que deja vista_blender.py, les pone sus
texturas y renderiza vistas de comprobación (frente, lado, arriba, abajo, tres cuartos y la del piloto).
Guarda también un .blend para abrirlo a mano.

    blender -b --factory-startup --python blender_escena.py -- CARPETA
CARPETA tiene escena.json (mallas, texturas, ojo del piloto) y recibe vista_*.png, escena.blend y listo.txt.
"""
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

d = Path(sys.argv[sys.argv.index('--') + 1])
esc = json.loads((d / 'escena.json').read_text(encoding='utf-8'))

bpy.ops.wm.read_factory_settings(use_empty=True)
scn = bpy.context.scene


def material(nombre, imagen, cristal=False, emite=False):
    m = bpy.data.materials.new(nombre)
    m.use_nodes = True
    m.use_backface_culling = True      # como el juego: una cara del revés no se ve
    nt = m.node_tree
    bsdf = nt.nodes['Principled BSDF']
    if imagen:
        tex = nt.nodes.new('ShaderNodeTexImage')
        tex.image = bpy.data.images.load(str(d / imagen))
        tex.interpolation = 'Linear'
        nt.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
    bsdf.inputs['Roughness'].default_value = 0.45
    bsdf.inputs['Metallic'].default_value = 0.15
    if emite:
        nt.links.new(tex.outputs['Color'], bsdf.inputs['Emission Color'])
        bsdf.inputs['Emission Strength'].default_value = 1.0
    if cristal:
        bsdf.inputs['Alpha'].default_value = 0.35
        m.blend_method = 'BLEND' if hasattr(m, 'blend_method') else None
    return m


objetos, cabina, exterior = [], [], []
for o in esc['mallas']:
    antes = set(bpy.data.objects)
    bpy.ops.wm.obj_import(filepath=str(d / o['obj']), forward_axis='Y', up_axis='Z')
    for ob in set(bpy.data.objects) - antes:
        ob.data.materials.clear()
        ob.data.materials.append(material(o['obj'], o.get('textura'), o.get('cristal', False), o.get('emite', False)))
        for p in ob.data.polygons:
            p.use_smooth = True
        objetos.append(ob)
        ob.hide_render = o.get('cabina', False)
        (cabina if o.get('cabina') else exterior).append((ob, o['obj']))

# Caja del avión (ejes de Blender: x derecha, y morro, z arriba).
pts = [ob.matrix_world @ Vector(c) for ob in objetos for c in ob.bound_box]
lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
centro, tam = (lo + hi) / 2, max(hi - lo)

mundo = bpy.data.worlds.new('mundo')
mundo.use_nodes = True
mundo.node_tree.nodes['Background'].inputs['Color'].default_value = (0.42, 0.47, 0.55, 1)
mundo.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.6
scn.world = mundo
for ang, fuerza in (((50, 10, 35), 3.5), ((-60, 0, -140), 1.2)):
    luz = bpy.data.lights.new('sol', 'SUN')
    luz.energy = fuerza
    ob = bpy.data.objects.new('sol', luz)
    ob.rotation_euler = [math.radians(a) for a in ang]
    scn.collection.objects.link(ob)

cam_d = bpy.data.cameras.new('cam')
cam = bpy.data.objects.new('cam', cam_d)
scn.collection.objects.link(cam)
scn.camera = cam
scn.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in
    bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
scn.render.resolution_x, scn.render.resolution_y = esc.get('resolucion', [1600, 900])
scn.render.film_transparent = False


def mirar(desde, hacia, orto=None, lente=50):
    cam.location = desde
    cam.rotation_euler = (Vector(hacia) - Vector(desde)).to_track_quat('-Z', 'Y').to_euler()
    if orto:
        cam_d.type, cam_d.ortho_scale = 'ORTHO', orto
    else:
        cam_d.type, cam_d.lens = 'PERSP', lente
    cam_d.clip_start, cam_d.clip_end = 0.01, 500


relleno = bpy.data.lights.new('relleno', 'SUN')
ob = bpy.data.objects.new('relleno', relleno)
ob.rotation_euler = [math.radians(a) for a in (150, 25, 0)]
scn.collection.objects.link(ob)
PATAS = {f'pieza{k}.obj' for k in (111, 113, 114, 116, 118, 125, 129)}
# Lo que el juego esconde con el tren recogido (patas y compuertas abiertas) y el panel «ldgf» que enseña en su lugar.
TREN = PATAS | {f'pieza{k}.obj' for k in (101, 102, 103, 104, 105, 107, 108, 109, 121, 123, 132, 134)}
RECOGIDO = 'pieza95.obj'
lejos = tam * 3
vistas = {
    'lado': (centro + Vector((-lejos, 0, 0)), tam * 1.08),
    'arriba': (centro + Vector((0, 0, lejos)), tam * 1.08),
    'abajo': (centro + Vector((0, 0, -lejos)), tam * 1.08),
    'frente': (centro + Vector((0, lejos, 0)), tam * 0.75),
    'tres_cuartos': (centro + Vector((-0.55, 0.75, 0.35)) * lejos * 0.6, None),
    'atras': (centro + Vector((0.5, -0.8, 0.3)) * lejos * 0.6, None),
    'cerca': (Vector((-5.2, 9.5, 2.6)), None),
    'cerca_abajo': (Vector((-5.0, 6.0, -2.2)), None),
    'cerca_toma': (Vector((-1.9, 9.6, 0.75)), None),
    'cerca_cupula': (Vector((-2.6, 8.4, 2.0)), None),
    'cerca_tobera': (Vector((-3.1, 0.1, -0.75)), None),
    'panza': (Vector((-5.5, 5.5, -15.0)), None),
    'apoyo': (Vector((-4.6, 2.9, -1.7)), None),
    'apoyo_recogido': (Vector((-4.6, 2.9, -1.7)), None),
    'apoyo_atras': (Vector((-3.6, -2.6, -0.9)), None),
    'apoyo_abajo': (Vector((-3.4, 2.2, -2.6)), None),
}
# Vistas propias de la escena (escena.json «vistas»: nombre -> [desde, hacia, lente o null, orto o null], en ejes de
# AC6 x izquierda, y arriba, z morro): sustituyen a las de serie (F-15 S/MTD, 15/12/2026).
propias = {n: (Vector((-v[0][0], v[0][2], v[0][1])), Vector((-v[1][0], v[1][2], v[1][1])), v[2], v[3])
           for n, v in esc.get('vistas', {}).items()}
if propias:
    vistas = {}
    for nombre, (desde, hacia, lente, orto) in propias.items():
        mirar(desde, hacia, orto, lente or 50)
        if orto:
            cam_d.type, cam_d.ortho_scale = 'ORTHO', orto
        else:
            cam_d.type = 'PERSP'
        scn.render.filepath = str(d / f'vista_{nombre}.png')
        bpy.ops.render.render(write_still=True)
for nombre, (desde, orto) in vistas.items():
    if nombre == 'arriba':
        cam.location = desde
        cam.rotation_euler = (0, 0, 0)
        cam_d.type, cam_d.ortho_scale = 'ORTHO', orto
    elif nombre == 'abajo':
        cam.location = desde
        cam.rotation_euler = (math.pi, 0, 0)
        cam_d.type, cam_d.ortho_scale = 'ORTHO', orto
    else:
        hacia = {'cerca_toma': Vector((-0.6, 4.6, 0.15)), 'cerca_cupula': Vector((0, 5.9, 0.8)),
                 'cerca_tobera': Vector((-0.7, 2.4, 0.0)),
                 'panza': Vector((0, 2.2, 0)), 'apoyo': Vector((-2.53, 0.2, -0.55)),
                 'apoyo_recogido': Vector((-2.53, 0.2, -0.05)), 'apoyo_atras': Vector((-2.53, 0.1, -0.2)), 'apoyo_abajo': Vector((-2.53, 0.3, -0.1))}.get(nombre, Vector((0, 4.2, 0.2)) if nombre.startswith('cerca') else centro)
        mirar(desde, hacia, orto, 35 if nombre.startswith(('cerca', 'apoyo')) else 62)
    relleno.energy = 4.0 if nombre == 'panza' else 0.0          # sol de abajo, solo para ver la panza
    recogido = nombre in ('panza', 'apoyo_recogido', 'apoyo_atras')
    for ob, n in exterior:                                        # la panza, como en vuelo: sin el tren
        if n in TREN:
            ob.hide_render = recogido
        elif n == RECOGIDO:
            ob.hide_render = not recogido
    scn.render.filepath = str(d / f'vista_{nombre}.png')
    bpy.ops.render.render(write_still=True)
if 'ojo' in esc:
    x, y, z = esc['ojo']
    ojo = Vector((-x, z, y))
    # Dentro: la cabina propia, sin el fuselaje, el piloto ni el asiento del exterior (como el hijo 16).
    for ob, _ in cabina:
        ob.hide_render = False
    for ob, n in exterior:
        ob.hide_render = n in ('mecanica.obj', 'cuerpo.obj')
    for nombre, mira in (('piloto', (0, 3, -0.35)), ('piloto_abajo', (0, 1.4, -0.9)), ('piloto_izq', (-2, 1.2, -1.3)),
                         ('piloto_der', (2, 1.2, -1.3)), ('piloto_atras', (0.5, -3, -0.5))):
        mirar(ojo, ojo + Vector(mira), None, 18)
        scn.render.filepath = str(d / f'vista_{nombre}.png')
        bpy.ops.render.render(write_still=True)

bpy.ops.wm.save_as_mainfile(filepath=str(d / 'escena.blend'))
(d / 'listo.txt').write_text('ok', encoding='utf-8')
