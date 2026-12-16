# Estudio del F-15 S/MTD de Ace Combat 7 (16/12/2026)

Pedido del usuario: estudiar el S/MTD de su AC7 instalado y cómo funcionan sus toberas. **Solo referencia: no se copia
ningún archivo de AC7 ni de sus mods.** Los paquetes del juego (`Game/Content/Paks/*.pak`) están cifrados; se leyeron
solo los nombres dentro de los mods del usuario que tocan el avión (`~mods/F-15E/F-15 SMTD with 4MSL_P.pak`, con el
esqueleto `f15m_Skeleton`, y `~mods/Skies Rebalanced/skiesrebalanced_planestatschange_F-15SMTD_P.pak`, con
`PlayerPlaneConfig_f15m`). En AC7 el avión se llama `f15m`.

## Qué dice el esqueleto

| Huesos y animaciones de AC7 | Qué indica | En nuestro S/MTD |
|---|---|---|
| `L_Nozzle_01..09`, `R_Nozzle_01..09` | cada tobera con sus 9 piezas, por lado | flaps de arriba y abajo por lado, cada uno en su canal (7/8 izquierda, 11/12 derecha), desviados como el estabilizador de su lado |
| `L_Canard`, `R_Canard` | un canard por lado | cndn (9) y cndr01 (10), cada uno con su estabilizador |
| animaciones `close`, `afterburn`, `Nozzle` | tobera cerrada al ralentí, abierta con postquemador | cerrada 20° al ralentí, se abre con el acelerador |
| `burner_01..04` | **cuatro puntos de llama, dos por motor, uno al lado del otro** | dos (uno por motor): llama redonda |
| `pitchup_body_01/02`, `pitchup_frtFlap_01/02` | animación de cabeceo del cuerpo y los flaps delanteros | — |
| `sp31..sp34` | puntos de armas especiales | 4 pilones de especiales |

## Qué se toma

- **Llama del postquemador con forma de tobera 2D:** en vez de un punto por motor, dos puntos por motor separados a lo
  ancho de la boca (como `burner_01..04`): dos llamas juntas forman un penacho ancho y plano. Pendiente: ver cuántos
  puntos de llama admite el juego por avión (los del F-15E son puntos del esqueleto) y si se pueden sumar.
- **Ralentí:** AC7 cierra las toberas (`close`); ya lo hacemos. El interior encendido (anillo de brasa al fondo del
  conducto) ya está; falta el calor (distorsión) que pidió el usuario.
- Las estadísticas de `PlayerPlaneConfig_f15m` (mod de terceros) no se usan: las nuestras salen de AC6, el avión real
  y Project Wingman (ver `AJUSTE_SMTD` en `f15mtd.py`).
