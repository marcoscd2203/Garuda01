"""Remasterización de los videos del disco (por ahora la apertura): 1280x720 -> 2560x1440 con Real-ESRGAN.

Los videos de moviepack.bin tienen la cabecera ASF retocada por Namco, así que no se leen aparte: el propio port los
reproduce y guarda cada cuadro (ac6_movie_dump, src/ac6_movie_hd.cpp). Después:
  1. Real-ESRGAN (realesr-animevideov3, x2) agranda los cuadros por tandas.
  2. Garuda.exe --ac6_movie_encode los codifica en H.264 mientras llegan, y los va borrando.
  3. El MP4 queda en <remaster>/videos/<posición en moviepack.bin>.mp4; el port lo pinta en lugar del original.

    python video.py --exe Garuda.exe --iso JUEGO.iso --salida remaster
    python video.py --exe ... --iso ... --salida ... --cuadros CARPETA   # con un volcado ya hecho (salta el paso 0)

Usa una carpeta temporal propia (también como carpeta de partidas del juego): no toca las partidas del usuario.
Hacen falta ~1,5 GB libres mientras dura (los cuadros del volcado) y unos 10 minutos con una GPU actual.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

AQUI = Path(__file__).resolve().parent
ESRGAN = AQUI / "realesrgan" / "realesrgan-ncnn-vulkan.exe"
MODELO = "realesr-animevideov3"
ESCALA = 2
TANDA = 120
# Videos que se remasterizan: posición en moviepack.bin (la apertura).
VIDEOS = {"09D07800": "apertura"}
ESPERA_VOLCADO = 600  # s como máximo


def argumentos_juego(tmp: Path, iso: str) -> list[str]:
    datos = (tmp / "partidas").as_posix()
    return [f"--game_iso={Path(iso).as_posix()}", f"--user_data_root={datos}", "--audio_mute=true",
            "--ac6_test_offscreen=true", "--headless=true", "--fullscreen=false", "--log_level=warn",
            f"--log_file={(tmp / 'juego.log').as_posix()}", "--log_new_file_per_launch=false"]


def volcar(exe: Path, iso: str, tmp: Path) -> Path:
    """Arranca el juego sin saltar la intro y vuelca los cuadros de la apertura. Devuelve la carpeta del volcado."""
    destino = tmp / "volcado"
    destino.mkdir(parents=True, exist_ok=True)
    (tmp / "partidas").mkdir(exist_ok=True)
    args = argumentos_juego(tmp, iso) + [
        "--ac6_skip_intro=false", f"--ac6_movie_dump={destino.as_posix()}", "--ac6_movie_hd=false",
        "--ac6_movies_remaster=false", "--ac6_movies_60=false", "--window_width=1280", "--window_height=720",
        "--draw_resolution_scale_x=1", "--draw_resolution_scale_y=1", "--resolution_scale=1",
        "--ac6_screenshot_seconds=0"]
    print("arrancando el juego para volcar la apertura...", flush=True)
    p = subprocess.Popen([str(exe)] + args, cwd=str(tmp))
    t0 = time.time()
    try:
        while time.time() - t0 < ESPERA_VOLCADO:
            if p.poll() is not None:
                raise RuntimeError(f"el juego terminó antes de tiempo ({p.returncode})")
            hechos = [destino / v for v in VIDEOS if (destino / v / "fin.txt").exists()]
            if len(hechos) == len(VIDEOS):
                break
            time.sleep(1)
        else:
            raise RuntimeError("la apertura no terminó a tiempo")
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
    print(f"volcado en {time.time() - t0:.0f} s", flush=True)
    return destino


def completar(carpeta: Path) -> int:
    """Rellena los números que faltan con el cuadro anterior (el juego a veces no muestra alguno). Devuelve el total."""
    total = int((carpeta / "fin.txt").read_text().split()[0])
    anterior = None
    for n in range(1, total + 1):
        p = carpeta / f"{n:05d}.jpg"
        if p.exists():
            anterior = p
        elif anterior is not None:
            shutil.copyfile(anterior, p)
        else:
            primero = next(carpeta.glob("*.jpg"))
            shutil.copyfile(primero, p)
            anterior = p
    return total


def remasterizar(exe: Path, iso: str, cuadros: Path, total: int, salida: Path, tmp: Path):
    cola = tmp / "codificar"
    if cola.exists():
        shutil.rmtree(cola)
    cola.mkdir(parents=True)
    salida.parent.mkdir(parents=True, exist_ok=True)
    enc = subprocess.Popen([str(exe)] + argumentos_juego(tmp, iso) +
                           [f"--ac6_movie_encode={cola.as_posix()}|{salida.as_posix()}"], cwd=str(tmp))
    hilos = max(2, min(8, (os.cpu_count() or 4) // 2))
    t0 = time.time()
    try:
        for a in range(1, total + 1, TANDA):
            b = min(total, a + TANDA - 1)
            ent, sal = tmp / "tanda-in", tmp / "tanda-out"
            for d in (ent, sal):
                if d.exists():
                    shutil.rmtree(d)
                d.mkdir()
            for n in range(a, b + 1):
                shutil.copyfile(cuadros / f"{n:05d}.jpg", ent / f"{n:05d}.jpg")
            r = subprocess.run([str(ESRGAN), "-i", str(ent), "-o", str(sal), "-n", MODELO, "-s", str(ESCALA),
                                "-f", "png", "-j", f"{hilos}:2:{hilos}"], capture_output=True, text=True,
                               cwd=str(ESRGAN.parent))
            for n in range(a, b + 1):
                p = sal / f"{n:05d}.png"
                if not p.exists():
                    raise RuntimeError(f"Real-ESRGAN no generó el cuadro {n}: {r.stderr[-400:]}")
                p.replace(cola / p.name)   # el codificador solo ve cuadros completos
            if enc.poll() is not None:
                raise RuntimeError(f"el codificador terminó antes de tiempo ({enc.returncode})")
            print(f"  {b}/{total} cuadros ({time.time() - t0:.0f} s)", flush=True)
        (cola / "fin.txt").write_text(str(total))
        code = enc.wait(timeout=600)
        if code != 0 or not salida.exists():
            raise RuntimeError(f"el codificador falló ({code})")
    finally:
        if enc.poll() is None:
            enc.kill()
            enc.wait()
    print(f"{salida} ({salida.stat().st_size / 1e6:.0f} MB) en {time.time() - t0:.0f} s", flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True, help="Garuda.exe del port")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--salida", required=True, help="carpeta del remaster (deja videos/<posición>.mp4)")
    ap.add_argument("--cuadros", help="carpeta de un volcado ya hecho (con <posición>/fin.txt)")
    ap.add_argument("--forzar", action="store_true")
    a = ap.parse_args()
    exe, salida = Path(a.exe).resolve(), Path(a.salida).resolve() / "videos"
    pendientes = [v for v in VIDEOS if a.forzar or not (salida / f"{v}.mp4").exists()]
    if not pendientes:
        print("ya está")
        return
    with tempfile.TemporaryDirectory(prefix="ac6-video-") as t:
        tmp = Path(t)
        volcado = Path(a.cuadros) if a.cuadros else volcar(exe, a.iso, tmp)
        for v in pendientes:
            carpeta = volcado / v
            total = completar(carpeta)
            print(f"{VIDEOS[v]} ({v}): {total} cuadros", flush=True)
            remasterizar(exe, a.iso, carpeta, total, salida / f"{v}.mp4", tmp)


if __name__ == "__main__":
    sys.exit(main())
