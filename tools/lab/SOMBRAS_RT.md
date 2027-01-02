# Sombras solares en BOTW con trazado de rayos

La opción **RTX → Sombras proyectadas…** está disponible antes de abrir el juego y durante la partida. **Sombras actuales** muestra la ruta en uso. Los ajustes que se guardan se aplican al siguiente inicio de BOTW. Con RT activo en una pasada solar compatible, solo los rayos producen sombras. Al alcanzar la distancia elegida, la superficie queda a plena luz solar. [Pruebas pendientes en PC](#pruebas-pendientes-en-pc).

| Ajuste | Efecto |
| --- | --- |
| Casilla desactivada | Usa los mapas de sombras del juego con los ajustes de los paquetes activos. |
| Casilla activada | Activa las sombras suaves por trazado de rayos y muestra los ajustes de radio solar, calidad y distancia. |
| Radio solar | 0,27°, 0,55° o 1,10°. A mayor radio, mayor anchura de la penumbra. |
| Calidad | 1, 2 o 4 muestras por píxel con filtro espacial y temporal. La referencia fija de 16 muestras evita ambos filtros. |
| Distancia | Bajo (80 unidades), Medio (120), Alto (160), Muy alto (240), Ultra (320), Extremo (480) o Máximo (640). Se mide desde la cámara hasta la superficie que recibe la sombra. |

BOTW sigue dibujando las pasadas de los mapas. Cemu captura de ellas la geometría y las matrices de luz que necesita para trazar los rayos. Los paquetes gráficos pueden modificar qué geometría llega a la captura. El ajuste del panel limita el alcance de las sombras RT incluso si el paquete permite dibujar mapas más lejos.

Si falta Vulkan, el dispositivo no admite Ray Query o el shader de iluminación resulta incompatible, Cemu conserva la ruta original de mapas y lo indica en **Sombras actuales**. En cambio, si la ruta RT ya está activa y falta la máscara de un fotograma, ese fotograma queda sin sombras solares. Esta modificación se limita a la iluminación solar de BOTW. Se conservan la oclusión ambiental, las sombras pintadas en texturas y las demás fuentes de luz.

Los ajustes antiguos de sombras duras o de radio cero en `botw-shadows.txt` pasan a un radio de 0,27°. Se conservan la activación de RT, la calidad y la distancia. En `v3` se ignora el antiguo indicador de sustitución y se escribe cero al guardar. Se mantienen los campos históricos de escala, filtro y distancia para conservar la compatibilidad.

## Cómo se genera la sombra

1. **Cobertura y contacto.** Se capturan los vértices ya transformados por el juego mediante Vulkan Transform Feedback. Se reconstruyen en coordenadas relativas a la cámara. El origen y la distancia mínima del rayo dependen de la pendiente y el tamaño del píxel en el mundo. Para estimar la normal, en cada eje se escoge el vecino más próximo en 3D.
2. **Penumbra.** El disco usa estratos de área uniforme, ángulo áureo y un desplazamiento por píxel y por fotograma en los modos filtrados. La fracción de rayos libres da la visibilidad. Cada candidato alfa pasa por el recorte de su material. Los volcados calculan además una referencia fija de 32 rayos sobre los mismos receptores, geometría y sol.
3. **Estabilidad.** Los vectores de DLSS se generan después de la iluminación. Para las sombras se reproyectan la profundidad y las matrices de cámara consecutivas, corrigiendo el desplazamiento subpíxel de ambos fotogramas. Un filtro 3 × 3 usa profundidad, normal, alcance de la penumbra y proximidad del oclusor. El historial, de hasta ocho muestras temporales, se limita al intervalo local. Los cambios de profundidad, normal, oclusión, cámara, proyección, luz, resolución o continuidad reducen o invalidan el historial.
4. **Alcance.** Los dos niveles cercanos se dividen en mallas rígidas, deformables y con recorte alfa. Por encima de 80 unidades se añaden dos BLAS para el tercer nivel de detalle, con una máscara de instancia independiente. Su contribución entra entre 68 y 80 unidades. La longitud máxima del rayo es el mayor valor entre 100 y la distancia seleccionada.
5. **Reconstrucción.** Cada fotograma reconstruye las BLAS de todos los grupos con geometría y la TLAS. Se conserva la memoria asignada. La actualización selectiva provocó picos de hasta 402 ms en el trazado incluso con recuentos de triángulos estables. En la prueba de reconstrucción completa con el mismo guardado y mapas al 300 % no se repitieron esos picos.
6. **Integración.** Se reconoce la iluminación de BOTW y se exige que coincidan las cinco lecturas de T8. La copia instrumentada del shader GLSL 4.20 del paquete Graphics se compila como 4.30 para el búfer de visibilidad. Una incompatibilidad conserva el shader original. El panel distingue mapas, espera de luz, fallos de preparación, desactivación de la sesión y modo RT efectivo.

### Distancia y visibilidad

En `BotwShadowRay.glsl.h`, la distancia `d` se mide desde la cámara hasta el punto receptor. Con un límite `D`, la máscara guarda un peso de 7 bits que sigue la curva `1 - smoothstep(0.85 * D, D, d)`. El último 15 % del alcance atenúa la sombra. A partir de `D`, o con profundidad inválida, se omite el trazado, se guarda visibilidad 1 con peso 0 y se descarta el historial del píxel.

En `BotwShadowLighting.h`, las cinco comparaciones de T8 devuelven `mix(1.0, visibilidadRT, peso)`. La máscara ausente, caducada o fuera de sus límites devuelve 1. La cobertura de las cascadas solo se calcula para diagnóstico. Las capturas con auditoría pueden consultar T8 sin alterar la iluminación.

| Ajuste | Inicio de atenuación | Sin sombra desde |
| --- | ---: | ---: |
| Bajo | 68 | 80 |
| Medio | 102 | 120 |
| Alto | 136 | 160 |
| Muy alto | 204 | 240 |
| Ultra | 272 | 320 |
| Extremo | 408 | 480 |
| Máximo | 544 | 640 |

## Pruebas pendientes en PC

En la primera versión de RT exclusivo (`824a560`), en cloud se probaron `shadow_rt.cpp`, `shadows.cpp` y `shadow_shaders.cpp` con GCC 14 y glslang 15.1. Se verificaron los 19 catálogos. Una prueba temporal en Vulkan por software (Mesa llvmpipe) usó un triángulo, rayos libres y bloqueados, un mapa de comparación siempre oscuro y profundidades sintéticas. Pasaron 4.704 comprobaciones de la iluminación, incluidas las siete distancias, las cuatro calidades, los tres radios, la auditoría y las máscaras ausentes o fuera de límites. Los siete informes sintéticos de distancia y las imágenes solares coincidieron con la salida del shader dentro de la precisión de la máscara. Quedan pendientes la compilación de Cemu en Windows, la interfaz y el juego en una GPU real.

- [ ] **Preparación.** Con el árbol de trabajo limpio, ejecutar `git fetch origin`, `git switch rt-only-shadows`, `git merge --ff-only origin/rt-only-shadows` y `git submodule update --init --recursive`. Seguir [la compilación de Windows](../../BUILD.md#windows) desde `python tools/rtx.py --prepare`. Abrir directamente `bin/Cemu_release.exe`. Usar Vulkan y una GPU con Ray Query. Guardar una copia de los ajustes y perfiles de control, usar una copia de la partida y pasar temporalmente al teclado.
- [ ] **Panel.** Reiniciar Cemu en inglés y en español. Verificar que la casilla muestra u oculta radio, calidad, distancia y ayuda sin recortes. Guardar valores distintos, reiniciar BOTW y comprobar que persisten. La ayuda debe indicar que la sombra desaparece al llegar al límite.
- [ ] **Referencia con mapas.** Con RT desactivado, cargar una zona soleada con árboles, ruinas y sombras visibles a más de 80 unidades. Guardar una captura y anotar cámara, hora, versión de BOTW, paquetes, resolución y modo DLSS. Mantenerlos constantes en la comparación.
- [ ] **Solo RT.** Activar RT con 80 unidades, 2 muestras y 0,27°. Reiniciar BOTW. Confirmar **Sombras suaves por trazado de rayos** y buscar `RayQuery=true` y `patched=true` en `bin/portable/log.txt`. Acercarse y alejarse de la misma sombra. Debe atenuarse entre 68 y 80, desaparecer sin silueta dura residual y reaparecer al volver. Repetir a 240 y 640 con la tabla de arriba. Aumentar la distancia del paquete Graphics no debe restaurar sombras solares después del límite RT.
- [ ] **Cobertura y movimiento.** Comprobar con y sin el paquete Graphics, con DLSS desactivado y con DLAA. Comparar 1, 2 y 4 muestras con la referencia de 16 y cambiar el radio hasta 1,10°. Revisar a Link, follaje, estanques y geometría fuera de cámara. Anotar objetos cuya sombra falte, bordes dobles, parpadeos o estelas al girar, teletransportarse y recargar. Revisar `traced` y `unshadowed` en las ventanas de 240 fotogramas. Una máscara ausente puede dejar un fotograma sin sombra.
- [ ] **Rendimiento en la GPU del PC.** Activar `CEMU_BOTW_SHADOW_PROFILE=1` en una consola nueva sin capturas ni generación de fotogramas. Repetir la misma ruta tras calentar las cachés en `main` y en esta rama, con igual configuración. Guardar los dos registros y comparar FPS base, mediana y percentil 95 de tiempos de GPU. Cerrar la consola después de la prueba.
- [ ] **Capturas y regreso a mapas.** Seguir [el procedimiento de diagnóstico](#diagnóstico-y-reproducción) para guardar un recorrido de ida y vuelta. Comparar el resultado con la pantalla y guardar el registro. Desactivar RT, reiniciar BOTW y comprobar que vuelve la referencia original.
- [ ] **Cierre incluso si falla una prueba.** Cerrar Cemu, retirar las variables y teclas de prueba, restaurar los perfiles originales del GamePad y cotejarlos con la copia. Si se deja Cemu abierto, reiniciarlo con los perfiles restaurados.

### Árboles y follaje con transparencias

Las mallas con recorte alfa ahora admiten tiras y abanicos de triángulos, cuadriláteros y tiras de cuadriláteros, además de las listas de triángulos. Se cuentan los triángulos por instancia teniendo en cuenta los reinicios de índices. El trazado respeta la comparación de opacidad del juego (`>` o `>=`) cuando el estado de dibujo y el shader coinciden. Se conservan las coordenadas de ambas texturas y los factores de opacidad por vértice de los materiales compatibles. Los materiales desconocidos o con descartes 3D siguen excluidos.

El búfer de coordenadas ahora admite cuatro pares por vértice en todos los triángulos con recorte. Antes, una escena compuesta solo por esas mallas complejas podía agotar el búfer al llegar a una cuarta parte del límite de caras. Con recorte alfa habilitado, a 80 unidades la reserva normal pasa de 3 a 12 MiB. A mayor distancia pasa de 5,25 a 21 MiB. Se mantienen los límites de triángulos por grupo, de 64 texturas y de distancia. Las sombras siguen siendo exclusivamente RT.

**Comprobaciones en cloud.** Se ejecutaron las pruebas de configuración y geometría de C++, la compilación de los shaders y `python tests/rtx/shadow_cutouts.py`. La prueba de Python usa capturas sintéticas antiguas y nuevas para comprobar lecturas, umbrales, mallas con una o dos texturas y colores de diagnóstico. Falta medir en el juego cuántas mallas adicionales se capturan y cómo se ven.

**Validación en PC.** Para aislar esta mejora, comparar la misma escena con `824a560`, la versión anterior de RT exclusivo. Mantener los mismos paquetes, hora, posición de cámara y resolución. Seguir las indicaciones de preparación y restauración de perfiles de esta sección.

- [ ] **Árbol aislado y bosque denso.** Con sol directo, buscar una copa sobre terreno claro y comprobar el tronco, las ramas y los huecos entre hojas. Probar también arbustos y varias copas superpuestas. Buscar rectángulos opacos, copas enteras sin sombra y pérdidas repentinas de sombra en zonas densas. Las pequeñas diferencias de silueta frente a los mapas son aceptables.
- [ ] **Viento, movimiento y distancia.** Con 2 muestras y 0,27°, dejar la cámara fija, girar lentamente y sacar el árbol del encuadre manteniendo su sombra visible. Repetir con 16 muestras y probar 80 y 240 unidades. Verificar que el viento mueve las sombras sin estelas y que no reaparecen mapas al cruzar el límite.
- [ ] **Cobertura.** Buscar `alpha=true` y `RayQuery=true` en `bin/portable/log.txt`. Hacer capturas según [Diagnóstico y reproducción](#diagnóstico-y-reproducción) y ejecutar `shadow_coverage.py` y `shadow_capture.py --rays 32` con los comandos de abajo. Revisar las filas `cutout layer=` por topología, pares por vértice (`stride`) y comparación. `faces` cuenta triángulos enviados y `hits` cuenta píxeles cuyo rayo central golpeó esa geometría. Una malla sin impactos puede estar oculta. Revisar también `omitted draws`, `overflow`, `skipped` y la concordancia de las pruebas `directed`. Si falta un árbol, guardar la pareja `.tsv` y `.bin`, la captura de pantalla y el registro.
- [ ] **Inspección visual.** En `*-cutouts.png`, verde marca impactos sobre material con recorte, cian indica que el rayo atravesó una transparencia y alcanzó el sol, naranja indica que rechazó una o más superficies transparentes y terminó bloqueado. Negro agrupa el resto. Comparar esta vista del rayo central con `*-solar.png` y la imagen del juego. El disco solar y el filtro suavizan la sombra final.
- [ ] **Coste.** En el mismo bosque, repetir el recorrido sin volcados, con `CEMU_BOTW_SHADOW_PROFILE=1`. Comparar con `824a560` los tiempos de CPU de dibujo, preparación, construcción de BLAS/TLAS y trazado. Revisar la reserva `uv=` en la línea `BOTW RayQuery bytes`.

## Antecedentes de la versión híbrida

Las medidas siguientes corresponden a la versión previa con mapas. Sirven de referencia para comparar en PC.

### Cobertura comprobada y límites

Se incorporó la malla opaca animada `62c5e9b745d067a5` con el shader de profundidad `2364006f2b86ab25`. De los 264 centros de triángulo de la primera capa, 118 coincidieron con la profundidad visible a menos de 0,10 unidades. La diferencia mediana entre posiciones emparejadas de las dos capas cercanas fue 0,000074 unidades. Se conserva el follaje compatible, también fuera de cámara.

El material del estanque `dfc0022a346d4350 / e4ae31755e21729c` depende de una textura 3D, descarte por trama y alfa adicional. En la versión híbrida lo cubría el mapa. Con RT exclusivo su geometría no proyecta esa sombra. La malla `a4db7b23fa220b25` es candidata al recorte por alfa con T1. Se comprobó la instrumentación de su shader, aunque la malla no apareció en los tres fotogramas de la última prueba. Se excluyen las uniones de terreno que solapan la superficie. La cobertura depende de las pasadas solares que BOTW emite en cada zona. La validación se hizo en la Meseta de los albores, BOTW EU v208, con Vulkan en una RTX 4080.

### Resultados históricos en BOTW

- **DLAA a 5120 × 1440, 240 unidades, 0,27°, 2 muestras.** En el fotograma 3406 la cámara estaba en (−762,116, 191,342, 1793,284) y la dirección del sol era (0,1880, 0,6607, −0,7267). Se usaron 414 078 posiciones de triángulo en las BLAS, incluidas 300 053 lejanas. Hubo 27 575 coincidencias de caras entre capas y 70 269 impactos sobre caras externas al encuadre. De 252 845 píxeles inspeccionados con comparaciones oscuras en T8, 1 367 dejaron pasar luz a través del follaje y 2 478 mantuvieron el mapa ante visibilidad RT plena sin cobertura confirmada.
- **Cámara fija, caminata y giro.** El error cuadrático medio con raíz (RMSE) frente a la referencia de 32 rayos pasó de 0,04598 a 0,02659, de 0,01588 a 0,01432 y de 0,01872 a 0,01635 respectivamente. En la penumbra de la toma fija pasó de 0,19418 a 0,11262. Coincidieron 192 de 192 pruebas de geometría y 231 416 de 231 454 comparaciones dirigidas de recorte alfa. Hay discrepancias de precisión cerca del umbral. Los tres fotogramas registraron cero valores inválidos, desbordamientos y dibujos saltados por capacidad.
- **Estabilidad sin DLSS.** Ocho capturas a cámara fija con 5 643 167 píxeles comunes, 80 unidades, 0,55° y dos rayos. La variación temporal RMS del error contra la referencia de cada fotograma bajó de 0,052662 a 0,025586 (51,4 %). Esta medida separa la variación del muestreo de los cambios del follaje.
- **Contacto y movimiento.** Con cuatro muestras y 1,10°, la roca pasó de Y = 214,46 a 216,57 y volvió a 214,73. La CPU intersectó la cara exacta comunicada por la GPU en 14 479 de 14 480 impactos de las dos rocas. El caso restante quedó a 0,000039 del borde en coordenadas baricéntricas y la CPU intersectó otras caras de esa roca. Como comprobación independiente se proyectó la misma malla en CPU con 512 direcciones, plano horizontal y sol fijo. Al elevarla 0, 1 y 2 unidades, el ancho entre los percentiles 10 y 90 de su silueta proyectada fue 0,01516, 0,06098 y 0,10681 unidades.
- **Alcance.** En ocho capturas de ida y vuelta a 80 unidades, el valor de mezcla de la GPU coincidió con la curva calculada en doble precisión con error máximo de un nivel de 127. Se emparejaron por reproyección y profundidad 1 204 cruces de entrada y 1 312 de salida. El radio cero produjo visibilidad binaria sin filtrado a ese alcance. Se comprobaron además el modo de una muestra a 240 unidades y la referencia de 16 muestras con RT aislado y DLAA.
- **Paquetes con RT suave.** Con Ultra (300 %), Very High, DLAA a 5120 × 1440, 240 unidades, 0,27° y dos muestras, el mapa T8 midió 2160 × 2160. Después de cargar la partida, cinco ventanas de 240 fotogramas registraron la máscara RT en todos los fotogramas. Las capturas 3376, 3863 y 4278 mostraron las dos cascadas cercanas completas, pesos intermedios de cobertura y cero desbordamientos. El recorrido incluyó las ruinas con un ángulo distinto al del vídeo.
- **Interfaz.** Tras retirar la casilla, se probaron mapas, RT duro y suave, radio cero y persistencia al reiniciar en inglés y español. Los catálogos de Lab cubren los 19 idiomas. Las partidas de prueba se ejecutaron sobre una copia de MLC con perfiles de teclado temporales.

### Rendimiento histórico

Las filas marcadas como selectivas corresponden a la implementación anterior. Las mediciones usan un Ryzen 7 7800X3D y una RTX 4080, salida de 5120 × 1440, generación de fotogramas y sincronización vertical desactivadas. Son intervalos breves de la misma partida tras calentar las cachés. La hora del registro se mide desde el inicio de la sesión. La dirección solar y la cámara de cada volcado quedan en sus filas `L` y `C`. El reloj del juego y el viento siguen avanzando. Los resultados varían entre arranques.

La tabla muestra la mediana de las lecturas de FPS base de Cemu. Los tiempos son medianas de las estadísticas por ventana de 120 fotogramas. En cada par figuran la mediana y el percentil 95 en milisegundos. Los intervalos de reposo y movimiento corresponden a los segundos [31, 37) y [39, 45). Las solicitudes de búferes principales excluyen los volcados, la memoria del controlador y el resto del emulador.

| Modo y sesión | FPS en reposo | FPS en movimiento | ms en reposo | ms en movimiento | MiB de RT |
| --- | ---: | ---: | ---: | ---: | ---: |
| DLSS Rendimiento, mapas nativos (`maps`) | 175,97 | 165,47 | 5,639 / 6,285 | 5,967 / 7,105 | 0 |
| DLSS Rendimiento, fase 5 dura (`previous`) | 149,46 | 146,81 | — | — | 115,39 |
| DLSS Rendimiento, dura a 160, reconstrucción (`hard`) | 149,70 | 144,23 | — | — | 201,83 |
| DLSS Rendimiento, suave a 160, reconstrucción (`softPerf`) | 135,35 | 129,81 | 7,379 / 8,008 | 7,656 / 8,441 | 244,02 |
| DLSS Rendimiento, suave a 160, selectiva (`adaptive`) | 155,80 | 142,83 | 6,400 / 7,088 | 7,036 / 7,967 | 248,41 |
| DLAA, suave a 240, reconstrucción (`fullBuild`) | 78,32 | 76,49 | 12,914 / 13,857 | 13,011 / 14,219 | 370,58 |
| DLAA, suave a 240, selectiva (`full`) | 80,76 | 77,03 | 12,337 / 13,327 | 13,032 / 14,447 | 374,97 |

Las sesiones de la tabla no hacen volcados. Las dos sesiones sin tiempos usaron solo el contador general del emulador. En DLSS Rendimiento la profundidad interna es de 2560 × 720 y la iluminación de 1280 × 360. En DLAA son 5120 × 1440 y 2560 × 720. Las opciones suaves usan dos muestras, radio de 0,55° a 160 y de 0,27° a 240. El historial y los datos intermedios consumen 24 bytes por píxel, 42,19 MiB o 168,75 MiB respectivamente.

| Sesión en reposo | CPU dibujos | CPU preparación RT | GPU dibujos y XFB | Vértices | BLAS y TLAS | Rayos | Filtro | Iluminación |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mapas | 0,745 | 0 | 0,322 | 0 | 0 | 0 | 0 | 0,017 |
| DLSS Rendimiento, selectiva | 0,841 | 0,050 | 0,373 | 0,053 | 0,152 | 0,311 | 0,059 | 0,022 |
| DLAA, reconstrucción | 0,929 | 0,076 | 0,430 | 0,053 | 0,712 | 1,216 | 0,313 | 0,076 |
| DLAA, selectiva | 0,962 | 0,066 | 0,465 | 0,054 | 0,162 | 1,246 | 0,309 | 0,077 |

Todos los tiempos de la segunda tabla están en ms. La captura XFB comparte los dibujos de sombra y la composición comparte la iluminación del juego. Sus incrementos se estiman por comparación con mapas. CPU y GPU se solapan. En DLAA la ventaja se concentró en reposo. En movimiento los tiempos medianos quedaron prácticamente iguales y el percentil 95 subió 0,228 ms en esta muestra. La actualización sin restricciones de movimiento también se probó, pero elevó el tiempo del trazado durante los giros.

## Diagnóstico y reproducción

Desde la raíz del repositorio de Cemu, iniciar `bin/Cemu_release.exe` directamente. Para comparar, conservar el mismo guardado de prueba, cámara, hora, resolución, configuración de paquetes y estado de DLSS. Habilitar únicamente las variables necesarias en el proceso de prueba. En una sesión de juego conservar los perfiles originales, usar una copia de las partidas y restaurar los perfiles y las teclas de prueba al terminar.

| Variable | Uso |
| --- | --- |
| `CEMU_BOTW_SHADOW_PROFILE=1` | Tiempos de CPU y GPU en ventanas de 120 fotogramas. Admite la referencia de mapas sin captura de vértices. |
| `CEMU_RTX_BENCH=1` y `CEMU_RTX_PRESENT=Off` | Contador de FPS base y generación de fotogramas apagada. |
| `CEMU_BOTW_SHADOW_RT=0` | Desactiva los rayos solo en esa sesión. |
| `CEMU_BOTW_SHADOW_CAPTURE=1` | Habilita el disparador `portable/shadow-capture.on`. Al consumirlo se escribe un par `.tsv` y `.bin` en `portable/shadow-captures/`. |

En una consola PowerShell nueva, desde la raíz del repositorio, iniciar una sesión con RT activo. Ya en la partida, crear el disparador una vez por captura y esperar a que Cemu lo consuma antes de repetir. Cada serie debe usar la misma distancia. El antiguo valor `CEMU_BOTW_SHADOW_RT=only` ya no hace falta.

```powershell
$inicio = Get-Date
$env:CEMU_BOTW_SHADOW_CAPTURE = "1"
Start-Process ./bin/Cemu_release.exe
# Repetir esta línea en varios puntos del recorrido
New-Item -ItemType File -Path ./bin/portable/shadow-capture.on
```

Tras cerrar Cemu, analizar los archivos de la sesión. Se requieren NumPy y Pillow. Para `--distance` usar una serie en movimiento con receptores a ambos lados del límite. Comprobar que `transition` y `outside` tienen muestras, que el error máximo no supera 1/127 y que se observan cruces en ambos sentidos. La imagen `*-solar.png` reconstruye la visibilidad RT con la atenuación, donde el blanco representa plena luz. Compararla con la captura de pantalla del juego para verificar la composición final. La imagen `*-visibility.png` conserva la salida del filtro antes de atenuar.

```powershell
Remove-Item Env:CEMU_BOTW_SHADOW_CAPTURE
$files = (Get-ChildItem ./bin/portable/shadow-captures/*.tsv | Where-Object LastWriteTime -ge $inicio | Sort-Object Name).FullName
python tests/rtx/shadow_capture.py --out build/check --rays 32 $files
python tests/rtx/shadow_coverage.py --out build/check $files
python tests/rtx/shadow_capture.py --out build/check --distance $files
```

Para medir estabilidad, preparar una serie aparte con cámara fija, sin jitter y con sombras filtradas. Ejecutar `python tests/rtx/shadow_capture.py --out build/check --stability $files` solo con esa serie. El análisis de registros con `shadow_profile.py` requiere activar `CEMU_BOTW_SHADOW_PROFILE=1` antes de iniciar la sesión. Por ejemplo, `python tests/rtx/shadow_profile.py --start 31 --end 37 ./bin/portable/log.txt` analiza seis segundos.

Para seguir una malla en `shadow_coverage.py`, pasar `--track` y su identificador de la columna 13 de las filas `D` de esa sesión. Las pruebas de configuración, clasificación y sustitución de las lecturas de T8 están en `tests/rtx/shadow_rt.cpp`. `tests/rtx/shadow_shaders.cpp` compila las ocho variantes solares, la reconstrucción, el filtro y las variantes de iluminación GLSL 4.20 y 4.30 con glslang. También comprueba en SPIR-V que las comparaciones de T8 solo estén presentes en la variante de auditoría.
