---
name: instalador-nombre
description: "AC6 — el setup se crea siempre como «Ace Combat 6 Port Setup.exe» (un solo setup, sin copias con fecha)"
metadata:
  node_type: memory
  type: feedback
  originSessionId: ee1e4dc9-d4ac-45b2-8312-dac8aad4546c
  modified: 2026-12-09T22:21:00.403Z
---

El instalador se crea siempre con `crear-setup.ps1 -Nombre 'Ace Combat 6 Port Setup' -Zip`, sobrescribiendo `E:\AC6\instaladores\Ace Combat 6 Port Setup.exe`. No dejar otros setups (`Garuda01-Setup-<fecha>-sin-datos.exe`) y al rehacer el zip borrar los zips anteriores: en `instaladores\` solo quedan el setup y el zip más reciente.

**Why:** el 09/12/2026 el usuario pidió compilar el setup «únicamente en Ace Combat 6 Port Setup.exe», borrar el otro y actualizar el zip.

**How to apply:** cada vez que se rehaga el instalador o se prepare una release. Ver [[ac6-sin-basura-y-sin-cheats]].
