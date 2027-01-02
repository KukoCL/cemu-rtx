# Textos de la interfaz de Cemu RTX Lab

- Escribe en inglés el texto base visible para el usuario y pásalo por `_("...")`, el sistema de traducción de wxWidgets que usa el idioma seleccionado en Cemu. Usa un literal ancho como `_(L"DLSS options…")` si el texto base contiene caracteres fuera de ASCII. Incluye menús, paneles, ajustes, botones, mensajes de error, ayudas y estados que aparecen al cambiar una opción.
- Guarda la frase completa como clave en todos los archivos de idioma de `localization/`. Usa la misma clave que en C++, conserva los marcadores de formato como `%s` y `%d` y traduce también la unidad cuando forme parte del texto. Conserva nombres propios, marcas y nombres de archivo.
- Mantén los archivos `cemu.mo` del emulador como catálogos base. Los textos de Lab se cargan desde `cemu-rtx.mo` con el mismo idioma. Desde la raíz del proyecto, ejecuta `python localization/build_catalogs.py` y después `python localization/build_catalogs.py --check`. Incluye los catálogos generados en `bin/resources/<idioma>/` con los cambios de código.
- Comprueba las pantallas afectadas con Cemu en inglés y en otro idioma después de reiniciar el emulador. Revisa también las opciones condicionales y que las traducciones largas quepan en los controles.

## Ejecutar Cemu RTX

Abre directamente `bin/Cemu_release.exe` después de compilar. Conserva los ajustes, perfiles y partidas de `bin/portable/`.

## Pruebas dentro del juego

Antes de probar una partida, guarda una copia de los perfiles de control actuales y cambia temporalmente los controles al teclado. Al terminar, incluso si falla la prueba, restaura los perfiles originales del GamePad, desactiva las teclas de prueba que hayas activado y comprueba que los perfiles coincidan con la copia. Si dejas Cemu abierto, reinícialo con los controles del GamePad restaurados.
