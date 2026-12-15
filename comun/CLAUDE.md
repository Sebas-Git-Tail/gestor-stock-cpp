# comun-qt

Código C++ / Qt 6 que comparten las apps de Sebastián: descargas (yt-dlp, pistas), red (HTTP, `servidor.json`,
actualizaciones), sincronización cifrada PC ↔ celular, catálogo y actualizador de apps, novedades e informe de
fallas, y el tema de la interfaz (Widgets y QML). La tabla de carpetas y quién usa cada una está en `LEEME.md`.

## Compilar y probar
```bash
cmake -S . -B build -G Ninja -DCOMUN_PRUEBAS=ON && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```
`COMUN_PRUEBAS` prende todos los módulos. Cada módulo se prende por separado con `COMUN_DESCARGAS`, `COMUN_RED`,
`COMUN_SINC`, `COMUN_APPS`, `COMUN_UI`, `COMUN_UI_QML`… (ver `CMakeLists.txt`).

## Reglas
- **Lo usan casi todas las apps**: Arch-Linux-Manager, Android-Manager, Windows-Manager, gestor-stock-cpp,
  ingresos-gastos, Bodrio y Carina. Antes de cambiar una función pública, buscar quién la usa en
  `~/Repo/Proyectos/*/comun/`, y no romper la compatibilidad si se puede evitar.
- **El protocolo de `sinc/` tiene que seguir igual al de `comun-android`** (Kotlin): `tst_sinc` y `tst_cripto` de
  acá, y `CruzadaTest`/`CriptoTest` de comun-android. Un cambio en el protocolo o la criptografía se hace en los dos
  repos a la vez, y tienen que pasar las pruebas de los dos lados.
- `terceros/monocypher/` es código de terceros (Monocypher 4.0.2): no se edita.
- Se trabaja solo acá. Las apps lo traen con `git subtree pull` a su `comun/` (en el servidor:
  `~/Repo/Scripts/actualizar-comun.sh [apps…]`). Nunca se edita la copia `comun/` de una app.
- Textos en español rioplatense, sin jerga. El tema es oscuro, con los colores del sitio.

## Commits y publicación
- Commits en español, con el módulo adelante (`soporte: …`, `ui: …`).
- Desde la PC: commit y `git push` a `origin` (el servidor). Nunca push a GitHub desde acá: de eso se encarga el
  servidor, y solo con el OK de Sebastián.
