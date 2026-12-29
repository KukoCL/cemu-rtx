# Fase 10 · Movimiento de cámara con Frame Generation

Mediciones históricas de la edición europea v208 en el laboratorio.

## Qué se corrigió

Frame Generation recibía la escena sin interfaz en color lineal FP16, antes de aplicar la conversión de color y el escalado de la salida de TV. En la misma zona del paisaje, la diferencia media absoluta entre esa imagen y la mostrada era de 61,42 niveles sobre 255. Al simular la conversión a sRGB, la diferencia bajaba a 0,037. Esta discrepancia podía hacer que el interpolador tratara parte del paisaje como interfaz. NVIDIA explica cómo debe coincidir la escena sin interfaz con la imagen presentada. [Guía de integración de DLSS-G](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md#50-tag-all-required-resources)

Ahora las dos imágenes pasan por el mismo shader de TV, con el mismo color, filtro, área visible y bandas negras. La copia sin interfaz se conserva hasta la presentación. La diferencia RGB media fue cero en los 112 fotogramas de cada una de las cuatro pruebas corregidas, incluida la de DLSS Equilibrado en ventana.

En Dinámico, cuando Cemu elige el multiplicador, espera dos intervalos consecutivos de un segundo antes de subir un nivel. Puede bajar de inmediato. Así evita saltar de 2× a 4× por una carga lenta. En la prueba final con MFG Unlocker pasó de 2× a 3× y se mantuvo en 3× durante los giros.

## ¿Avanza el paisaje en el fotograma intermedio?

Con 2×, el punto medio esperado es el 50 % del desplazamiento entre dos fotogramas del juego. Por ejemplo, en dos giros con 54 píxeles de desplazamiento, el avance intermedio medido pasó de 0 a 27 píxeles.

| 2× | Muestras intermedias | Avance mediano | Entre el 40 y el 60 % | Sin avance detectable respecto a ambos extremos |
|---|---:|---:|---:|---:|
| Antes | 38 | 0 % | 0 | 38 |
| Corregido, dos pasadas | 72 | 50 % | 59 | 5 |

En Dinámico también se midieron posiciones próximas a un tercio y dos tercios del recorrido en distintos pares de imágenes. Una correlación sin desplazamiento puede corresponder a una mezcla de los extremos. Por sí sola no demuestra que se hayan duplicado píxeles idénticos.

Se comparó un recorte del paisaje de 384 × 80 píxeles obtenido en la GPU con la misma zona de la ventana de Lab mediante Windows Graphics Capture. Se identificaron dos fotogramas consecutivos del juego por su error medio inferior a 0,6 sobre 255 y se estimó por correlación de fase el desplazamiento de las muestras entre ellos. Se exigió un desplazamiento horizontal de 8 a 140 píxeles entre los extremos y un pico de correlación de al menos 0,025.

La captura a unos 60 Hz omite presentaciones y la lectura de la GPU reduce el rendimiento. La prueba mide el movimiento de esa zona en las muestras observadas. No mide la cadencia de cada refresco físico a 240 Hz ni la latencia de entrada.

## Rendimiento de la versión Release sin instrumentación de captura

BOTW EU v208, Meseta, RTX 4080, Vulkan, 5120 × 1440 a 240 Hz, FPS++ a 240 y VSync 0 temporal. Se tomó la mediana de las lecturas de cada sesión entre los segundos 33 y 40, durante los giros. La última columna procede del contador de Streamline.

| Configuración | Lecturas | FPS base | FPS presentados con FG |
|---|---:|---:|---:|
| Sin DLSS | 7 | 130,2 | — |
| DLSS Calidad | 7 | 126,2 | — |
| DLSS Calidad + Reflex | 7 | 125,8 | — |
| DLSS Calidad + Reflex + 2× sin mod | 5 | 87,2 | 174,4 |
| DLSS Calidad + Reflex + Dinámico con MFG Unlocker | 4 | 75,7 | 226,9 |

Con FG, el juego produjo menos fotogramas base. Esto puede influir en la respuesta al mando incluso cuando el desplazamiento visual se interpola bien. En 2× se comprobó además que la interpolación se reanudaba al pasar a ventana y volver a pantalla completa con F11.

