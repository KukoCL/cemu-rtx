# Cemu RTX · Hoja de ruta de calidad de imagen

Propuestas para Windows x64 y Vulkan basadas en la revisión de `23ba240`. El HDR de salida se comparte entre juegos. El trabajo de DLAA, DLSS y Frame Generation (FG) se centra en Breath of the Wild. Las tareas están pendientes. La percepción de tonos medios oscuros es el punto de partida para una comparación, y los posibles artefactos temporales son hipótesis por verificar.

## Cómo empezar con Codex en el PC

Abrir la raíz del repositorio en esta rama. Para conservar el plan como referencia se puede crear una rama por experimento con `git switch -c experimento/hdr-medios`. Copiar este encargo y cambiar el identificador para las tareas siguientes.

> Lee AGENTS.md, BUILD.md y tools/lab/HOJA_DE_RUTA_RTX.md. Trabaja solo en T1. Revisa primero el código actual y los cambios locales. Implementa el cambio mínimo reversible y añade pruebas. Mantén los valores anteriores al cargar una configuración existente. Compila y ejecuta las pruebas disponibles en este PC. Resume archivos modificados, resultados, pasos para comparar A/B y cualquier validación pendiente en hardware. No marques una prueba visual como superada sin comprobarla.

Consultar la [guía de compilación](../../BUILD.md), la [investigación de renderizado](INVESTIGACION.md) y las [mediciones de FG](FRAME_GENERATION.md). Para cambios de interfaz seguir [AGENTS.md](../../AGENTS.md), incluidos los catálogos y la comprobación en dos idiomas.

**Orden sugerido** — T1 y T2 para calibrar HDR. T3 y T4 para mejorar la imagen en movimiento. T5 y T6 para interfaz y rendimiento. T7 es opcional. T8 y T9 son investigaciones independientes que pueden concluir sin cambios de producción.

## T1 · Ajustar tonos medios sin mover los extremos

- [ ] Revisar [RendererOuputShader.cpp](../../src/Cafe/HW/Latte/Renderer/RendererOuputShader.cpp), su cabecera, `src/config/CemuConfig.{h,cpp}` y `src/gui/wxgui/GeneralSettings2.cpp`. Verificar la disposición de los uniformes en CPU y shader.
- [ ] Añadir un ajuste en EV con valor neutro de 0. Evaluar una curva monótona que concentre el cambio alrededor del gris del 18 %, se atenúe hacia negro y blanco y mantenga el matiz. Aplicarla en luz lineal antes de codificar scRGB o HDR10. Probar también colores saturados.
- [ ] Comparar por separado el efecto del blanco de referencia y del ajuste de medios. Conservar contraste y vibrance al 100 %. Probar 160 y 203 nits, cada uno con 0 y +0,25 EV. Fijar el pico según la pantalla. Son valores experimentales.

Con contraste y vibrance neutros, para un gris de luminancia lineal normalizada Y tras decodificar sRGB, la salida actual en nits es `paper × Y + (peak − paper) × Y⁴`. Estos valores calculados permiten comprobar la ruta original con los ajustes predeterminados de 160 y 600 nits.

| Y | 0 | 0,02 | 0,18 | 0,50 | 0,75 | 0,90 | 1 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Nits | 0 | 3,20 | 29,26 | 107,50 | 259,22 | 432,68 | 600 |

**Criterio de cierre** — Con 0 EV se reproduce la referencia dentro de la precisión del formato. Con el ajuste positivo se distingue mejor el interior de un santuario sin levantar el negro ni recortar las nubes. Comprobar una rampa completa, el caso `paper = peak`, la persistencia al reiniciar y la salida SDR sin cambios. Si quedan problemas en sombras o luces, evaluar controles independientes de detalle oscuro y transición suave al pico.

## T2 · Ver lo que recibe la pantalla y lo que recibe DLSS

- [ ] Empezar con un mapa de luminancia en nits antes de PQ o de la escala scRGB. Añadir histograma, porcentaje de píxeles en el pico y comparación A/B. Comprobar la escala con la tabla de T1. Distinguir la señal enviada de la luminancia física del panel.
- [ ] Añadir vistas de profundidad, vectores con escala en píxeles, desoclusiones, confianza y máscara del HUD conforme existan esos datos. Revisar `BotwProbe.h`, `BotwMotion.h` y `BotwHud.h` en el [renderer Vulkan](../../src/Cafe/HW/Latte/Renderer/Vulkan/).
- [ ] Mantener las vistas fuera del historial temporal y de las entradas de FG. Con diagnóstico desactivado comprobar que no se añadan lecturas GPU→CPU ni pases de análisis.

## T3 · Cubrir las variantes reales de los shaders

- [ ] Comparar [flow.cpp](../../tests/rtx/flow.cpp) con la construcción del shader en `BotwMotion.h`. La prueba de referencia solo alterna `RTX`.
- [ ] Compilar la ruta base y las combinaciones que utiliza el renderer con `RTX`, `PIXELS`, `PACKED` y `FG_EDGE_DEPTH`. Informar de las definiciones activas si falla una variante.
- [ ] Comprobar generación de SPIR-V y ejecutar las pruebas existentes de `tests/rtx`. Registrar por separado las pruebas de ejecución en GPU.

## T4 · Estabilidad temporal de DLAA y DLSS

- [ ] Reproducir primero un defecto en una secuencia corta. Usar [BotwFlow.glsl.h](../../src/Cafe/HW/Latte/Renderer/Vulkan/BotwFlow.glsl.h) y revisar `check_foliage.py`, `flow.py` y `motion.py` en esta carpeta.
- [ ] Visualizar la corrección por bloques de 4×4 y la validación por píxel. Medir confianza con diferencias de profundidad y luminancia, calidad de coincidencia y coherencia vecinal. Probar refinamiento solo donde la confianza sea baja.
- [ ] Revisar desoclusiones al cruzar un árbol, contornos de Link, vegetación, agua, lluvia y partículas. Verificar la cancelación del jitter y los reinicios de historial al cambiar de escena. Confirmar el soporte de cualquier máscara opcional en el SDK de Streamline integrado antes de depender de ella.

**Criterio de cierre** — Comparar varios fotogramas consecutivos de la misma maniobra en DLAA y DLSS Calidad. Documentar si disminuyen las estelas sin aumentar el parpadeo con cámara quieta. Adjuntar el coste en ms por fotograma.

## T5 · Brillo independiente de la interfaz

- [ ] Rastrear en `BotwHud.h`, `BotwStreamline.h` y `VulkanRenderer.cpp` qué elementos se pueden separar realmente. Comprobar texto, iconos, menús y transparencias. Investigar subtítulos por separado solo si se pueden identificar.
- [ ] Probar 150 nits para blancos del HUD como opción. Mantener la escena sin cambios y el mismo tratamiento de color, encuadre y barras en la imagen presentada y la entrada sin HUD de DLSS-G.
- [ ] Verificar de noche y de día con FG apagado y 2×. Buscar bordes oscuros, doble interfaz y cambios de brillo al abrir el mapa. Conservar la composición original si falla la separación.

## T6 · Coste de Frame Generation y respuesta al mando

En la [prueba histórica](FRAME_GENERATION.md) con RTX 4080 a 5120 × 1440, DLSS Calidad con Reflex dio 125,8 FPS base. Con FG 2× se midieron 87,2 base y 174,4 presentados. En dinámico con MFG Unlocker se midieron 75,7 y 226,9. Las sesiones cortas y el cambio de configuración limitan la comparación. Estos datos no miden latencia de entrada.

- [ ] Revisar `BotwBench.h`, `BotwPresentation.h` y `BotwFramePolicy.h`. Separar tiempos GPU de movimiento, copias, escena sin HUD y composición de las esperas de CPU y presentación. Evitar sumar trabajo solapado.
- [ ] Repetir con Reflex constante y FG apagado o 2×. Registrar mediana, P95 y P99 de los tiempos de fotograma base, FPS presentados y latencia si se dispone de una medición válida. Identificar por separado cualquier prueba con el desbloqueador.
- [ ] Si los datos lo justifican, ensayar una política opcional que reduzca el multiplicador ante caídas sostenidas de FPS base. Añadir histéresis y probar con [policy.cpp](../../tests/rtx/policy.cpp) que un pico aislado no provoca oscilaciones.

**Criterio de cierre** — Mostrar el cambio en tiempos base y fluidez con la misma carga. Verificar pausa, menús y regreso de ventana a pantalla completa con F11.

## T7 · Nitidez opcional

- [ ] Evaluar un filtro adaptativo como RCAS después de la reconstrucción y antes del HUD. Verificar espacio de color, licencia y coste. Comparar desactivado, natural y personalizado.
- [ ] Mantener desactivado por defecto. Descartar ajustes que introduzcan halos en ramas contra el cielo, ruido en la hierba o contornos en texto.

## T8 · Investigar HDR antes del mapeo tonal original

- [ ] Seguir en una captura Vulkan la cadena de color de BOTW hasta el límite a [0, 1] del shader de salida. Localizar candidatos anteriores al mapeo tonal del juego y documentar formato, escala, exposición, espacio de color y composición.
- [ ] Comprobar si sol, fuego, nubes y reflejos conservan diferencias que se pierden después. Un formato flotante por sí solo no demuestra que exista información recuperable.
- [ ] Si hay señal útil, comparar una ruta experimental con T1 y revisar el contrato de color de Streamline. Evitar aplicar dos veces la curva del juego. Si se perdió la información, documentar el punto de pérdida y evaluar expansión inversa de SDR conservando la paleta original.

## T9 · Iluminación a largo plazo

- [ ] Validar profundidad lineal y normales en movimiento. Priorizar una prueba de GTAO o sombras de contacto con intensidad moderada. Revisar si el juego ya aporta oclusión para evitar oscurecer dos veces la escena.
- [ ] Estudiar por separado reflejos en espacio de pantalla, iluminación indirecta y niebla volumétrica. Registrar fallos en bordes, geometría oculta, estabilidad temporal y coste GPU.
- [ ] Para sombras o iluminación global con trazado de rayos, evaluar primero si se pueden recuperar geometría, transformaciones y materiales, y cuánto cuesta actualizar estructuras de aceleración. Decidir la viabilidad antes de integrar un efecto.

## Registro de validación en el PC

Usar el mismo guardado, hora del juego, clima, recorrido y paquetes gráficos. Calentar la caché antes de medir. Alternar referencia y cambio con una sola variable distinta. Para rendimiento, intentar tres pasadas de 60 segundos por variante. Para HDR, conservar capturas con formato y transferencia identificados. Una captura convertida a SDR no permite verificar el pico HDR.

| Escena | Qué observar |
|---|---|
| Santuario oscuro y salida al exterior | Negros, grises, transición de exposición y blancos |
| Meseta con giro lateral y parada | Estelas en hierba y siluetas, detalle lejano y tiempos base |
| Agua, lluvia o fuego de noche | Transparencias, reflejos, saturación y luces |
| Mapa, subtítulos y F11 | Brillo del HUD, reinicio temporal y recuperación de FG |

Copiar esta ficha por experimento. Mantener las capturas y rutas personales fuera del repositorio.

```text
Tarea y objetivo:
Commit de referencia / commit candidato:
GPU, controlador, Windows, pantalla, Hz, VRR:
Juego, región, actualización, paquetes y escena:
Resolución interna / salida, DLAA o DLSS, preset solicitado y efectivo:
Reflex, FG, límite de FPS, VSync:
SDR / scRGB / HDR10, blanco, pico, EV:
Variable A / B:
Pruebas ejecutadas y resultado:
Tiempo base mediano / P95 / P99 (ms), FPS presentados:
Observación visual y regresiones:
Pendiente de verificar:
Decisión y motivo:
```
