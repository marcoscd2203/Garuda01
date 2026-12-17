---
name: ac6-mandos-acelerador
description: En AC6 el acelerador es RB y el freno LB (los gatillos LT/RT son el timón); guiones de prueba que usan RT no aceleran
metadata:
  node_type: memory
  type: reference
  originSessionId: 72d19f9c-4b6f-4980-967c-8b15024f6be9
  modified: 2026-12-15T15:36:19.810Z
---

En Ace Combat 6 (mando de Xbox 360, disposición por defecto): RB acelera, LB frena, LB+RB a la vez = giro de alta G
/ piloto automático; LT y RT son el timón. Un guion de prueba con `RT=100` NO acelera (el avión se queda parado en
una pista). Descubierto el 15/12/2026 con el piloto de prueba `ac6_autotest_low_pass`.

Relacionado: [[pruebas-hidden-autopiloto]], [[pruebas-saltar-intro]].
