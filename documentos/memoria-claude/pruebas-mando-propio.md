---
name: pruebas-mando-propio
description: "las pruebas automáticas usan solo el mando virtual del guion, nunca el mando físico del usuario"
metadata:
  node_type: memory
  type: feedback
  originSessionId: 4239d297-3d76-4bbf-9843-b9b9ed559cbb
  modified: 2026-12-01T07:58:15.508Z
---

En las pruebas del juego hay que usar el mando propio (virtual, `ac6_pad_script`), no el mando físico del usuario.

**Why:** el usuario lo pidió el 01/12/2026; antes el guion sumaba sus botones al estado del mando real, así que lo que el usuario tocara en su mando se colaba en las pruebas.

**How to apply:** desde el 01/12/2026, con guion activo el juego descarta el mando físico, el teclado, el menú F4 por LS+RS y los jugadores 2-4. Si se tocan `ac6_autotest.cpp` o `ac6_kbm_input.cpp`, mantenerlo así. Ver [[pruebas-minimas]].
