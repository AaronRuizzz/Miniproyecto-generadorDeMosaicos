# Pintar con fotogramas

Generador de **fotomosaicos y videomosaicos**. Extrae pequeños recortes de un vídeo y los usa como teselas para reconstruir una imagen o un fragmento de otro vídeo.

## Fotomosaico

El programa divide la imagen en una rejilla y busca una tesela de color y textura parecidos para cada celda. Puedes ajustar el tamaño de las piezas, su color y cómo se mezclan en los bordes. El resultado se guarda en PNG.

| Fotomosaico de Yoda | Detalle de las teselas |
| :---: | :---: |
| <img src="docs/media/fotomosaico-yoda.webp" alt="Retrato de Yoda reconstruido con recortes de tráilers" width="290"> | <img src="docs/media/detalle-teselas.webp" alt="Ampliación donde se distinguen los recortes de los fotogramas que forman el retrato" width="400"> |

## Videomosaico

Reconstruye cada fotograma de un fragmento de vídeo con la misma biblioteca de teselas. La coherencia temporal conserva piezas entre fotogramas parecidos para reducir el parpadeo. El resultado se puede exportar en AVI o MP4.

![Comparación animada del fragmento original de Dragon Ball a la izquierda y el videomosaico hecho con recortes de cortos de Mickey a la derecha](docs/media/videomosaico.webp)

## Biblioteca de teselas y filtros

- **Biblioteca reutilizable.** Extrae recortes del vídeo fuente, permite descartar duplicados y guarda las teselas para usar la misma colección en varios mosaicos.
- **Filtros encadenables.** Aplica ajustes de color, desenfoque, detección de bordes y otros efectos. Compara el antes y el después con una vista dividida e histogramas.

![Captura de la aplicación con El grito en escala de grises a la izquierda, el original en color a la derecha y sus histogramas debajo](docs/media/filtros.png)

Proyecto de Informática Gráfica de **Aarón Ruiz Martínez** y **Rubén Fernández García**, desarrollado con C++17, Qt 6 Widgets y OpenCV.
