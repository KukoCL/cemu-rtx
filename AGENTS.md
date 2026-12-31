# Textos de la interfaz de Cemu RTX Lab

- Escribe en inglés el texto base visible para el usuario y pásalo por `_("...")`, el sistema de traducción de wxWidgets que usa el idioma seleccionado en Cemu. Usa un literal ancho como `_(L"DLSS options…")` si el texto base contiene caracteres fuera de ASCII. Incluye menús, paneles, ajustes, botones, mensajes de error, ayudas y estados que aparecen al cambiar una opción.
- Guarda la frase completa como clave en todos los archivos de idioma de `localization/`. Usa la misma clave que en C++, conserva los marcadores de formato como `%s` y `%d` y traduce también la unidad cuando forme parte del texto. Conserva nombres propios, marcas y nombres de archivo.
- Mantén los archivos `cemu.mo` del emulador como catálogos base. Los textos de Lab se cargan desde `cemu-rtx.mo` con el mismo idioma. Desde la raíz del proyecto, ejecuta `python localization/build_catalogs.py` y después `python localization/build_catalogs.py --check`. Incluye los catálogos generados en `bin/resources/<idioma>/` con los cambios de código. El actualizador de Jugar los distribuye junto al ejecutable.
- Comprueba las pantallas afectadas con Cemu en inglés y en otro idioma después de reiniciar el emulador. Revisa también las opciones condicionales y que las traducciones largas quepan en los controles.

## Actualizador de Jugar

- En el entorno local de Lab, «Actualizar Jugar.cmd» ejecuta el script situado junto al .cmd, un nivel por encima de este repositorio. Para consultas habituales usa el resumen de ../AGENTS.md y la guía ../Como actualizar Jugar.txt sin volver a inspeccionar los scripts. El .cmd distribuye la compilación de bin y sus catálogos y conserva la configuración de Jugar.
- No crees respaldos locales de Jugar, ni automáticos ni manuales. La referencia para recuperar el código es [main en GitHub](https://github.com/KukoCL/cemu-rtx/tree/main). Para volver a esa versión, compila main y actualiza Jugar con esa compilación. Los ajustes y las partidas son datos locales y se conservan en su sitio.
- La variante del repositorio se usa con «tools\Actualizar-Jugar.ps1 -Destination RUTA -WhatIf» para simular. Ambas variantes verifican los archivos entrantes y retiran el antiguo portable\graphicPacks\BotwRTXLab\rules.txt si existe. Si cambia el actualizador, revisa también la documentación correspondiente.
