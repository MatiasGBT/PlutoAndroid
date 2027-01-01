<p align="center"><img src="docs/images/logo.svg" alt="El símbolo de Plutón"></p>

# PlutoAndroid

[English](README.md) · **Español**

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

Una app para Android que convierte **tu propia copia** de Hades para Nintendo Switch en un juego nativo, en tu teléfono.

No es un emulador. La Switch y tu teléfono tienen el mismo tipo de procesador, así que la app convierte el programa del juego una sola vez, antes del primer inicio (*recompilación estática*), y desde ahí funciona por sí solo. Las partes de la consola que el juego espera encontrar están escritas de cero para Android.

> **Ni este repositorio ni la app contienen nada del juego**: ni código, ni arte, ni sonido, ni textos, ni claves. Sin tu propia copia, la app no hace nada. Ver [Aviso legal](#aviso-legal).

**Contenido:** [Características](#características) · [Capturas](#capturas) · [Qué necesitás](#qué-necesitás) · [Instalación](#instalación) · [Si algo falla](#si-algo-falla) · [Armar la app por tu cuenta](#armar-la-app-por-tu-cuenta-opcional) · [Cómo contribuir](#cómo-contribuir) · [Respeto al copyright](#respeto-al-copyright) · [Aviso legal](#aviso-legal) · [Licencia](#licencia)

## Características

**Instalación**
- Todo se convierte en el teléfono, sin PC: elegís una carpeta y esperás. Unos 12 minutos en un Motorola Edge 40.
- Sigue con la pantalla apagada y, si se interrumpe, continúa donde quedó.
- Revisa cada archivo, así una copia dañada se descubre antes de jugar y no en medio de una partida.
- Al terminar ofrece borrar la carpeta original, y deja lo que haya en ella que no sea del juego.

**Para jugar**
- Controles táctiles pensados para el juego: arrastrá el botón de ataque, especial o arrojadizo para apuntar, y mantenelo para repetir el ataque.
- Un editor para mover cada botón, cambiarle el tamaño y la opacidad, u ocultarlo.
- Los menús se manejan tocándolos.
- Controles Bluetooth (Xbox, DualShock, DualSense y genéricos), con los dibujos de sus propios botones. El juego se pausa si el control se desconecta.

**Imagen**
- Pantalla ancha de verdad, hasta 20:9 y más: se ve más de la sala, nada se estira y los menús están adaptados.
- Hasta 2400x1080, a 30, 60, 90 o 120 cuadros por segundo, con un contador opcional.
- Cada parte de la interfaz se puede agrandar: vida, arrojadizos, bendiciones, objetivos y más.

**Lo demás**
- Exporta e importa tus partidas y ajustes en un archivo.
- Si usás [RecompLauncher](https://recomplauncher.com), puede copiar tus partidas para guardarlas en la nube.
- Tus partidas están en la app Archivos de Android, en **Hades**, para verlas y copiarlas. Para volver a ponerlas, importalas desde el juego.
- Se pausa al salir de la app, y sigue cuando volvés.
- Sin publicidad, sin cuentas y sin estadísticas. La app no pide permiso para usar la red.
- Un registro que podés guardar si algo falla. Nunca se envía solo.

Lo que se probó de verdad, y lo que no, está en [docs/status.md](docs/status.md) (en inglés). Por ahora, **en un solo teléfono**.

## Capturas

Muestran lo que agrega este proyecto. No hay ninguna del juego a propósito: su arte no es nuestro.

| Elegir el juego | Convertirlo |
|---|---|
| ![La app pide la carpeta con el juego extraído](docs/images/start.es.png) | ![Progreso de la conversión](docs/images/progress.es.png) |
| **El final, y la oferta de borrar la carpeta** | **Editor de los botones táctiles** |
| ![El juego está listo](docs/images/ready.es.png) | ![Cada botón se puede mover, agrandar y ocultar](docs/images/editor.es.png) |

Controles táctiles y contador de cuadros, sobre un fondo liso:

![Controles táctiles](docs/images/controls.png)

## Qué necesitás

- **Tu copia del juego, ya extraída**, con su actualización aplicada: versión **1.0.38233**. Es una carpeta con `exefs` (con `main` adentro) y `romfs` (con `Content`). Extraé juntos el juego y la actualización, porque los datos de una actualización sola son apenas un parche. Los archivos `.nsp`, `.xci` y `.nca` están cifrados, y la app no los lee ni los descifra.
- **Un teléfono** con procesador ARM de 64 bits, Android 10 o posterior y Vulkan 1.1, con unos 5 GB libres además de esa carpeta.

Ni la app ni la conversión necesitan una PC.

Este proyecto no dice dónde conseguir el juego ni cómo extraerlo, y no da claves. Por favor, no las pidas.

## Instalación

Son dos cosas separadas: **la app**, que está vacía y se descarga, y **el juego**, que es tuyo y lo convierte la app, siempre en el teléfono.

### 1. Instalar la app

Descargá el archivo `.apk` desde [Releases](https://github.com/MatiasGBT/PlutoAndroid/releases/latest) en el teléfono y abrilo. Android te pide permiso para instalar apps desde el navegador o el administrador de archivos, porque no viene de una tienda.

Descargalo solo de acá. Un APK de otro lado que diga traer el juego adentro no es de este proyecto.

### 2. Convertir el juego

1. Copiá la carpeta con tu juego extraído al teléfono, por ejemplo dentro de Descargas.
2. Abrí la app, tocá **Elegir la carpeta** y elegila. Android no deja elegir la carpeta Descargas: elegí la que está adentro.
3. Esperá. Conviene tener el teléfono enchufado, porque se calienta.
4. Elegí si querés borrar la carpeta, y a jugar.

El juego queda dentro de la app: **desinstalarla borra el juego y tus partidas**. Exportalas antes desde el menú principal.

Para actualizar, instalá el APK nuevo encima del anterior: el juego y las partidas quedan.

## Si algo falla

Mantené apretado el ícono de la app y elegí **Guardar registro**, o en el juego andá a **Opciones**, a los ajustes de pantalla, y elegí la última opción, la del registro de errores. Guarda un archivo de texto donde elijas, con el modelo del teléfono, su memoria, los ajustes y lo que hizo la app las últimas tres veces. No tiene nombres, cuentas ni partidas, pero leelo antes de compartirlo.

Después abrí un *issue* con ese archivo y contá qué estabas haciendo. Sin archivos del juego, por favor.

## Armar la app por tu cuenta (opcional)

Solo si preferís compilarla, o querés cambiarla. **Da la misma app vacía que la descarga: el juego no hace falta en la PC, y no va dentro del APK.** Después se convierte en el teléfono, como se explica arriba.

Instalá estos programas. No se descarga nada por vos; si falta uno, el comando dice cuál.

- Python 3.10 o posterior.
- Android Studio, o el SDK de Android, con:
  ```
  sdkmanager "platforms;android-34" "build-tools;34.0.0" "platform-tools" "ndk;27.3.13750724" "cmake;4.4.5"
  ```
  Definí `ANDROID_HOME` si no está en la carpeta habitual.
- Un JDK, 11 o posterior. El que trae Android Studio se encuentra solo.
- El código fuente de [astcenc 5.7.1](https://github.com/ARM-software/astc-encoder/releases/tag/5.7.1), extraído en `build/astcenc-src`.

Después, en la carpeta de este repositorio:

```
python port.py
```

La app queda en `output`, como `PlutoAndroid-v0.1.0-android-arm64.apk`, con su versión. Con el teléfono conectado y la depuración USB activada, `python port.py --install` también la instala. Solo se probó en Windows 11.

Tu app queda firmada con una clave de tu PC, y no con la de las descargas, así que **no se puede instalar una encima de la otra**. Para cambiar, exportá tus partidas, desinstalá, instalá la otra y convertí el juego de nuevo.

Los conversores para PC que hay en `tools/` son para desarrollo: las pruebas los usan para comprobar que el teléfono convierta bien. No arman una app con el juego adentro.

## Cómo contribuir

Toda ayuda sirve, sobre todo **probarlo en otros teléfonos**: solo se vio en una Mali-G77. Los que más faltan son los Snapdragon (Adreno) y los que tienen Xclipse. Un *issue* que diga "anda en este teléfono" también es útil.

Para cambiar el código:

1. Leé [docs/decisions.md](docs/decisions.md), con el porqué de cada cosa, y [docs/status.md](docs/status.md), con ideas. Están en inglés.
2. Corré las pruebas: `python -m unittest discover -s tests` en la PC, y `python tests/run_all.py --serial DISPOSITIVO` con un teléfono. Las que necesitan el juego se saltean si no está.
3. La conversión está escrita dos veces, para el teléfono (`android/`) y para la PC (`tools/`), y las pruebas comparan ambas. Un cambio en una va también en la otra.
4. Abrí un *pull request* en inglés que diga qué probaste, en qué teléfono, y qué no.

Lo que **no se acepta**, venga de quien venga:

- Nada del juego: código, desensamblado, scripts, textos, arte, sonido o capturas con su arte.
- Claves, firmware, ni formas de descifrar o descargar el juego.
- Código del SDK de Nintendo, de filtraciones, o de emuladores y otros ports. Lo que hay acá se escribió mirando qué pide el programa.

## Respeto al copyright

- **Usá tu propia copia.** Esto existe para que quien compró el juego pueda jugarlo en su teléfono, no para conseguirlo gratis. Si te gusta, compralo: la gente de Supergiant Games se lo ganó.
- **No compartas lo que genera la app.** El juego convertido sigue siendo el juego. Pasarlo, aunque sea gratis o entre amigos, es distribuir una copia sin permiso.
- **Acá solo se publica la herramienta.** Nunca va a haber un APK con el juego adentro en este repositorio ni en sus *releases*, y los pedidos se van a cerrar.
- Si tenés derechos sobre algo de lo que hay acá y creés que hay un problema, abrí un *issue* y se va a atender primero.

## Aviso legal

Este es un proyecto no oficial, sin fines de lucro, hecho por fans. **No está relacionado, patrocinado ni aprobado** por Supergiant Games ni por Nintendo. Hades es una marca de Supergiant Games, y Nintendo Switch, de Nintendo; se nombran solo para decir para qué sirve esto.

Copiar o extraer un juego que es tuyo, y convertirlo, está permitido en algunos países y en otros no, sobre todo si para hacerlo hubo que saltear una protección. **Es tu responsabilidad conocer la ley del lugar donde vivís** y el uso que le des a esto. Este proyecto no descifra nada, y no incluye ni explica formas de hacerlo.

Se ofrece sin garantía de ningún tipo: hacé una copia de tus partidas. Nada de lo que dice acá es asesoramiento legal.

## Licencia

[MIT](LICENSE), para lo que hay en este repositorio, salvo [RecompSaveDoor.java](android/java/com/recomplauncher/savedoor/RecompSaveDoor.java), de [RecompLauncher](https://github.com/elripalda/RecompLauncher), con licencia [GPL v3](android/licenses/GPL-3.0.txt). El APK lleva ese archivo adentro, así que el APK entero se distribuye bajo la GPL v3; su código fuente es este repositorio. Nada de esto da derechos sobre el juego.

La app se arma con [astcenc](https://github.com/ARM-software/astc-encoder), de Arm, con licencia Apache 2.0, que va dentro del APK.
