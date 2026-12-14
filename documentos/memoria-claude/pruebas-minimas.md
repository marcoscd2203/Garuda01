---
name: pruebas-minimas
description: "AC6 — DESDE el 13/12: pruebas con la ventana MINIMIZADA (-Minimizada), sin sonido y pocas en vuelo; antes oculto / -Visible"
metadata:
  node_type: memory
  type: feedback
  originSessionId: f66956c1-9216-4dd9-ad6c-6736f6066780
  modified: 2026-12-12T10:35:57.484Z
---

Las pruebas del juego van **siempre** en plano (segundo plano), **sin mostrar ninguna ventana y sin sonido**: `probar.ps1` sin `-Visible`, `-Minimizada` ni `-FueraDePantalla` (por defecto usa `--hidden` y silencia el audio). Nada de lo que se pruebe debe aparecer en la pantalla del usuario ni oírse. Vale también para el launcher, el setup (`--prueba`), las capturas y cualquier ejecutable de prueba.

Tras un cambio basta con comprobar que abre y llega a la misión 1 con unos 2 minutos de vuelo; si funciona, no se hacen más pruebas ese día.

**Why:** el 29/11/2026 el usuario pidió «ya no hagas más pruebas… si el juego ya funciona, ya estamos bien de pruebas por hoy» tras varias pruebas largas. El 09/12/2026 lo repitió: «siempre las pruebas se deben hacer plano, sin mostrar ventana ni sonido».

**How to apply:** una sola prueba `probar.ps1 -Mision 1 -HastaVuelo 120 -Segundos 300 -Rendimiento` en segundo plano (sin `-Segundos` corta a los 60 s, antes del vuelo, que empieza hacia los 100 s) por tanda de cambios. `-FueraDePantalla` (ventana fuera de la pantalla, la única forma de sacar capturas) solo si el usuario lo pide para esa prueba, y siempre sin sonido; si no, comprobar con registros en vez de imágenes.

Excepción pedida el 12/12/2026 para pulir cinemáticas y rendimiento: «Hacé tus pruebas mostrando ventana para que puedas corroborar bien cómo funciona el juego» (y antes «todas las misiones si querés con la ventana afuera, pero sin sonido»). Y luego: «Cuando yo te diga, vamos a volver a hacer las pruebas sin ventana y sin sonido. Pero ahora usalas para poder pulir todos los detalles… juega la mayor cantidad de misiones posibles». Por tanto, DESDE el 12/12 y HASTA que el usuario diga lo contrario: pruebas con `-Visible` (siempre sin sonido), todas las misiones que hagan falta, para pulir rendimiento de gameplay, menús y cinemáticas. Cuando el usuario lo indique se vuelve a lo de arriba (oculto, sin sonido, mínimas). Para comprobar subtítulos contra voces sin sonido: la grabación de video (`ac6_media_action=video1/video2`, `ac6_media_dir`) guarda el audio aunque esté silenciado; ffmpeg está en imageio_ffmpeg de Python. Ver [[probar-extra-args]] y [[pruebas-hidden-autopiloto]].

**Actualización 13/12/2026 (manda sobre lo anterior):** el usuario pidió «hace las pruebas con la ventana minimizada». Desde entonces, `probar.ps1 -Minimizada` (sin sonido); `vuelo-avion.ps1` ya va minimizado por defecto (`-Visible` solo si se pide). Además pidió «no hagas tantas pruebas en vuelo»: para el Harrier, pruebas cortas de hangar (~150 s).
Minimizada desde el arranque NO hay capturas (el juego no compone sin superficie). Cuando hace falta ver algo (p. ej. texturas o el vidrio del Harrier), una sola prueba con `vuelo-avion.ps1 -FueraDePantalla -Escala 3` (no se muestra nada en la pantalla del usuario) y decírselo; el resto, minimizadas.
