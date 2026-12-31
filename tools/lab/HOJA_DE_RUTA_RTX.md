# Cemu RTX · Hoja de ruta de calidad de imagen

Propuestas para Windows x64 y Vulkan basadas en la revisión de `23ba240`. El HDR de salida se comparte entre juegos. El trabajo de DLAA, DLSS y Frame Generation (FG) se centra en Breath of the Wild. El avance de T1 y del diagnóstico HDR de T2 se recoge debajo de esas tareas. La percepción de tonos medios oscuros es el punto de partida para una comparación, y los posibles artefactos temporales son hipótesis por verificar.

## Cómo empezar con Codex en el PC

Abrir la raíz del repositorio en esta rama. Para conservar el plan como referencia se puede crear una rama por experimento con `git switch -c experimento/hdr-medios`. Copiar este encargo y cambiar el identificador para las tareas siguientes.

> Lee AGENTS.md, BUILD.md y tools/lab/HOJA_DE_RUTA_RTX.md. Trabaja solo en T1 para calibrar los tonos medios en HDR. Revisa primero el código actual y los cambios locales. Implementa el cambio mínimo reversible y añade pruebas. Mantén los valores anteriores al cargar una configuración existente. Compila y ejecuta las pruebas disponibles en este PC. Resume archivos modificados, resultados, pasos para comparar A/B y cualquier validación pendiente en hardware. No marques una prueba visual como superada sin comprobarla.

Consultar la [guía de compilación](../../BUILD.md), la [investigación de renderizado](INVESTIGACION.md) y las [mediciones de FG](FRAME_GENERATION.md). Para cambios de interfaz seguir [AGENTS.md](../../AGENTS.md), incluidos los catálogos y la comprobación en dos idiomas.

## Orden de prioridad

1. **T1 · HDR 2.0 y calibración de tonos medios.** Empezar aquí.
2. **T2 · Diagnóstico visual HDR.** Verificar la curva con el mapa de luminancia y el histograma.
3. **T10 · Sombras proyectadas.** Empezar por T10.1 para identificar el origen del parpadeo sobre la hierba.
4. **T4 · Estabilidad temporal de DLAA y DLSS.**
5. **Resto de mejoras.** Continuar con T3, T5, T6 y T7. T8 y T9 son investigaciones independientes.

## T1 · Ajustar tonos medios sin mover los extremos

- [x] Revisar [RendererOuputShader.cpp](../../src/Cafe/HW/Latte/Renderer/RendererOuputShader.cpp), su cabecera, `src/config/CemuConfig.{h,cpp}` y `src/gui/wxgui/GeneralSettings2.cpp`. Verificar la disposición de los uniformes en CPU y shader.
- [x] Añadir un ajuste en EV con valor neutro de 0. Evaluar una curva monótona que concentre el cambio alrededor del gris del 18 %, se atenúe hacia negro y blanco y mantenga el matiz. Aplicarla en luz lineal antes de codificar scRGB o HDR10. Probar también colores saturados.
- [ ] Comparar por separado el efecto del blanco de referencia y del ajuste de medios. Conservar contraste y vibrance al 100 %. Probar 160 y 203 nits, cada uno con 0 y +0,25 EV. Fijar el pico según la pantalla. Son valores experimentales.

Con contraste y vibrance neutros, para un gris de luminancia lineal normalizada Y tras decodificar sRGB, la salida actual en nits es `paper × Y + (peak − paper) × Y⁴`. Estos valores calculados permiten comprobar la ruta original con los ajustes históricos de 160 y 600 nits y los nuevos valores predeterminados de 203 y 1000 nits.

| Y | 0 | 0,02 | 0,18 | 0,50 | 0,75 | 0,90 | 1 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 160 / 600 | 0 | 3,20 | 29,26 | 107,50 | 259,22 | 432,68 | 600 |
| 203 / 1000 | 0 | 4,06 | 37,38 | 151,31 | 404,43 | 705,61 | 1000 |

**Criterio de cierre** — Con 0 EV se reproduce la referencia dentro de la precisión del formato. Con el ajuste positivo se distingue mejor el interior de un santuario sin levantar el negro ni recortar las nubes. Comprobar una rampa completa, el caso `paper = peak`, la persistencia al reiniciar y la salida SDR sin cambios. Si quedan problemas en sombras o luces, evaluar controles independientes de detalle oscuro y transición suave al pico.

## T2 · Ver lo que recibe la pantalla y lo que recibe DLSS

- [ ] Empezar con un mapa de luminancia en nits antes de PQ o de la escala scRGB. Añadir histograma, porcentaje de píxeles en el pico y comparación A/B. Comprobar la escala con la tabla de T1. Distinguir la señal enviada de la luminancia física del panel.
- [x] Añadir vistas de profundidad, vectores con escala en píxeles, desoclusiones, confianza y máscara del HUD conforme existan esos datos. Revisar `BotwProbe.h`, `BotwMotion.h` y `BotwHud.h` en el [renderer Vulkan](../../src/Cafe/HW/Latte/Renderer/Vulkan/).
- [x] Mantener las vistas fuera del historial temporal y de las entradas de FG. Con diagnóstico desactivado comprobar que no se añadan lecturas GPU→CPU ni pases de análisis.

### Estado del panel HDR y pruebas en el PC

**Opciones → Ajustes de HDR** se aplica a todos los juegos con Vulkan en Windows. Activar o desactivar HDR requiere volver a iniciar el juego. Con salida HDR activa se pueden previsualizar los cinco ajustes durante la partida. Para comparar, guardar una referencia, volver a abrir el panel, cambiar un valor y alternar **Ver los ajustes guardados (A/B)**. Al desmarcar la casilla se recupera la edición en curso. **Cancelar** conserva la referencia.

- La exposición de tonos medios va de −1 a +1 EV en pasos de 0,01. A 0 EV se mantiene la curva anterior. La ganancia se aplica por igual a los tres canales y se limita según el canal más alto.
- [La prueba de curva](../../tests/rtx/hdr.py) ejecuta la función escalar del shader en CPU. Desde la raíz del repositorio, usar `python tests/rtx/hdr.py` con un compilador C++20 disponible. En Windows, usar el terminal de desarrollador de Visual Studio. Se verificaron la tabla de T1, rampas de 4097 muestras para todos los pasos de EV, colores saturados y el caso de blanco igual al pico.
- Con pico de 600 nits, contraste y vibrancia al 100 %, el gris del 18 % calculado pasó de 29,262 a 34,798 nits con blanco de 160 y de 36,957 a 43,949 nits con blanco de 203 al pasar de 0 a +0,25 EV.
- Se verificaron el reinicio y la persistencia en inglés y español y el panel en alemán con SDR. En una RTX 4080 se comprobó la señal scRGB y HDR10 PQ en la pantalla de aviso de actualización de BOTW EU v0. El mapa muestrea hasta 320 × 180 puntos. El histograma de 64 intervalos y el porcentaje al pico cuentan los píxeles de la imagen del juego antes de codificar la salida. La altura de las barras es logarítmica. Los diagnósticos solo aparecen en el diálogo.
- Quedan por comparar el santuario y la salida al exterior con la actualización del juego, comprobar FG interpolando fotogramas y medir el coste en GPU. Las [vistas de entradas de DLSS](DLSS_TEMPORAL.md) se generan fuera del emulador a partir de capturas opcionales.

## T10 · Sombras proyectadas

**Objetivo** — Reducir los bordes cuadriculados y el parpadeo de las sombras sobre la hierba en BOTW con Vulkan. Controlar la mejora desde un panel propio en el menú RTX. Debe funcionar con la carpeta de paquetes gráficos vacía, sin descargar recursos, sin activar packs y sin exigir DLAA, DLSS ni FG para el filtrado espacial. Con la mejora apagada, conservar el comportamiento actual del emulador y los ajustes del usuario.

### Qué sabemos del filtrado actual

El paquete Graphics de BOTW aporta referencias de código para la implementación interna. Se revisó la versión `496df203` de estos archivos.

- [Reglas de sombras y distancia](https://github.com/cemu-project/cemu_graphic_packs/blob/496df20311147cfd22523445eea71961115602ab/src/BreathOfTheWild/Graphics/rules.txt#L540). La escala va del 50 % al 400 % y el último nivel está marcado como inestable. Hay varios tamaños de textura y ajustes distintos para los rangos cercano y lejano.
- Los shaders [88133ee405eaae28](https://github.com/cemu-project/cemu_graphic_packs/blob/496df20311147cfd22523445eea71961115602ab/src/BreathOfTheWild/Graphics/88133ee405eaae28_000003c000009269_ps.txt) y [ffe0e8c84f6e8da9](https://github.com/cemu-project/cemu_graphic_packs/blob/496df20311147cfd22523445eea71961115602ab/src/BreathOfTheWild/Graphics/ffe0e8c84f6e8da9_000003c000009269_ps.txt) comparten el hash auxiliar `000003c000009269`. Ambos consultan `textureUnitPS8` como `sampler2DArrayShadow` y ajustan los desplazamientos del filtro 2×2 mediante `$shadowRes`.

Al duplicar la escala, esos desplazamientos se reducen a la mitad en coordenadas normalizadas. Así se conserva aproximadamente el radio en texeles. Conviene probar si mantener una cobertura más amplia suaviza los escalones sin borrar las sombras finas. Falta confirmar que estos shaders intervengan en la hierba de la escena afectada. Antes de incorporar código de referencia, comprobar su licencia y conservar la procedencia y los avisos aplicables.

### T10.1 · Aislar la causa en el PC

- [ ] Capturar la misma sombra de un árbol sobre hierba y terreno liso. Grabar cámara quieta, giro lento y parada. Fijar hora, clima y resolución. Comparar primero sin packs ni reconstrucción temporal y después con DLAA, verificando la resolución interna efectiva.
- [ ] Usar `BotwProbe.h` y una captura Vulkan para identificar el pase que proyecta la sombra, los hashes activos, capa del mapa, dimensiones y comparaciones de profundidad. Comprobar si los escalones aparecen en el mapa, en la superficie sombreada o tras DLAA.
- [ ] Si el patrón se desplaza al mover la cámara, revisar la proyección y los cambios de cascada. Si aparece solo en vegetación animada, revisar cobertura alfa, viento y movimiento. Si depende de DLAA, revisar jitter y reproyección antes de aumentar las muestras.
- [ ] Registrar en la ficha de validación una secuencia reproducible, el pase responsable y el coste inicial con `BotwBench.h`. Conservar la separación entre lo observado y las hipótesis.

### T10.2 · Panel de sombras y primer filtro interno

- [ ] Añadir una entrada propia bajo RTX en [MainWindow.cpp](../../src/gui/wxgui/MainWindow.cpp). Seguir las convenciones de `BotwRtxDialog.h` y guardar los ajustes de sombras por separado del estado de Streamline. Aplicarlos al iniciar el juego para simplificar el manejo de cachés.
- [ ] Empezar con tres controles. Un interruptor desactivado por defecto, un selector de filtro (referencia 2×2 o PCF 3×3) y un radio de suavidad independiente de la resolución. Probar 0,5×, 1× y 1,5× respecto a la cobertura de referencia. Mostrar opciones avanzadas solo cuando funcionen.
- [ ] Revisar la selección de shader en [LatteShader.cpp](../../src/Cafe/HW/Latte/Core/LatteShader.cpp), junto a `GraphicPack2::FindCustomShaderSource`. Integrar en el emulador la lógica de muestreo validada en T10.1. Limitarla a BOTW, Vulkan y variantes identificadas. Conservar capa, referencia de profundidad y sesgo. Calcular el paso a partir del tamaño real del mapa, sin leer variables de un pack.
- [ ] Si Graphics ya está activo, resolver el filtrado una sola vez. Conservar resolución de pantalla, antialiasing y demás ajustes ajenos a las sombras. Ante un reemplazo desconocido, mantenerlo intacto e indicar el conflicto en el diagnóstico. Evitar que la caché reutilice la variante equivocada al cambiar de modo.

### T10.3 · Mejorar calidad y coste según las capturas

- [ ] Comparar PCF 3×3 con 5×5 y un patrón Poisson estable. Evitar rotaciones aleatorias por fotograma mientras no exista acumulación temporal. Medir coste y pérdida de detalle en ramas y pies de Link.
- [ ] Si falta resolución, estudiar [LatteTexture.cpp](../../src/Cafe/HW/Latte/Core/LatteTexture.cpp) y `LatteThread.cpp`. Probar escala interna 1× y 2× sobre los mapas confirmados. Evitar seleccionar texturas solo por dimensiones o multiplicar dos veces una escala externa. Evaluar distancia por separado.
- [ ] Si el mapa se desplaza a saltos, probar alinear la proyección de luz a texeles completos por cascada, manteniendo coherentes generación y lectura del mapa. Verificar cruces de cascada y movimiento del sol.
- [ ] Para penumbra variable (PCSS), comprobar primero que se pueda leer profundidad sin comparar. El sampler observado devuelve resultados de comparación. Buscar oclusores requiere sus profundidades. Medir el beneficio antes de introducir otra vista o pase.

### T10.4 · Estabilización temporal con RTX Lab

- [ ] Localizar un factor de sombra separable antes de componer la iluminación. Revisar en `BotwMotion.h` cuándo se generan los vectores para DLSS. Si llegan tarde, evaluar reproyección de cámara con `BotwPose.h` y profundidad en el pase de sombras. Evitar reutilizar vectores de otro instante o aplicar jitter dos veces.
- [ ] Aprovechar las comprobaciones de `BotwFlow.glsl.h` para rechazar historial fuera de pantalla y en desoclusiones. Limitar la acumulación cuando cambie la iluminación incluso sobre terreno inmóvil. Reiniciar al cargar, teletransportarse o cambiar de resolución. Si faltan datos fiables, conservar el filtro espacial.
- [ ] Comparar con y sin historial antes de DLAA y en la salida final. Buscar estelas al moverse la sombra de Link, pérdida de detalle en la hierba y doble suavizado. Reservar sombras de contacto y trazado de rayos para T9.

### Criterios de cierre

Validar en BOTW EU v208 y US cuando estén disponibles. Repetir con caché fría y caliente. Usar la ficha inferior y registrar también escala efectiva, filtro, radio y coste GPU del pase en ms.

| Prueba | Resultado esperado |
|---|---|
| Carpeta de packs vacía, RTX temporal apagado | El panel permite activar el filtro espacial y verificar qué variante se ejecuta |
| Packs instalados pero desactivados | Mismo resultado que con la carpeta vacía |
| Graphics activo con otra escala de sombras | Una sola escala efectiva y un solo filtro, sin cambiar el resto de ajustes |
| Panel apagado, otro juego o variante desconocida | Se conserva la ruta anterior y no se asigna historial de sombras |
| Giro, parada y movimiento de Link con DLAA y sin él | Menos parpadeo en secuencias equivalentes, sin halos, estelas ni sombras despegadas |

## T4 · Estabilidad temporal de DLAA y DLSS

Primera iteración y mediciones en [DLSS temporal](DLSS_TEMPORAL.md). Se ha ensayado la recuperación de vectores en giros lentos. Falta comparar visualmente secuencias equivalentes y cubrir los demás efectos.

- [ ] Reproducir primero un defecto en una secuencia corta. Usar [BotwFlow.glsl.h](../../src/Cafe/HW/Latte/Renderer/Vulkan/BotwFlow.glsl.h) y revisar `check_foliage.py`, `flow.py` y `motion.py` en esta carpeta.
- [ ] Visualizar la corrección por bloques de 4×4 y la validación por píxel. Medir confianza con diferencias de profundidad y luminancia, calidad de coincidencia y coherencia vecinal. Probar refinamiento solo donde la confianza sea baja.
- [ ] Revisar desoclusiones al cruzar un árbol, contornos de Link, vegetación, agua, lluvia y partículas. Verificar la cancelación del jitter y los reinicios de historial al cambiar de escena. Confirmar el soporte de cualquier máscara opcional en el SDK de Streamline integrado antes de depender de ella.

**Criterio de cierre** — Comparar varios fotogramas consecutivos de la misma maniobra en DLAA y DLSS Calidad. Documentar si disminuyen las estelas sin aumentar el parpadeo con cámara quieta. Adjuntar el coste en ms por fotograma.

## T3 · Cubrir las variantes reales de los shaders

- [x] Comparar [flow.cpp](../../tests/rtx/flow.cpp) con la construcción del shader en `BotwMotion.h`. La prueba cubre la cuadrícula y las 17 variantes de la ruta base y de Streamline.
- [x] Compilar la ruta base y las combinaciones que utiliza el renderer con `RTX`, `PIXELS`, `PACKED` y `FG_EDGE_DEPTH`. Informar de las definiciones activas si falla una variante.
- [x] Comprobar generación de SPIR-V y ejecutar las pruebas existentes de `tests/rtx`. Registrar por separado las pruebas de ejecución en GPU.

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

### T8 · Resultado de la investigación en Vulkan

**Viable para recuperar contraste en las llamas.** En BOTW EU v208, Meseta de los albores, con Clarity desactivado, DLAA, FG 2× y salida HDR10 PQ, la pasada de píxel `37040a485a29d54e` recibe dos imágenes `B10G11R11_UFLOAT_PACK32`. T1 contiene la escena de 5120 × 1440 y T0 una contribución de 1280 × 360. En el shader del paquete Enhancements, la rama original suma ambas, calcula luminancia con pesos aproximados 0,299/0,587/0,114, combina curvas exponenciales por luminancia y por canal, limita a [0,1] y ajusta la saturación. La salida C0 es `A2B10G10R10_UNORM_PACK32`. Son intensidades relativas. Falta determinar exposición, primarias y transferencia exactas.

La traza anterior `probe.tsv`, fotograma 6000, enlaza el dibujo 6598 con FXAA 6600 mediante f462d000. El laboratorio reconstruye en ese límite y compone la interfaz después. La limitación en `RendererOuputShader.cpp` ocurre demasiado tarde para distinguir estos píxeles. La sonda nueva lee T0, T1 y C0 del mismo dibujo antes de reutilizar las texturas.

| Captura | Medición sobre píxeles del juego |
|---|---|
| Hoguera junto al anciano, 14785 | Rectángulo [3070,3200) × [825,1030). De 26 650 muestras, 17 496 tienen algún canal de T1 mayor que uno y 17 063 llegan al límite de C0. Rojo máximo 184. En (3124,1006) y (3160,948), T1 rojo 6,9375 y 47 producen idéntico C0 RGB (1023,429,0). |
| Misma hoguera, 15270 | En el mismo recorte, T1 rojo 9 y 68 producen C0 (1023,469,0). La animación cambia la cobertura. |
| Sol entre nubes, 6708 | Rectángulo [1500,1920) × [780,1140). Las 151 200 muestras superan uno en T1. Ninguna llega a 1023 en C0. En (1694,965), T1 (4,1875,3,84375,2,6875) termina en (1020,1015,975). Hay compresión y queda poco margen en pantalla. Falta aislar el disco en cielo despejado. |
| Volcán, 4557 | En x=1532, y=543 a 545, el rojo de T1 vale 13, 18 y 15,375. El rojo de C0 vale 1023 en los tres. |

**Comparación fuera del emulador.** Para aislar la pérdida, `botw_tone.py` supone C0 lineal con contraste y vibrancia neutros, EV 0, blanco 203 y pico 1000. Omite AA, HUD y cualquier transformación posterior. En la primera pareja, T1 de la hoja de ruta estima 159 nits para ambos. Usar el máximo de la textura T1 como guía del brillo, conservando las proporciones RGB de C0, da 278,1 y 452 nits. La curva de prueba alcanza la mitad de su incremento con ocho unidades por encima de uno. Es una elección experimental. Las cifras son simulaciones, no mediciones del panel ni una calibración del juego. El método también podría realzar vegetación y reflejos. La simulación no incluye los filtros de selección de la versión en GPU.

#### T8 · Recuperación experimental en GPU

Activada por defecto en Opciones → Ajustes de HDR → BOTW: Recuperar detalle en luces intensas (experimental). La clave `HdrBotwHighlights` se guarda con los demás ajustes. Para comparar en una escena fija, desmarcar la casilla y alternar la vista de ajustes guardados A/B. Cancelar recupera la configuración guardada.

La implementación conserva la paleta de BOTW y usa la textura T1 anterior a su curva como guía. `BotwHighlights.h` la copia en GPU al terminar el dibujo de mapeo. La referencia sin HUD se toma al finalizar FXAA o la reconstrucción. Se reutiliza la referencia de Streamline cuando está disponible. La comparación con el color final atenúa el efecto en los píxeles que cambian al dibujar el HUD. Los dos pases de presentación, con y sin HUD, usan la misma guía. DLSS sigue recibiendo color mapeado con `colorBuffersHDR=sl::eFalse`. El shader de salida calcula una sola ganancia por píxel, limitada por el pico. Selecciona tonos cálidos y luces cercanas al blanco, y reserva el margen restante para las más intensas. No reemplaza por completo el mapeo del juego. Sin una pareja de imágenes válida del fotograma se conserva la ruta anterior. La sonda opcional de CPU no es necesaria.

Prueba en BOTW EU v208 con HDR10 PQ, 1000/203 nits, 0 EV, contraste 115 %, vibrancia 125 %, FG 2× y salida 5120 × 1440. Con diagnósticos de Lab y el histograma abiertos, `HDR recovery` registra los píxeles que ganan al menos un nit y el incremento máximo de luminancia de la señal frente a la ganancia anterior en el mismo fotograma. Los valores son máximos de toda la imagen, no el brillo medio del objeto ni mediciones físicas.

| Vista | Reconstrucción | Muestras activas | Mediana del incremento máximo | Rango | Muestras desactivadas |
|---|---|---:|---:|---:|---:|
| Cielo hacia el sol | DLAA | 23 | 163 nits | 145–176 nits | 14 de 14 a cero |
| Hoguera del anciano | DLSS Calidad 3328 × 936 | 32 | 340,5 nits | 289–367 nits | 17 de 17 a cero |

Comprobados el panel en inglés y español, el cambio en vivo y la comparación A/B. Quedan por verificar scRGB, FXAA sin Streamline, estabilidad de luces pequeñas en movimiento, transparencias del HUD, escenas nocturnas y el disco solar despejado. La guía no tiene historial temporal propio y puede realzar reflejos o superficies brillantes.

#### Reproducir la sonda

Desde la raíz que contiene `source`, iniciar Cemu con `$env:CEMU_BOTW_TONE_PROBE='1'` en PowerShell y abrir BOTW. En la escena de interés crear un archivo vacío `source/bin/portable/tone.on`. La sonda consume el marcador y escribe `tone.bin` en la misma carpeta al completar la transferencia. Mover la captura antes de repetir porque la siguiente sustituye el archivo. Cada captura de esta prueba ocupa unos 61 MB y puede causar una pausa. Cerrar la sesión de PowerShell para desactivar la variable. Sin la variable no se consultan archivos ni se leen imágenes.

```powershell
python source/tools/lab/botw_tone.py t8-fire3.bin --rect 3070 825 3200 1030 --step 1
python source/tools/lab/botw_tone.py t8-sun4.bin --rect 1500 780 1920 1140 --step 1
python source/tests/rtx/botw_tone_test.py
```

Cabecera de diez enteros de 32 bits little-endian con fotograma y tres ternas de ancho, alto y formato Vulkan. Siguen T0, T1 y C0 compactos. T0 se consulta por vecino próximo para referencia. El filtrado del juego puede cambiar esa contribución.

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
