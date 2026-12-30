<p align="center"><img src="docs/screenshots/icon.png" width="96" height="96" alt="Icono de Light Preview"></p>
<h1 align="center">Light Preview</h1>
<p align="center">
  <strong>Selecciona un archivo en el Explorador de Windows y pulsa Espacio.</strong><br>
  Revisa fotos, lee PDF, reproduce videos o guarda una copia con anotaciones sin salir de tu carpeta.
</p>
<p align="center">
  <a href="#descargar">Descargar</a> ·
  <a href="#primeros-pasos">Primeros pasos</a> ·
  <a href="#audio-y-video">Audio y video</a> ·
  <a href="#rendimiento">Rendimiento</a> ·
  <a href="#componentes-opcionales">Componentes opcionales</a> ·
  <a href="README.md">English</a>
</p>

<p align="center"><img src="docs/screenshots/demo.gif" width="820" alt="Recorrido por imágenes, miniaturas de una selección y recorte de audio"></p>

## Descargar

[**Descargar LightPreview.exe**](https://github.com/LightSuite/LightPreview/releases/latest/download/LightPreview.exe) · [ZIP portable y archivos SHA-256](https://github.com/LightSuite/LightPreview/releases/latest)

Un solo ejecutable para Windows 10 22H2 y Windows 11 de 64 bits. No requiere instalación, permisos de administrador ni una cuenta. El visor usa español si Windows tiene ese idioma configurado. En los demás casos usa inglés. El ejecutable no tiene firma digital y SmartScreen puede mostrar una advertencia.

## Primeros pasos

Ejecuta `LightPreview.exe` una vez. Selecciona un archivo en el Explorador o en el escritorio y pulsa **Espacio**. Usa **←** y **→** para recorrer archivos. Pulsa **Espacio** otra vez para cerrar. Con varios archivos seleccionados, **Ctrl+Enter** muestra las miniaturas y **F5** comienza una presentación.

En **Inicio (Home)** de Windows 11, selecciona una fila de **Recientes** o una tarjeta de **Recomendados**. Espacio abre la selección. Las flechas cambian el archivo de la vista previa y, al cerrar, el foco vuelve al elemento original. Los filtros, la búsqueda y la barra de direcciones conservan su uso habitual de Espacio.

Con la vista previa abierta, vuelve a la lista del Explorador y selecciona otro archivo. La ventana se actualiza sin quitarte el foco. El seguimiento se pausa durante el recorte y mientras haya cambios en la imagen o el PDF.

En los cuadros nativos de **Abrir** y **Guardar como**, selecciona una fila de archivo y pulsa **Espacio**. La carpeta debe tener una ruta local y el nombre debe identificar un único archivo existente. Los campos de nombre, dirección y búsqueda conservan Espacio para escribir. Algunos selectores personalizados y carpetas virtuales no exponen la selección.

Si Windows permite animaciones, la vista previa puede expandirse desde el archivo y volver a él al cerrarse. Si el Explorador no indica su posición, se usa un fundido breve. Una tecla interrumpe la transición. En pantalla completa o al maximizar, la vista aparece directamente.

<p align="center">
  <img src="docs/screenshots/grid.png" width="780" alt="Seis archivos de imagen, audio y PDF en la vista de miniaturas">
</p>

### Tamaño de la vista previa

Arrastra un borde o una esquina para elegir el tamaño. Light Preview recuerda dos preferencias independientes, una para PDF y otra para los demás archivos. También recuerda si maximizaste la ventana. **F11** es temporal. Para recuperar el ajuste automático del tipo de archivo actual, abre **… → Restablecer tamaño automático**.

En PDF, pulsa **W** o haz clic en **Ancho** para leer de cerca. Usa la rueda o **↑/↓** para desplazarte. La página siguiente aparece debajo de la actual. Pulsa **B** para ver las miniaturas laterales, desplázate sobre ellas con la rueda y haz clic para saltar a una página. El modo Ancho se conserva al volver a abrir un PDF. **0** vuelve a mostrar la página completa y **1** muestra el documento al 100 %.

Con el componente opcional PDFium, Light Preview dibuja el PDF directamente al tamaño de la ventana y vuelve a dibujar la zona visible al terminar de ampliar o reducir. Para instalarlo, ejecuta una vez `install-pdf.ps1` desde el ZIP. Si falta el componente, falla el renderizado o el PDF tiene formularios, se usa el lector de Windows. Ampliar un escaneo no recupera los detalles perdidos en la imagen original.

<p align="center">
  <img src="docs/screenshots/pdf.png" width="780" alt="Cuaderno de viaje abierto con las miniaturas de sus tres páginas">
</p>

### Detalle y color de las imágenes

En una foto, pulsa **1** para verla al 100 % y **0** para ajustarla a la ventana. Al ampliar o arrastrar una imagen grande, Light Preview vuelve a leer la zona visible desde el original. Los SVG se vuelven a dibujar desde los vectores. En ventanas con más de 4.194.304 píxeles visibles, el visor puede ajustar la resolución para limitar el uso de memoria. Después de girar, recortar o aislar el sujeto, se usa la imagen editada.

En imágenes SDR, el visor convierte perfiles RGB compatibles como Display P3 y Adobe RGB a sRGB. Los colores que superan la gama de sRGB se limitan a esa gama. El archivo original se conserva.

### Buscar, leer texto y seguir enlaces

Con **Ctrl+F** puedes buscar en un PDF, una imagen fija o el texto visible de documentos y código. En Office se busca en el extracto. Usa **Enter** o **F3** para avanzar, **Mayús+Enter** para volver y **Esc** para cerrar la búsqueda. El PDF se examina página a página y el reconocimiento de texto se hace en tu PC.

Pulsa **T** en una imagen o PDF y arrastra sobre las palabras. Usa **Ctrl+C** para copiar y **Ctrl+A** para seleccionar toda la página visible. **Alt+arrastrar** desplaza la página. **Esc** sale de la selección. En un PDF, los enlaces subrayados permiten saltar a otra página o abrir una dirección web después de confirmarla. PDFium también permite leer el texto original y detectar enlaces. En las imágenes, los escaneos y los PDF sin ese componente se usa el reconocimiento de texto local de Windows. Revisa el resultado antes de reutilizarlo.

### Audio y video

El video se ajusta solo y conserva sus proporciones. En una ventana de tamaño automático, los videos pequeños se muestran a su tamaño natural. La rueda ajusta el volumen y **M** silencia el sonido. Ambos ajustes se mantienen al recorrer archivos en la misma ventana. Si hay varias pistas, elige **… → Pista de audio**.

Pasa el puntero por la línea de tiempo para ver el fotograma o la forma de onda. Al arrastrar se muestran posiciones aproximadas del video. Al soltar se busca el instante elegido. En audios de más de tres minutos se toman muestras para estimar la forma de onda.

Pulsa **T** para recortar, mueve los extremos amarillos y guarda una copia con **Ctrl+S**. El visor puede copiar muestras WAV o paquetes H.264 y AAC de archivos MP4, M4V y M4A compatibles. Para copiar sin recodificar tienen que coincidir los límites de los paquetes y el inicio del video debe ser un fotograma clave. La copia conserva una pista de audio. Si hace falta recodificar, el visor te pide confirmación. La disponibilidad depende de los códecs de Windows.

<p align="center">
  <img src="docs/screenshots/audio.png" width="780" alt="Recorte de un MP3 con dos tiradores amarillos en la barra de reproducción">
</p>

### Edición y documentos

- En una foto o PDF, pulsa **D** para dibujar, **E** para hacer una elipse o **J** para firmar a mano alzada. Con **X** y un clic puedes escribir. **Enter** aplica el texto, **Mayús+Enter** agrega una línea y **Esc** cancela el cuadro. **Ctrl+Z** deshace la última marca.
- Pulsa **A** y elige una marca. Arrástrala para moverla o usa la esquina azul para cambiar su tamaño. **Enter** edita un texto, **C** abre los estilos, **Ctrl+D** duplica y **Supr** elimina. En **… → Marcas y firmas** también puedes ajustar el grosor.
- Para reutilizar una firma, dibújala con **J** y elige **… → Marcas y firmas → Guardar firma para reutilizar**. Desde el mismo menú puedes insertarla o eliminarla. Se guarda una firma manuscrita cifrada para tu usuario de Windows. Los cambios en las marcas se pueden editar durante la sesión. Las copias exportadas incorporan las marcas como imagen.
- En PDF, **Ctrl+S** conserva el texto y los enlaces originales en los documentos compatibles. Las marcas se guardan como una capa de imagen. **Recortar solo oculta el contenido**. Para eliminar datos confidenciales utiliza una herramienta de censura de PDF. En **… → Guardar PDF en imágenes** puedes generar una copia sin texto seleccionable ni enlaces. **Esc** cancela la exportación.
- En una foto, haz clic derecho sobre el objeto y elige **Copiar sujeto**. Para revisar el recorte, pulsa **S**, haz clic en el objeto y guarda un PNG transparente con **Ctrl+S**.
- En un documento compatible de Office, **V** alterna entre el formato original y el texto si Windows dispone del visor correspondiente. Usa la rueda para desplazarte.

### Adjuntos y bandeja del sistema

Para un adjunto de chat o correo, pulsa **Ctrl+Mayús+Espacio** y arrástralo al panel que aparece sobre las demás ventanas. También puedes usar **Recibir adjunto** en la bandeja. Si la aplicación solo permite copiar el adjunto, cópialo y pulsa **Ctrl+Alt+Espacio** o elige **Ver adjunto copiado** en la bandeja. Funciona si la aplicación entrega un archivo, un adjunto virtual compatible o una imagen PNG o de mapa de bits. Un enlace o texto solo no alcanza.

El icono del ojo en la bandeja permite activar **Iniciar con Windows**, elegir si el audio se pausa al cambiar de ventana, pausar Espacio o salir. Guarda el ejecutable en una ubicación estable antes de activar el inicio automático. **Ctrl+S** guarda una copia sin modificar el original. Guarda los cambios antes de cambiar de archivo, entrar en miniaturas o cerrar. En TIFF, guárdalos antes de cambiar de página.

## Componentes opcionales

El ZIP incluye el mismo ejecutable, la guía en español e inglés y dos scripts. Solo descargan sus componentes si los ejecutas.

- `install-pdf.ps1` instala PDFium para dibujar páginas y reconocer texto y enlaces integrados. Sin él, el visor utiliza el lector PDF de Windows.
- `install-model.ps1` instala un modelo local para aislar sujetos en imágenes. La selección básica funciona sin el modelo.

La reproducción depende de los códecs instalados. El reconocimiento de texto en imágenes usa los idiomas disponibles en Windows. Light Preview procesa las vistas previas en tu equipo y no recopila telemetría.

## Rendimiento

**Light Preview v0.5.4** · Ejecutable de 738 KiB · Windows 11 x64 · Ryzen 9 9900X · 3440 × 1440 con escala al 100 %. Los resultados varían según el equipo, los archivos y los códecs.

### Velocidad de apertura

| Archivo | Ventana visible | Vista lista | Memoria privada |
| --- | ---: | ---: | ---: |
| TXT | 33,7 ms | 34,3 ms | 3,9 MiB |
| PNG · 944 × 571 | 30,5 ms | 34,2 ms | 6,2 MiB |
| JPEG · 3840 × 2400 | 50,1 ms | 71,7 ms | 11,3 MiB |
| PDF · 3 páginas | 37,2 ms | 44,5 ms | 7,5 MiB |
| SVG · 500 figuras | 46,6 ms | 82,6 ms | 9,7 MiB |
| JPEG · 48 MP | 220,7 ms | 264,6 ms | 14,1 MiB |
| PNG · 48 MP | 162,2 ms | 268,1 ms | 16,3 MiB |

Medianas de 15 aperturas por archivo local después de una apertura de calentamiento. Se mide desde el inicio del proceso hasta que el visor dibuja la vista y responde. La memoria se registra en ese momento. En otra prueba de 50 cambios, la mediana hasta ver el título y los controles del archivo siguiente fue de **22 ms**.

### Inicio de audio y video

| Formato | Controles visibles | Primer fotograma listo | Inicio de reproducción |
| --- | ---: | ---: | ---: |
| WAV | 39 ms | — | 82 ms |
| MP3 | 135 ms | — | 232 ms |
| FLAC | 110 ms | — | 268 ms |
| 1080p · H.264 | 39 ms | 358 ms | 370 ms |
| 4K · H.264 | 38 ms | 343 ms | 357 ms |

Medianas de tres aperturas por formato en una compilación de diagnóstico. Los tiempos parten del inicio del proceso. Las dos últimas columnas usan eventos de Windows Media Foundation. El fotograma puede aparecer en pantalla un poco después.

### Consumo de recursos

| Actividad | Memoria privada | CPU | Motor de GPU |
| --- | ---: | ---: | ---: |
| Bandeja en reposo | 2,01 MiB | 0,00% | — |
| WAV | 9,0 MiB | 0,03% | — |
| MP3 | 13,2 MiB | 0,03% | — |
| FLAC | 12,3 MiB | 0,03% | — |
| Reproducción 1080p | 129,7 MiB | 0,11% | 3,75% |
| Reproducción 4K | 307,5 MiB | 0,12% | 13,94% |
| Arrastre en 1080p | 168,2 MiB | 0,46% | 35,53% |
| Arrastre en 4K | 316,9 MiB | 2,37% | 75,85% |

La bandeja y el visor se ejecutan por separado. Durante seis segundos en reposo, la bandeja no registró tiempo adicional de CPU. Las demás filas corresponden solo al visor. La CPU se expresa sobre la capacidad total del equipo. La GPU indica el motor más ocupado por el visor durante la reproducción o el arrastre continuo. Un guion indica que la métrica se omitió o no corresponde.

[Método, memoria de GPU y comparativas con la versión 0.5.3](docs/performance.md)

## Compilación

La [guía técnica](docs/guide.md) incluye los pasos para probar la compilación. Consulta también los [avisos de terceros](THIRD_PARTY.md).

Para compilar, usa Visual Studio 2022 o posterior con **Desarrollo para el escritorio con C++**, MSVC x64 y un SDK de Windows reciente con C++/WinRT.

```powershell
.\scripts\build.bat
.\scripts\package.ps1
```

Un regalo de [j0KZ](https://github.com/j0KZ) para la comunidad de [LightSuite](https://github.com/LightSuite).
