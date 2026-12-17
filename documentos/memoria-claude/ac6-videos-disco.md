---
name: ac6-videos-disco
description: Videos del disco (moviepack.bin) y la apertura remasterizada: identificación, volcado, codificación y reproducción HD
metadata:
  type: project
---

`moviepack.bin` lleva 4 videos ASF/WMV 1280x720 29,97 con la cabecera retocada por Namco («BNK»): no se leen aparte,
el propio juego los decodifica. La apertura está en la posición `0x9D07800` (3177 cuadros). En `rex_sub_821D9140`:
`player+8` = posición del video, `decodificador = player+64`, `+16` = último cuadro decodificado, `+20/+24` = cadencia.

Apertura HD (16/12/2026): `ac6_movie_dump` vuelca los cuadros (solo con ventana visible o `--ac6_test_offscreen`:
oculta/minimizada no hay composición), `herramientas/remaster/video.py` los pasa por Real-ESRGAN animevideov3 x2 y
`Garuda.exe --ac6_movie_encode=carpeta|salida.mp4` los codifica (Media Foundation). El port pinta
`remaster/videos/<posición>.mp4` en lugar del original (`ac6_movie_hd`). La textura HD debe ser RGBA: con BGRA las
capturas y el grabador salían con rojo y azul cambiados.

**Why:** el usuario pidió remasterizar la apertura y que todo salga de la ISO en la primera compilación.
**How to apply:** para otro video, añadir su posición a `VIDEOS` (video.py) y `VIDEOS_HD` (generar.py). Ver [[traspaso]].
