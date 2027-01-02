# DLSS en BOTW · Resolución y diagnóstico temporal

## Resolución

Con Vulkan, DLAA o DLSS y el paquete Graphics de BOTW activo, la salida de reconstrucción toma las dimensiones físicas en píxeles del modo de escritorio del monitor de Cemu al arrancar el juego. Para cambiar de monitor o de modo, vuelve a iniciar el juego. Al redimensionar la ventana, Cemu conserva los recursos temporales y adapta la presentación. Las dimensiones del paquete se sustituyen en memoria durante la sesión. Los ajustes guardados se conservan.

DLAA trabaja a la resolución de salida. Para Super Resolution se consulta el tamaño óptimo y los límites de NGX. Se prefieren bloques completos y proporción exacta cuando existe un tamaño legal cercano. En Calidad se limita el número de píxeles al recomendado. Ultra Performance usa directamente el tamaño de NGX. Si la proporción no admite alineación, los grupos incompletos se recortan en el shader.

## Estabilidad de los detalles en reposo · 2 de enero de 2027

En DLAA y DLSS Super Resolution, cuando la cámara desplaza un bloque menos de medio píxel de entrada, el shader comprueba si el desplazamiento local propuesto puede deberse al cambio de muestreo entre fotogramas. Para cada una de las cinco muestras del bloque, calcula los intervalos de luminancia y profundidad de los cuatro texeles que rodean su posición proyectada en el fotograma anterior. Solo acepta la corrección si al menos dos muestras quedan fuera de alguno de esos intervalos, con las tolerancias habituales. La reproyección de cámara sigue activa.

En BOTW EU v208 a 5120 × 1440 con una RTX 4080, el controlador aplicó el modelo M. Con FG desactivado se midió la diferencia absoluta media de luminancia entre fotogramas consecutivos en dos recortes fijos de la salida de DLSS antes del HUD. Cada celda muestra el valor anterior y el valor con el filtro en una escala de 0 a 255. Un valor menor indica menos variación temporal en ese recorte.

| Modo | Entrada | Interior del escudo | Contorno izquierdo de Link |
|---|---|---|---|
| DLAA | 5120 × 1440 | 0,417 → 0,331 | 0,746 → 0,625 |
| Quality | 3328 × 936 | 0,425 → 0,232 | 0,602 → 0,335 |
| Balanced | 2944 × 828 | 0,414 → 0,217 | 0,639 → 0,303 |
| Performance | 2560 × 720 | 0,469 → 0,202 | 0,641 → 0,304 |
| Ultra Performance | 1707 × 480 | 0,508 → 0,198 | 0,784 → 0,282 |

La compilación de diagnóstico alternó variantes sin recargar la partida. En Super Resolution se descartaron los primeros 32 fotogramas de cada tramo de 100 y se compararon los 67 pares consecutivos restantes. En DLAA se hicieron dos tramos de 96 fotogramas por variante, con 31 fotogramas de estabilización y 64 pares por tramo. Las zonas de salida se tomaron desde (2516, 888) con 94 × 98 píxeles y desde (2414, 824) con 111 × 198 píxeles.

En una toma de frente, el recorte de los ojos, de 49 × 16 píxeles desde (2535, 788), pasó de 1,194 a 0,861 en DLAA y de 1,031 a 0,653 en Quality. Para excluir el parpadeo de la animación se compararon los primeros 56 pares de cada tramo útil en DLAA y 38 en Quality, equivalentes a siete y dos ciclos Halton respectivamente.

Las secuencias incluyen la animación de reposo en instantes distintos. La medida corresponde a esta escena y no cuantifica la nitidez ni las estelas en movimiento. La captura adicional de color se retiró de Release.

## Captura de laboratorio

1. Cierra Cemu. En PowerShell configura `$env:CEMU_RTX_DIAGNOSTICS='1'` y `$env:CEMU_RTX_TRACE='1'`. Para simular otra salida puedes añadir `$env:CEMU_RTX_OUTPUT='2560x1440'`. La simulación no cambia el escritorio. Con `$env:CEMU_RTX_LEGACY_FLOW='1'` se omiten el refinamiento de bordes y la comprobación de estabilidad en reposo durante la captura.
2. Inicia `bin/Cemu_release.exe` y abre BOTW con RTX. En el punto deseado crea el archivo vacío `bin/portable/dlss-trace.on`. Se guardan hasta 24 fotogramas con historial válido y un máximo de 256 MiB de muestras de movimiento. Deja pasar varios fotogramas antes de cerrar Cemu para completar las lecturas pendientes.
3. Guarda los archivos `dlss-trace.bin`, `dlss-hud.bin` y `dlss-jitter.tsv` de portable fuera del repositorio. Una nueva captura reutiliza esos nombres. Retira el marcador y cierra la sesión de PowerShell de prueba.
4. Desde el directorio de captura ejecuta con Python 3 los scripts `tools/lab/dlss_trace.py dlss-trace.bin --scale 16` y `tools/lab/hud.py dlss-hud.bin` usando las rutas de los scripts en el repositorio. No requieren dependencias externas. El primer script crea `dlss-views` y el segundo escribe `hud.png`, `scene.png` y `composed.png` en el directorio actual.

Cada PNG de movimiento muestra una muestra cada 8 píxeles de entrada. El CSV incluye el número de fotograma para cruzarlo con el registro de jitter. La máscara binaria del HUD compara el color antes y después de la interfaz cada 4 píxeles de salida. Puede incluir otros cambios posteriores a la reconstrucción.

| Fila | Izquierda | Derecha |
|---|---|---|
| 1 | Luminancia relativa del color de escena | Profundidad no lineal con contraste ampliado |
| 2 | Vector exportado sin jitter | Corrección candidata del bloque 4 × 4 |
| 3 | En naranja, reproyección de cámara rechazada | Confianza estimada de rojo a verde |

En la segunda fila rojo representa X y verde Y. Gris neutro indica cero y los extremos equivalen a ±16 píxeles de entrada con la escala predeterminada. El rechazo puede deberse a una desoclusión, una salida del encuadre u otro fallo de correspondencia. La confianza combina error de luminancia y discrepancia de profundidad normalizada. Es una estimación de diagnóstico calculada fuera del juego. Ninguna vista se integra en el historial ni en la entrada de FG. Evita usar las capturas para medir FPS.

## Validación en el PC de Lab · 31 de diciembre de 2026

BOTW EU v208, RTX 4080, controlador 621.40, Vulkan, HDR10 PQ, pantalla completa, FPS++ a 240, VSync desactivado, Reflex activo, modelo automático y FG desactivado para medir FPS base. Se restauró el mismo guardado entre lanzamientos. Las pruebas de rendimiento se hicieron sin capturar vistas. Los registros de diagnóstico de Streamline y los contadores de rendimiento estuvieron activos en ambas versiones.

Se repitió una secuencia de carga, desplazamiento, giro y parada. De cada sesión de 59 segundos se tomaron los bloques completos de 120 presentaciones base entre los segundos 29 y 58 desde el inicio del registro. La media armónica equivale a dividir los fotogramas por el tiempo total de esos bloques. Cada sesión tiene el mismo peso en la comparación. El reloj de la prueba y el inicio del registro pueden diferir unas décimas. Las entradas temporizadas no garantizan una trayectoria idéntica.

Para repetir el cálculo, activa `CEMU_RTX_BENCH=1` y `CEMU_RTX_DIAGNOSTICS=1` en ambas versiones, guarda cada log por separado y usa `python tools/lab/compare_base_fps.py --before antes1.txt antes2.txt --after despues1.txt despues2.txt`. El script comprueba la configuración registrada y devuelve un código de error si la caída media supera el 2 %. Se puede ajustar el intervalo con `--start` y `--end`.

| Modo | Resolución de entrada | FPS antes | FPS después | Variación media | GPU de movimiento antes y después |
|---|---|---|---|---|---|
| Calidad | 3328 × 936 | 151,66 y 151,97 | 149,33 y 149,95 | −1,43 % | 0,091 y 0,091 ms |
| DLAA | 5120 × 1440 | 94,82 | 95,66 | +0,88 % | 0,357 y 0,339 ms |

Ambas medias cumplen el umbral en este recorrido a 5120 × 1440. En Calidad, entre los segundos 33 y 43 se midieron 149,52 frente a 147,03 FPS y entre 44 y 58 se midieron 157,49 frente a 154,50 FPS. Las variaciones incluyen diferencias de ejecución. No se puede garantizar ese margen para cada escena, equipo o modo. Hay dos pasadas por versión en Calidad y una por versión en DLAA. El aviso de variable desconocida de un shader del paquete gráfico apareció también en los registros de referencia.

## Movimiento, compatibilidad y pruebas

T4 comprueba una muestra vecina solo si falla la profundidad durante un giro de entre 0,5 píxeles y el ancho interno dividido por 320. Si la profundidad y la luminancia son compatibles con esa muestra, conserva el movimiento geométrico. El historial se invalida también ante saltos de al menos el 20 % en la escala focal vertical.

Durante dos capturas de 24 fotogramas en Calidad, los vectores nulos entre las muestras rechazadas en ese rango pasaron de 6717/7087 a 3051/3834. Los recorridos difieren. Es una medida de la respuesta del algoritmo. Falta cuantificar las estelas y el parpadeo en secuencias emparejadas, comprobar vegetación, agua y partículas y aislar las transiciones de cámara.

Salidas simuladas en la misma RTX 4080, verificadas por las evaluaciones de Streamline antes del HUD. Las pruebas de dimensiones no miden el rendimiento en monitores físicos distintos.

| Salida | Entrada | Modo |
|---|---|---|
| 1366 × 768 | 455 × 256 | Ultra Performance |
| 1920 × 1080 | 1280 × 720 | Calidad |
| 2560 × 1440 | 1472 × 828 | Equilibrado |
| 3440 × 1440 | 2293 × 960 | Calidad con FG 2× activo, 240 presentaciones por 120 fotogramas base |
| 3840 × 2160 | 3840 × 2160 | DLAA |

Se generó SPIR-V para la ruta base y 16 combinaciones de la ruta RTX. Pasaron también las pruebas de opciones, política de FG, correspondencias y curva HDR de `tests/rtx`. Release se enlazó sin símbolos de depuración debido a un PDB dañado.
