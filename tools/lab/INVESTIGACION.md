# Cemu y Breath of the Wild en Vulkan

Notas históricas de desarrollo. Las rutas y los parches corresponden al entorno de investigación original. Las capturas y los archivos del juego son locales. Consulta [BUILD.md](../../BUILD.md) para la compilación actual.

## Entorno

Base oficial [f1e764e](https://github.com/cemu-project/Cemu/commit/f1e764eabd1c14e367659ba1fae3b03383105ed2), rama principal consultada el 27 de diciembre de 2026. Windows x64, MSVC 2022, CMake, vcpkg y configuración Release. El parche botw-probe.patch contiene los cambios locales. Se mantiene el código de Cemu bajo su licencia original y la atribución MIT en BotwMatch.h.

Este laboratorio usa el juego base de Wii U europeo ya instalado, actualización v208, DLC y una partida de prueba. La carpeta portable dentro de source/bin separa los datos de prueba. La partida del laboratorio no se sincroniza con la original.

## Evidencia de los archivos locales

- scan.py examina Bootup_Graphics.pack de la actualización y los contenedores AGL y GSys. Solo registra metadatos en symbols.json. inspect_rpx.py identifica nombres complementarios.
- cache.py lee el formato de caché de Cemu y descomprime programas con el diccionario de ShaderSerializer.cpp. compare.py compara el programa completo con cada variante del contenedor BAHS. comparison.txt registra las coincidencias. La caché puede incluir otras sesiones, no representa por sí sola una captura actual.
- Las dos variantes de FXAA encontradas entre 28 tienen identificadores 0f2b9ee517917425 y f14bb57cd5c9cb77. No hubo coincidencias en 56 variantes de fxaa_reprojection, dos de filter_aa_reprojection o dos de smaa_resolve. El sampler cTextureVelocityMap pertenece a la variante 2111 de smaa_resolve. No demuestra que el juego genere velocidades.
- La reflexión de common.sharcb en ffl_simple ofrece el diseño de Context (2320 bytes). Es una pista sobre el formato, ya que esa variante concreta no coincide con la caché. Los materiales de uking también declaran gsys_context. El índice del bloque puede variar.

| Parámetro | Actual en bytes | Previo en bytes |
|---|---:|---:|
| Vista | 0 | 336 |
| Vista y proyección | 48 | 384 |
| Proyección | 112 | 448 |
| Inversa de vista | 176 | 512 |

## Captura

La sonda está en VulkanRendererCore.cpp en las dos rutas de dibujo. Usa el contador de intercambio de la pantalla del juego. Con portable/probe.on presente, toma cuatro fotogramas de cada 120 para BOTW EU. El registro portable/probe.tsv vuelve a iniciarse al abrir una nueva sesión de captura y se detiene al superar aproximadamente 96 MiB. Se puede desactivar cambiando el nombre de probe.on con el emulador cerrado. Solo debe usarse para diagnóstico, dado que la escritura puede causar pausas.

- M contiene número de fotograma, dibujo, ranura, dirección de Wii U, tamaño y 140 valores del posible bloque de cámara.
- D contiene fotograma, dibujo, dimensiones, identificadores de shaders y los recursos. B indica tamaño de bloque en hexadecimal. Z, C y T indican profundidad, destino de color y textura leída, con dirección, formato, mip y capa en hexadecimal.
- S contiene el segundo fotograma, dibujos elegibles, emparejados, emparejados con datos diferentes y emparejados con un solo candidato. Se consideran pasadas anchas de al menos 1000 píxeles con color y profundidad. La identidad combina shaders, direcciones de vértices e índices, recuento y vértice inicial. Se comparan doce valores de una ranura candidata a transformación. Los recuentos pueden incluir pasadas secundarias, matrices obsoletas o emparejamientos incorrectos. No miden cobertura de píxeles.

## Reproducción

Desde esta carpeta, build.ps1 configura y compila. launch.ps1 comprueba el MLC y abre Zelda. El teclado del laboratorio usa K para aceptar, J para volver, WASD para caminar y U/O para girar la cámara. Ejecutar python analyze.py al terminar la captura. Las pruebas independientes son python analyze.py --test y test_match.exe. No volver a ejecutar prepare.py si se desea conservar la configuración personalizada del laboratorio.

## Referencia técnica

Se adaptaron las funciones de distancia y selección de [mvec_match.h](https://github.com/Revivedx/SavageWindRecomp/blob/main/runtime/nvn/vulkan/mvec_match.h) de Savage Wind Recomp, bajo MIT. Su [estudio de la versión de Switch](https://github.com/Revivedx/SavageWindRecomp/blob/main/docs/motion-vectors-spike.md) propone ejecutar los shaders de vértices con entradas del fotograma anterior. Los registros de Wii U, la etapa Latte y sus shaders requieren implementación propia.

La ruta hacia [DLSS SR](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS.md) y [DLSS Frame Generation](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md) requiere verificar profundidad y convención de coordenadas, generar velocidades de cámara y objetos, considerar animaciones y desoclusiones, identificar cortes y aislar la interfaz. DLSS SR necesita además controlar el desplazamiento subpíxel. Para FG queda la presentación Vulkan y la sincronización de Reflex. No se integraron bibliotecas de NVIDIA.

## Resultados de la prueba en la Meseta de los albores

Se compiló y ejecutó Cemu_release.exe con Vulkan en una RTX 4080, 5120 × 1440, 32:9, FXAA y FPS++. Se cargó la copia de la partida, se giró la cámara a derecha e izquierda y se caminó. La última captura se conserva en source/bin/portable/probe.tsv. Desde la raíz del proyecto ejecutar python metrics.py para reproducir las medidas en metrics.txt. El filtro de cámara de ese script es específico de 32:9. Los fotogramas 5521 y 6001 son referencias de esta ejecución.

- En 100 fotogramas muestreados, el bloque principal en la ranura 1 de vértices mide 2336 bytes (0x920). La matriz combinada en +48 coincide con proyección por vista, con error absoluto máximo inferior a 0,00018. Los parámetros internos de pantalla siguen indicando 1280 × 720, mientras la proyección corresponde a 32:9.
- En las 18 parejas de escenas con más de 1000 dibujos elegibles, la matriz de +384 coincidió exactamente con la de hace dos fotogramas en 36 de 36 comparaciones. Solo coincidió con la inmediatamente anterior en 4 de 54. Conservar VP en el emulador tras cada intercambio de la pantalla principal. Invalidar el historial en cargas, cortes o cambios de resolución. La antigüedad observada puede depender de esta configuración.
- Con dos matrices actuales consecutivas, la proyección de una muestra central de profundidad hipotética 0,999 dio +30,29 y −27,38 píxeles en X durante giros opuestos. Es una prueba de dirección y escala, falta leer la profundidad real por píxel y verificar su convención. La transformación es VP previa por inversa de VP actual, seguida de división por W y conversión a píxeles. La posición previa menos la actual da la velocidad hacia el fotograma anterior.
- La sonda registró el destino de profundidad f4240800 (formato GX2 80e) y FXAA con shader f14bb57cd5c9cb77. En 18 muestras, FXAA leyó f462d000 y escribió f5c7b800. Son direcciones de Wii U observadas, no identificadores Vulkan permanentes. Hubo dibujos posteriores. Verificar el límite del HUD con imágenes antes y después, y resolver las vistas reales por fotograma.
- El comparador propuso 74381 emparejamientos para 75144 dibujos elegibles (98,98 %). Solo 18896 tenían un candidato único en el fotograma previo. Durante los dos giros hubo 3121 de 3337 y 4396 de 4517. La ranura 2 se usa como hipótesis de objeto cuando la ranura 1 es Context de 2336 bytes. La precisión de las identidades y las matrices de huesos está pendiente. No interpretar estas cifras como porcentaje de vectores correctos.
- Siguiente prueba recomendada: producir una textura RG16F de velocidad de cámara en GPU antes de FXAA, visualizar la reproyección con la profundidad real y medir el error en geometría estática. Después, repetir el cálculo de posición de vértices con las transformaciones, huesos e instancias previos para cubrir el movimiento independiente.

## Estado de entrega

La captura y las pulsaciones prolongadas están desactivadas. Para repetirlas, con Cemu cerrado cambiar probe.off y testkeys.off a probe.on y testkeys.on en source/bin/portable. El segundo archivo prolonga K, T, G, W, U y O en el juego de prueba. Conservar la captura anterior antes de activar otra. El lanzador usa el juego base en su ubicación original en modo de lectura. Se utiliza un perfil de teclado local y sonido silenciado.

El primer arranque falló al leer la copia de la caché antigua. Se conservó en shaderCache_legacy y se probó con una caché regenerada, incluso en los reinicios posteriores. El enlazador emitió avisos LNK4098 y LNK4286 relacionados con la biblioteca de ejecución y cubeb. El registro muestra un aviso sobre una variable desconocida en un shader del paquete gráfico que también figura en la instalación original. No se evaluó el audio ni la estabilidad en sesiones largas.


## Fase 3 · Primera prueba en GPU, 27 de diciembre de 2026

Release f1e764e con cambios locales, RTX 4080, Vulkan, BOTW EU v208, 5120 × 1440. El respaldo acumulativo botw-phase3.patch incluye el código de las fases anteriores. Se comprobó con git apply --reverse --check sin modificar el árbol. El visor motion.py se conserva aparte en la raíz.

BotwMotion.h observa ambas rutas de dibujo. Selecciona la primera vista 2D de profundidad 0x80e con color, tamaño completo y Context válido en ranura 1. Comprueba P × V contra VP. Antes del primer FXAA f14bb57cd5c9cb77 con esa vista, termina la pasada gráfica y despacha cómputo. No sustituye los destinos del juego. La prueba se limita a este perfil y requiere shaderStorageImageExtendedFormats y cola de gráficos con cómputo.

La ventana Vulkan observada da z de clip normalizada = 2 × profundidad − 1 e Y invertida. En CPU se calcula VP anterior × inversa de VP actual en doble precisión. En GPU se reproyecta el centro del píxel y se guarda la posición previa menos la actual, en píxeles de render, en R16G16_SFLOAT. La primera muestra, discontinuidades del contador, cambio de viewport, saltos de cámara de 10 unidades o más y producto escalar de ejes de vista ≤ 0,9 anulan el movimiento. Son heurísticas. No se provocó un corte controlado. Un cambio de resolución fuera del perfil suspende el cálculo.

Cada 12 fotogramas otra pasada lee la textura RG16F real y el Z de la escena en una rejilla de 640 × 180. Ocho juegos de descriptores y búferes permiten esperar la finalización de comandos sin bloquear la CPU. El archivo motion.bin se trunca al iniciar la captura y deja de crecer al alcanzar unos 256 MiB. Cada registro contiene uint64 de fotograma y 115200 grupos float32 little endian (dx, dy, profundidad, 1), desde (4,4) cada 8 píxeles. El último componente solo indica escritura. No es una máscara de validez.

Se archivaron 128 registros en source/bin/portable/motion-phase3.bin. Para reproducir los paneles ejecutar desde el laboratorio:

    python motion.py source/bin/portable/motion-phase3.bin 3936 4044 4344 > motion.txt

motion.png muestra reposo y giros U y O, de arriba abajo. Gris oscuro indica cero, azul X negativa, rojo X positiva, verde Y positiva y magenta Y negativa. depth.png usa blanco para cerca y negro para lejos. Las filas del informe usan un punto de cada 41. El resumen final usa la rejilla completa.

| Fotograma | Mediana X (px) | Mediana Y (px) | Percentil 95 de magnitud (px) |
|---|---:|---:|---:|
| 3936 | 0,000 | 0,000 | 0,000 |
| 4044 | −30,000 | 0,007 | 89,425 |
| 4344 | +33,844 | −0,041 | 89,194 |

Se eligieron giros con la escena visible. En 4008 y 4296 la vegetación cercana ocupa gran parte del mapa y la mediana X del muestreo alcanza +456,625 y −443,500 px. Investigar esas inversiones antes de consumir los vectores. La prueba confirma dirección en giros despejados y reposo. No cuantifica precisión por píxel, rendimiento ni movimiento independiente.

Siguiente ensayo: guardar parejas consecutivas de color y profundidad antes de FXAA, reproyectar geometría estática y comparar el error frente a velocidad cero con y sin oclusiones. Registrar también VP y viewport por pareja para verificar escala y aislar saltos de cámara.

## Fases 3.1 y 4 · Ensayo combinado del 27 de diciembre de 2026

Una ejecución Release en la copia portátil con RTX 4080, Vulkan, BOTW EU v208 y 5120 × 1440. Se activó motion.on en la Meseta después de cargar. Se dejó la cámara quieta, se caminó con W y se giró con U. Se archivaron 44 muestras de 640 × 180 en source/bin/portable/flow-phase4.bin. La sonda anterior quedó apagada.

### Fase 3.1

BotwMotion.h vincula la entrada de color 0 de FXAA y el Z principal. BotwFlow.glsl.h alterna dos planos en GPU con luminancia y profundidad en dos medios flotantes por píxel a resolución completa. Se compara N con N−1 aunque la lectura de diagnóstico se haga cada 18 fotogramas. Se descartan reproyecciones fuera de imagen, detrás de cámara, con Z incompatible o mayores de 256 px horizontales o 144 verticales. Si no hay candidato válido se deja velocidad cero. Esto limita los extremos y también puede rechazar movimiento real. Los reinicios de historial conservan las heurísticas de fase 3. No se hicieron ensayos adicionales de corte.

### Fase 4 experimental

BotwPose.h empareja dibujos únicos por shader de vértices, índices, recuento, base, tamaño de bloque y direcciones de vértices. Interpreta la ranura 2 como transformación o posible paleta de matrices 3 × 4. Proyecta la diferencia de sus orígenes con la VP previa y propone desplazamientos en una cuadrícula de 32 px. Las celdas con varias propuestas conservan la más próxima. Es una hipótesis sobre los datos. No se reconstruyen pesos de huesos, rotación por vértice ni deformaciones exactas.

El shader busca desplazamientos adicionales en bloques de 4 × 4 con pasos de 8, 4, 2 y 1 px. Compara cinco puntos de luminancia y profundidad, incluyendo la propuesta de matrices si está disponible. Solo modifica los píxeles compatibles con la profundidad y con menor error de luminancia. El resultado combinado se escribe en RG16F antes de FXAA. Los cambios de iluminación también pueden generar coincidencias falsas. No hay integración de DLSS.

### Resultados

Reproducir con `python flow.py source/bin/portable/flow-phase4.bin 5256 5364 5688 5652 > flow.txt`. Las últimas cuatro filas usan 115200 puntos por fotograma. El resto usa un punto de cada 29. Error absoluto medio de luminancia sobre el mismo subconjunto que acepta la reproyección de cámara, con coordenadas redondeadas al píxel más cercano.

| Escena | Fotograma | Aceptado | Sin desplazar | Solo cámara | Combinado |
|---|---:|---:|---:|---:|---:|
| Reposo | 5256 | 97,6 % | 0,004199 | 0,004199 | 0,003792 |
| Caminata | 5364 | 95,3 % | 0,044108 | 0,011822 | 0,010166 |
| Giro | 5688 | 85,6 % | 0,065853 | 0,012364 | 0,011016 |
| Vegetación cercana | 5652 | 37,6 % | 0,135112 | 0,022446 | 0,018328 |

La luminancia también interviene en la selección. Los números miden ajuste de imagen y no demuestran que cada vector sea físicamente correcto. No se aisló una máscara de geometría estática. En vegetación cercana el error combinado de toda la rejilla fue 0,098967 frente a 0,145511 sin desplazar. En la caminata las propuestas de matrices simples y paletas estaban disponibles en 0,14 % y 4,49 % de los puntos respectivamente. No se cuenta cuántas ganaron la búsqueda.

flow.png muestra naranja para correcciones no nulas y azul para reproyecciones de cámara rechazadas sin corrección. combined.png muestra el campo final. Cada registro de flow.bin contiene uint64 de fotograma y 12 float32 por punto (XY final, Z, validez de cámara, XY de cámara, error sin desplazar, error final, error de cámara, tipo de propuesta, luminancia actual y anterior en el mismo píxel). El diagnóstico trunca flow.bin al abrir y se detiene alrededor de 256 MiB. El cómputo continúa mientras motion.on esté activo.

## Fase 5 · Separación del HUD y jitter experimental

27 de diciembre de 2026. Release Vulkan, RTX 4080, BOTW EU v208, perfil 5120 × 1440 y FXAA. Una carga de la Meseta de los albores en la copia portátil.

BotwHud.h genera ocho posiciones Halton (bases 2 y 3) en píxeles del destino. VulkanRendererCore.cpp aplica el desplazamiento temporal de viewport a las dos rutas de dibujo con el Z principal, extensión completa y bloque 1 de 2336 bytes antes de FXAA. Restaura el viewport después de cada dibujo. El filtro es específico del perfil y no garantiza cubrir todas las transparencias o efectos. No se modifican las matrices del juego. En BotwFlow.glsl.h la búsqueda anterior descuenta el desplazamiento actual y suma el anterior. La salida RG16F descuenta esa diferencia para exportar movimiento sin jitter. No hay reconstrucción temporal activa, por lo que habilitar jitter solo puede producir parpadeo.

La entrada del cómputo de movimiento sigue siendo el color previo a FXAA. Al terminar el dibujo FXAA se copia su salida por cómputo a Hud::state.clean en RGBA8. Al intercambiar la pantalla principal se vuelve a leer el mismo destino y se compara con la copia limpia. Hud::state.overlay en RGBA8 guarda RGB final y alfa binario cuando algún canal cambia al menos 1,5/255. Son dos imágenes Vulkan de 5120 × 1440, en GENERAL. Comprobar state.presented antes de consumirlas. El juego conserva su composición habitual.

La máscara incluye cualquier cambio posterior a FXAA, también otros efectos si los hay. En transparencias el color ya está mezclado con el fondo. Para DLSS SR conviene insertar la reconstrucción antes de los dibujos de interfaz y dejar que el juego los mezcle. No usar esta máscara como alfa nativo.

Con hud-capture.on se registra una rejilla de 1280 × 360 a partir de (2,2) cada cuatro píxeles, una vez en la duodécima presentación elegible. hud.bin contiene uint64 de fotograma y dos RGBA8 por punto, escena y composición con alfa de máscara. jitter.tsv contiene número de fotograma, X, Y, cantidad de dibujos desplazados y marca de captura. El registro cubre 24 presentaciones.

Fotograma 4735, 4444 dibujos desplazados, X −0,4375 e Y +0,388889 px. Ocho posiciones distintas registradas. Cambiaron 12182 de 460800 puntos (2,64 %). Se observaron corazones, iconos, texto de zona, aviso de interacción y minimapa separados de la escena. No se evaluaron menús, otras resoluciones ni calidad de acumulación temporal.

## Fase 6 · NVIDIA Streamline en Vulkan

La compilación local usa los encabezados de sdk6 y carga dinámicamente el SDK oficial x64 de [NVIDIA Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16). Se verificó el SHA-256 del ZIP y las firmas de las DLL de producción. Se conservan las licencias junto a los binarios de source/bin/streamline. Para recuperar los archivos del SDK y el paquete local desde el ZIP del laboratorio se incluye phase6/restaurar-sdk.ps1. No se añadieron binarios al parche. Proyecto local con GUID propio, motor personalizado y sin activar actualizaciones OTA.

BotwStreamline.h conecta la creación de instancia, enumeración de GPU, creación de dispositivo y presentación con el interposer. El primer arranque falló antes de iniciar el juego al no registrar la relación entre la instancia y el dispositivo físico. Se corrigió la enumeración y se añadió la dependencia NvLowLatencyVk.dll. No se habilitaron Reflex ni Frame Generation.

Se usa la entrada anterior al FXAA f14bb57cd5c9cb77. BotwFlow.glsl.h escribe color RGBA16F y Z R32F junto con movimiento RG16F. Se envían las constantes sin jitter de proyección, las posiciones de muestreo, los vectores normalizados por resolución y la señal de reinicio del historial. Streamline recibe las etiquetas por fotograma y evalúa DLSS con exposición automática en SDR. Se conserva la pasada FXAA del juego y se reemplaza su resultado por la reconstrucción antes de que el juego dibuje el HUD. La entrada a DLSS no incluye FXAA.

En DLAA se usa resolución nativa con ocho posiciones de jitter. En DLSS Performance se solicitan 2560 × 720 para salida de 5120 × 1440 con 32 posiciones. El paquete Graphics debe seguir configurado a 5120 × 1440, 32:9 y NVIDIA FXAA. El cambio interno de resolución se aplica en memoria a una copia del preset. El destino final se identifica por dirección Wii U f5c7b800 y formato 0x19, específicos de esta captura. La misma dirección también sirve para 0x816 en pasadas anteriores.

### Resultado de la fase 6

En la Meseta de los albores, RTX 4080, Vulkan y BOTW EU v208, el lanzador con -RTX DLAA registró 630 evaluaciones con copia de salida. En la prueba inicial de SR se vieron cuadrantes aunque el SDK devolvía éxito. Se sincronizaron los valores del paquete Graphics y se limitó la excepción de resolución al formato 0x19. Tras esa corrección, -RTX DLSS mostró la escena completa con corazones, aviso de interacción y minimapa. Se registraron 678 evaluaciones con copia de salida. Los contadores incluyen fotogramas de carga. Se guardaron phase6/dlaa.log, phase6/dlss.log y los correspondientes archivos -sl.log. Los registros dlss-first y dlss-alias documentan intentos anteriores.

Ambas pruebas fueron breves y se usaron parámetros del lanzador. No se midieron ganancias de rendimiento ni estabilidad temporal en movimiento. La prueba de DLAA precedió al ajuste exclusivo de SR. Los vectores de objetos siguen siendo aproximados. El selector gráfico local se añadió pero no se comprobó por separado desde la interfaz. La ruta de SR supone el perfil y la dirección de destino observados y puede fallar en otros perfiles o escenas. Usar -RTX Off para volver al renderizado normal.
