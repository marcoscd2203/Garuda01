"""Semilla de CMake para el compilador del launcher (llvm-mingw).

Las ~200 comprobaciones de la configuración (sobre todo de SDL3: cabeceras, funciones y opciones del compilador)
tardan ~100 s y su resultado depende solo del compilador incluido, no del equipo. Este script toma un CMakeCache.txt
configurado con los mismos argumentos que el launcher (pruebas/perfil-compilador.ps1) y escribe
Source/cmake/ac6-semilla-llvm-mingw.cmake, que el launcher pasa con -C si la versión de clang coincide.
Las que dependen del procesador (-march=native: SSE, AVX, BMI2, CRC32...) no se guardan: se comprueban siempre.

    python semilla-cmake.py <CMakeCache.txt> <clang.exe>
"""
import re
import subprocess
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent
SALIDA = AQUI.parent / "Source" / "cmake" / "ac6-semilla-llvm-mingw.cmake"
AYUDAS = ("Have symbol", "Have include", "Have function", "Have library", "Test ", "Result of")
# Solo las que compilan con -march=native sin añadir opciones (snappy) dependen del procesador; las de SDL3 pasan
# su propia opción (-mavx...) y las de /arch: o NEON solo dependen del compilador.
DEL_PROCESADOR = re.compile(r"^SNAPPY_HAVE_(SSSE3|X86_CRC32|BMI2)$|F16C|FMA|LSX|ALTIVEC", re.I)


def main():
    cache, clang = Path(sys.argv[1]), sys.argv[2]
    version = subprocess.run([clang, "--version"], capture_output=True, text=True).stdout.splitlines()[0].strip()
    lineas = cache.read_text(encoding="utf-8", errors="replace").splitlines()
    salida = [f"# clang: {version}",
              "# Resultados de las comprobaciones de CMake con el llvm-mingw incluido (herramientas/semilla-cmake.py).",
              "# El launcher lo pasa con -C solo si la primera línea coincide con «clang --version»."]
    n = 0
    for i, l in enumerate(lineas[1:], 1):
        m = re.match(r"^([A-Za-z0-9_]+):INTERNAL=(.*)$", l)
        if not m or not lineas[i - 1].startswith("//"):
            continue
        ayuda = lineas[i - 1][2:]
        nombre, valor = m.groups()
        if not ayuda.startswith(AYUDAS) or DEL_PROCESADOR.search(nombre):
            continue
        valor = valor.replace("\\", "/").replace('"', '\\"')
        salida.append(f'set({nombre} "{valor}" CACHE INTERNAL "{ayuda}")')
        n += 1
    SALIDA.write_text("\n".join(salida) + "\n", encoding="utf-8", newline="\n")
    print(f"{SALIDA}: {n} comprobaciones ({version})")


if __name__ == "__main__":
    main()
