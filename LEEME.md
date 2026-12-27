# Gestor de Stock — versión C++ / Qt6

Port a C++ del gestor de stock en Python, más lo pedido en *Actualizar Gestor Stock.md*.
Usa **la misma base de datos** (`~/.local/share/gestor-stock/stock.db`): se abre directo, sin perder nada.

## Construir y probar
```bash
sudo pacman -S cmake ninja qt6-base          # una sola vez (zlib ya viene con el sistema)
cmake -S . -B build -G Ninja
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure    # pruebas
./build/gestor-stock                                                   # ejecutar
```

## Instalar como paquete de Arch
```bash
cd packaging && makepkg -si
```
Poné tu `Logo.svg` en `data/` antes de construir (el `.desktop` usa `Icon=Logo`).

## Qué se agregó
| Pedido | Cómo quedó |
|---|---|
| Producto con su stock, precio y vencimiento | Se ven en la tabla y en cada línea de la compra. En la venta no está la columna de vencimiento: si está vencido o por vencer, lo dice delante del nombre (2.13.2) |
| Venta y compra al seleccionar productos | Botones **Venta…** y **Compra…** (o clic derecho). Se pueden elegir varios productos |
| Venta: baja el stock y suma el importe | Cada producto lleva su presentación/precio y cantidad; muestra subtotales y el **Total**. Todo o nada: si falta stock de uno, no se toca ninguno |
| Compra: sube el stock | Solo cantidades |
| Buscador que no vuelve al principio | Al terminar la búsqueda queda en lo elegido (o donde estaba); al cerrar y abrir también |
| Buscar por precio | `4000` · `2000-5000` · `<3000` · `>=2000` · `$ 1.500`; se puede mezclar con texto (`avena 1800`) |

Además: la búsqueda ignora mayúsculas y tildes (`azucar` encuentra `AZÚCAR`), y cada venta/compra queda
guardada en la base (tablas `operaciones` y `operacion_items`) con fecha y total.

## Versión 2.10.0
| Pedido | Cómo quedó |
|---|---|
| Qué comprar (2.16.0) | Botón **Qué comprar** (PC) / menú → Qué comprar (celular): el pedido de cada proveedor, para copiar o mandar. `Stock::queComprar(semanas)`: ventas de las últimas 8 semanas contando solo los días con stock (reconstruidos deshaciendo los movimientos), y el stock mínimo como piso. «A/B» va con A si A existe solo. No guarda nada en la base |
| Cierre de caja (2.17.0) | Botón **Cierre de caja** (PC) / menú → Cierre de caja (celular). `Stock::movimientoCaja(desde, hasta)`: lo cobrado en «Efectivo» en ese período (las pendientes, cuando se cobran), menos lo anulado en el período que se había cobrado antes. Tendría que haber = había + cobrado − salió; la diferencia se guarda en `cierres_caja` y lo que queda es el inicio del siguiente. Si después llegan ventas de un período cerrado, lo anotado no cambia y se avisa cuánto da ahora |
| Cambiar precios (2.18.0) | Menú ☰ → Cambiar precios (PC) / menú → Cambiar precios (celular): un porcentaje para los de un proveedor, una categoría o todos. `precioNuevo(precio, porcentaje, redondeo)`: al múltiplo más cercano ($ 100 si no se elige otro); un aumento nunca baja el precio, una baja nunca lo sube y ninguno queda en 0. `Stock::cambiarPrecios` es todo o nada: si un precio ya no es el que se mostró, no cambia ninguno. `Stock::deshacerCambioPrecios` vuelve el último cambio hecho en ese equipo (guardado en `config`, no se sincroniza), menos los que se tocaron después |
| Rescatar lo que vence (2.19.0) | Menú ☰ → Rescatar lo que vence (PC) / menú → Rescatar lo que vence (celular), y un botón en los avisos. `Stock::porVencer(dias)`: cuántos sobrarían al ritmo de venta de «Qué comprar» (`RitmoVentas`), la plata en juego y la oferta. `ofertaSugerida(precio, costo, dias)`: la última semana, al costo; hasta 15 días, resigna dos tercios de la ganancia; hasta 30, la mitad; más, un tercio; redondea para arriba a $ 100 (o $ 50 o $ 10 si no entra) y nunca baja del costo. El costo sale de la «Ganancia %», de las compras (el promedio o la última, lo que sea más caro) o de `Stock::gananciaHabitual` (guardada en `config`, no se sincroniza). No cambia precios: si se bajara el del producto, el costo calculado con un porcentaje bajaría también |
| Foto del producto (2.20.0) | En el celular, arriba del producto: sacarla (con la app de la cámara, sin pedir permiso) o elegirla de la galería. En la PC, «Elegir foto…» al editar; en la tabla se ve con el mouse sobre el nombre. Se guarda un JPG de hasta 800 px, derecho y sin los datos de la cámara (`Fotos.achicar` / `achicarFoto`), en la tabla `fotos` (uuid `foto-<uuid del producto>`; el esquema sigue en 4). `Stock::foto`, `fijarFoto` y `conFoto`. Al sincronizar van hasta 6 MB de fotos por mensaje (`FOTOS_POR_MENSAJE`); de las demás viaja solo la noticia (`falta = 1`) y el que la recibe las pide con una fila `fpide`, en la misma sincronización (hasta 4 vueltas) o en la próxima. El equipo que se actualiza después pide las que se perdió, como con los cierres de caja (`pedirLoAnterior`) |
| Ventas pendientes de cobro (2.14.0) | «Queda pendiente de cobro» en la venta; se cobran en el botón **Pendientes** (PC) / menú → Pendientes de cobro (celular), por cliente. Columnas `pendiente` y `cobrada` de `operaciones` con ALTER TABLE (el esquema sigue en 4); los reportes cuentan la venta el día de `cobrada`. Desde la 2.15.0 se puede cobrar solo algunos productos y con recargo: la venta se anula y la reemplazan `div-<uuid>-<clave>-c` (cobrado) y `-p` (lo que falta); ver `Stock::cobrar` y `resolverDivisiones` |
| Historial de operaciones | Botón **Historial** (PC) / menú → Historial de ventas y compras (celular): lista por fecha con el detalle, filtro por tipo y fechas (`Stock::operaciones(FiltroOperaciones)`) |
| Anular (devoluciones) | `Stock::anularOperacion`: ajustes inversos en una transacción (uuid fijo `anul-<op>-<producto>`) y la venta/compra queda con `anulada`; no se borra y los reportes no la cuentan. Una compra no se anula si el stock quedaría negativo |
| Medio de pago, cliente y descuento | Opcionales en la venta. Columnas nuevas de `operaciones` agregadas con ALTER TABLE **sin cambiar el esquema** (sigue en 4): la 2.9.x abre la base y, al sincronizar, ignora los campos nuevos (`anul`, `mp`, `cli`, `desc`) pero recibe los ajustes de stock |
| Deshacer al eliminar | El núcleo borra (borrado lógico, sincroniza) y `Stock::restaurar(producto)` lo trae de vuelta con sus datos; lo usan la PC y el celular |
| Código que no existe | Lector USB (Enter en el buscador de la PC) o escáner del celular: «Crear producto con este código» |
| Celular | Copia de seguridad y exportar CSV (el mismo CSV que la PC, `csvDeProductos` en `nucleo/util`), Reportes con Desde/Hasta |
| Copia automática | `Stock::copiaDiaria`: `backups/automatica_AAAA-MM-DD.db`, quedan las últimas 7 (las copias a mano no se tocan) |

## Versión 2.4.0
| Pedido | Cómo quedó |
|---|---|
| Calendario de vencimientos que empiece el domingo (2.3.1) | El vencimiento y las fechas Desde/Hasta de Reportes empiezan el domingo |
| Poner el porcentaje de ganancia al editar el producto | Campo **Ganancia %** al editar (PC y celular): cuánto se le suma al costo (con 30, lo que cuesta $100 se vende a $130). Reportes calcula la ganancia de lo vendido con ese porcentaje; si el producto no lo tiene, usa el costo de las compras como antes |

«Ganancia %» es una columna propia de números con uuid fijo `col-ganancia`: por eso la 2.3.x también la muestra y la sincroniza sin perderla. Arranca oculta en la tabla (se puede mostrar desde Columnas). Si se elimina, no vuelve sola.

## Versión 2.3.0
| Pedido | Cómo quedó |
|---|---|
| Reportes | ☰ → **Reportes y avisos…** (en el celular: Opciones → Reportes y avisos): ventas, compras y **ganancia estimada** de hoy, la semana, el mes, el mes anterior, el año o las fechas que elijas; lo **más vendido**, ventas **por mes** y **por día** |
| Ganancia | En la **compra** se puede cargar el **costo** de cada uno (opcional). La ganancia es lo vendido menos lo que costó, con el costo promedio de las compras de cada producto. Si algo se vendió sin costo cargado, se avisa y no entra en la cuenta |
| Avisos de stock bajo y vencimientos | Arriba de la tabla (y arriba de la lista en el celular) aparece «⚠ 2 con poco stock · 1 por vencer · Ver» cuando un producto está en su **stock mínimo** o por debajo, está **vencido** o **vence en 30 días** (si queda alguno) |
| Código de barras en el celular | Botón **Escanear** arriba (busca el producto) y en la venta/compra (lo agrega directo). Usa el lector de Google Play Services: no pide permiso de cámara; la primera vez lo baja (hace falta internet). En la PC, un lector USB escribe el código en el buscador como si fuera un teclado |
| Sincronización cifrada | El emparejamiento ya no deja adivinar el código escuchando la red y todo viaja **cifrado**. **Hay que emparejar de nuevo una vez** el celular con la PC (el celular lo avisa): Opciones → Sincronizar con la PC → Olvidar esta PC, y emparejar con un código nuevo. Actualizar **los dos** (PC y celular) |

## Versión 2.2.1
| Pedido | Cómo quedó |
|---|---|
| En venta/compra, el buscador mostraba nombre y categoría: con varios tamaños había que probar hasta acertar | Ahora muestra **nombre — presentación y precio** (`Avena — 500 g: $ 4.000 · 1 kg: $ 7.500  (stock 5)`), en la PC y en el celular. La categoría se sigue pudiendo buscar |

## Versión 2.2.0
| Pedido | Cómo quedó |
|---|---|
| Columnas y filas editables | **Columnas de la tabla…** (menú ☰) o clic derecho sobre un título: agregar columnas propias (texto, número o fecha), renombrar, ocultar, ordenar (también arrastrando los títulos) y eliminar. Nombre, Precios y Cantidad no se pueden eliminar; las demás del programa se quitan y se pueden volver a poner con sus datos. Las filas (productos) se agregan, editan y eliminan como siempre |
| Versión para Android | App del celular (`movil/`): buscar, agregar, editar y eliminar productos, administrar columnas, registrar ventas y compras |
| Sincronización PC ↔ celular | ☰ → **Sincronizar con el celular…** en la PC y, en el celular, Opciones → Sincronizar con la PC. Se emparejan una vez con un código de 6 números. Las cantidades se concilian **sumando los movimientos** (ventas, compras y correcciones), así que vender en un lado y comprar en el otro antes de sincronizar no se pisa |

La base se actualiza sola la primera vez (queda una copia en `backups/`). **Ya no se puede abrir con la 2.1.0.**

### Android
Desde la 2.13.0 la app del celular es Kotlin + Compose, en `movil-android/` (la de Qt Quick está en `~/Repo/Legacy/gestor-stock/codigo-movil-qt` del servidor):
```bash
movil-android/compilar-apk.sh      # pruebas JVM + APK firmado en Salida/ (la clave queda en ~/.android/gestor-stock.keystore: guardá una copia)
```

## Versión 2.1.0
| Pedido | Cómo quedó |
|---|---|
| Error: en la venta, a veces la cantidad arrancaba en 2 | Corregido. Pasaba al elegir el producto de la lista del buscador con las flechas y Enter: el Enter contaba dos veces. Además, al elegirlo con un **clic** entraba **otro producto** (el de esa posición en la lista completa); también corregido |
| Copiar y pegar renglones | En la tabla de productos: seleccionar renglones y **Ctrl+C** (o clic derecho → Copiar renglones). Se pegan en Excel, LibreOffice, WhatsApp, etc. **Ctrl+V** en la tabla (o clic derecho → Pegar) los agrega como productos nuevos, con una confirmación |

Al pegar:
- Lo copiado desde el mismo programa entra como **copia**: con todos los datos (también notas y todos los precios), pero con **cantidad 0**, porque es un producto nuevo.
- Texto copiado de una planilla: reconoce los títulos de las columnas en cualquier orden (`Nombre`/`Producto`, `Precio(s)`, `Cantidad`, `Código`, `Categoría`, `Proveedor`, `Vencimiento`/`Vto`, `Medida`, `Stock mín.`, `Notas`); sin títulos, usa el orden de la tabla del programa. Acá la cantidad **sí** se respeta.
- Si el código ya existe (es único), el producto pegado queda sin código.
- Los productos pegados quedan marcados en la tabla; si fue un error, se borran juntos con **Eliminar**.

## Dónde está cada cosa
| Archivo | Qué hace |
|---|---|
| `nucleo/` | El núcleo de la PC (el celular tiene su par en Kotlin: `movil-android/app/src/main/kotlin/ar/gestorstock/app/nucleo/`) |
| `nucleo/db.cpp` | SQLite: apertura, migraciones, columnas y productos |
| `nucleo/db_operaciones.cpp` | Ventas, compras, reportes y avisos |
| `nucleo/db_importacion.cpp` | Importación desde Excel y copia de seguridad |
| `nucleo/db_sinc.cpp` | Lo que se intercambia al sincronizar y los equipos emparejados |
| `nucleo/db_interno.h` | Ayudantes que comparten esos cuatro archivos |
| `nucleo/sincronizacion.h` | Puertos y nombre para la sincronización; el protocolo (cifrado) está en `comun/sinc` |
| `nucleo/util.cpp` | Precios, vencimientos y búsqueda (texto y precio) |
| `comun/` | Código compartido con otros programas ([comun-qt](https://github.com/Sebas-Git-Tail/comun-qt), traído con `git subtree`): **no editar acá**, sino en comun-qt |
| `escritorio/*.ui` | Las pantallas de la PC: **se editan en Qt Designer** y se convierten en código al compilar |
| `escritorio/ventanaprincipal.cpp` | Tabla, búsqueda, posición recordada, avisos, acciones, copiar y pegar |
| `escritorio/dialogooperacion.cpp` | Ventana de venta / compra |
| `escritorio/dialogoreportes.cpp` | Reportes y avisos |
| `escritorio/dialogohistorial.cpp` | Historial de ventas y compras (anular) |
| `escritorio/dialogopendientes.cpp` | Ventas pendientes de cobro, por cliente y producto (cobrar todo o una parte, con recargo, y anular) |
| `escritorio/dialogocompras.cpp` | Qué comprar: el pedido de cada proveedor, para copiar |
| `escritorio/dialogocaja.cpp` | Cierre de caja: la cuenta, la diferencia y los cierres anteriores |
| `escritorio/dialogoprecios.cpp` | Cambiar precios: los filtros, el antes y el después, y deshacer |
| `escritorio/dialogorescate.cpp` | Rescatar lo que vence: lo que está en juego y a cuánto ofrecerlo |
| `escritorio/fotos.cpp` | La foto del producto: achicarla, la miniatura y verla en grande |
| `escritorio/portapapeles.cpp` | Convierte renglones a texto (para otros programas) y texto a productos |
| `escritorio/xlsxlector.cpp`, `importarexcel.cpp` | Importación desde Excel (sin librerías externas) |
| `movil-android/` | La app del celular (Kotlin + Compose): `nucleo/` (base y sincronización), `ui/` (pantallas), `Escaner.kt` (lector de códigos de Google), `Fotos.kt` (achicar la foto y las miniaturas) |
| `tests/` | 6 suites de pruebas (QtTest) de la PC; las del celular están en `movil-android/app/src/test/` |

Si renombrás un widget en Designer, hay que cambiarlo también en el `.cpp` (el compilador avisa).

## Se guarda en
- Base de datos: `~/.local/share/gestor-stock/stock.db` (backups en `backups/` al lado, con una copia automática por día: quedan 7)
- Posición, tamaño de ventana, columnas y orden: `~/.config/gestor-stock/gestor-stock.conf`
