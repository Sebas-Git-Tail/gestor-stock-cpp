# Gestor de Stock

Inventario y ventas para un comercio (lo usa la tía de Sebastián). Hay dos programas que comparten la misma base y
se sincronizan entre sí:
- **PC:** C++17 / Qt 6 Widgets (`nucleo/` + `escritorio/`).
- **Celular:** Kotlin + Compose (`movil-android/`), desde la 2.13.0.

`movil/` es la versión vieja del celular, en Qt Quick. Ya no se publica, pero el CI la sigue compilando junto con
`tst_movil`. El detalle de cada archivo está en la sección «Dónde está cada cosa» de `LEEME.md`.

## Compilar y probar
PC (igual que el CI):
```bash
cmake -S . -B build -G Ninja -DGS_MOVIL=ON && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```
Celular (pruebas JVM, sin emulador). Usar siempre `--no-daemon`, para que no quede Gradle abierto:
```bash
export ANDROID_HOME=~/Android/Sdk JAVA_HOME=/usr/lib/jvm/java-17-openjdk   # el Java por defecto (27) no sirve
cd movil-android && ./gradlew --no-daemon :app:testDebugUnitTest
```
`CruzadaGestorTest` sincroniza el núcleo Kotlin con el C++ real. Si no encuentra el binario, se saltea **sin
avisar**, así que antes hay que compilarlo:
`cmake -S movil-android/herramientas/servidor_gestor -B movil-android/build/servidor_gestor -G Ninja && cmake --build movil-android/build/servidor_gestor`

Antes de dar algo por terminado tienen que pasar las pruebas del lado que tocaste. Si tocaste el núcleo, la base o
la sincronización, tienen que pasar las de los dos lados.

## Reglas
- **Nunca abrir la base real** (`~/.local/share/gestor-stock/stock.db`) para probar. Para correr la app o sacar
  capturas, usar una copia en un `HOME`/`XDG_*` temporal y sin red (`unshare -n`), así no sincroniza con el celular.
- **La base tiene que seguir abriéndose con versiones anteriores.** El esquema sigue en 4: los campos nuevos se
  agregan con `ALTER TABLE` y las versiones viejas los ignoran al sincronizar. Lo que tiene que ser igual en todos
  los equipos usa uuid fijo (`col-ganancia`, `anul-<op>-<producto>`). Si un cambio obliga a actualizar la PC y el
  celular juntos, decirlo en NOVEDADES.
- **Los dos núcleos tienen que dar lo mismo.** `nucleo/` (C++) y `movil-android/.../nucleo` (Kotlin) calculan
  precios, redondeos (como `std::round`) y búsquedas igual. Un arreglo en uno va también en el otro, con su prueba.
  En los regex de Kotlin, `[0-9]` y no `\d`.
- `comun/` (comun-qt) y `comun-android/` vienen por `git subtree`: **no se editan acá**. Se cambian en
  `../comun-qt` o `../comun-android` y se traen con `git subtree pull`.
- `escritorio/*.ui` son de Qt Designer: se editan respetando su XML. Si renombrás un widget, cambialo también en el `.cpp`.
- La versión está en `CMakeLists.txt` (`project(... VERSION)`) y en `packaging/PKGBUILD`, y tienen que coincidir. El
  APK la toma del `CMakeLists.txt`.

## Versiones y publicación
- `NOVEDADES.md`: una sección por versión, escrita para la familia y sin jerga. Lo técnico va con `[Sebastián]`,
  que solo aparece en sus equipos.
- Commits en español, con la versión adelante cuando corresponde (`2.12.0: …`, `movil-android: …`).
- Publicar se hace siempre con la skill `publicar`, y solo con el OK de Sebastián. Desde la PC: commit y
  `git push` a `origin` (el servidor). Nunca push a GitHub desde acá.
