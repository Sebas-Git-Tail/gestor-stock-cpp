# Gestor de Stock

**Inventory and sales for a small shop — a Qt 6 desktop app and an Android app that sync with each other, with no cloud and no accounts.**

[English](#english) · [Español](#español)

![Main window with products, low-stock and expiry warnings](docs/captura.png)

*The screenshot uses made-up demo data.*

## English

Built for a real health-food shop that sells the same product in several sizes and prices, and needs to know what is running low or about to expire. It runs every day at the counter on a PC, with a phone as a second register.

### Features
- **Products** with several sizes/prices each, stock, minimum stock, supplier, expiry date and notes. Custom columns (text, number or date) that can be renamed, hidden and reordered.
- **Sales and purchases** of several products at once, with subtotals and total. All or nothing: if one item is short on stock, nothing is changed. Optional payment method, customer and discount.
- **Search that forgives**: ignores case and accents (`azucar` finds `AZÚCAR`) and understands prices: `4000`, `2000-5000`, `<3000`, `avena 1800`.
- **Warnings** for low stock, expired and soon-to-expire products.
- **Reports**: sales, purchases and estimated profit by day, week, month, year or date range; best sellers.
- **What to buy**: from weekly sales and what is left, it builds an order for each supplier, ready to send over WhatsApp.
- **Cash count**: at closing time it tells how much cash there should be, you type how much there is, and the difference is kept.
- **Product photos**: taken with the phone, they show up on the PC too.
- **History** of every sale and purchase, with returns (an undo that keeps the record).
- **Barcodes**: a USB scanner on the PC; the phone camera on Android.
- **Excel import**, CSV export, copy/paste rows to and from spreadsheets, daily automatic backups.
- **PC ↔ phone sync** over the local network (or Tailscale). Pairing uses a one-time 6-digit code with a PAKE (CPace), and all traffic is encrypted with XChaCha20-Poly1305. Stock is reconciled by adding up movements, so selling on one device and buying on the other before syncing never overwrites anything.

### Tech
| Part | Stack |
|---|---|
| Desktop | C++17, Qt 6 Widgets (screens in Qt Designer), SQLite |
| Android | Kotlin, Jetpack Compose, SQLite (minSdk 30) |
| Sync | Shared library [comun-qt](https://github.com/Sebas-Git-Tail/comun-qt) on the PC and a Kotlin port on Android; Monocypher for the crypto |
| Tests | 6 QtTest suites on the PC, JVM tests on Android, and a cross test that syncs the Kotlin core against the real C++ server |
| CI | GitHub Actions builds and runs the tests on every push |

Both cores (C++ and Kotlin) compute prices, rounding and search exactly the same way, and the database stays readable by older versions (new fields are added without changing the schema version).

### Install
- **Arch Linux:** download `gestor-stock-*.pkg.tar.zst` from [Releases](../../releases/latest) and run `sudo pacman -U gestor-stock-*.pkg.tar.zst`.
- **Android 11+:** install `gestor-stock-movil-*.apk` from [Releases](../../releases/latest).

### Build from source
```bash
sudo pacman -S cmake ninja qt6-base
cmake -S . -B build -G Ninja && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
./build/escritorio/gestor-stock
```
Android: `movil-android/compilar-apk.sh` (needs JDK 17 and the Android SDK).

### License
[GPL-3.0](LICENSE). You can use, study, change and share it; if you distribute a modified version, its source must be available under the same license. [Monocypher](comun/terceros/monocypher/LICENCE.md) keeps its own license (BSD-2-Clause or CC0).

---

## Español

**Inventario y ventas para un comercio: una app de escritorio en Qt 6 y una app de Android que se sincronizan entre sí, sin nube ni cuentas.**

La hice para una dietética real, que vende el mismo producto en varios tamaños y precios y necesita saber qué se está terminando o por vencer. Se usa todos los días en el mostrador, con la PC y el celular como segunda caja.

### Qué hace
- **Productos** con varias presentaciones y precios, stock, stock mínimo, proveedor, vencimiento y notas. Columnas propias (texto, número o fecha) que se renombran, ocultan y ordenan.
- **Ventas y compras** de varios productos a la vez, con subtotales y total. Todo o nada: si falta stock de uno, no se toca ninguno. Medio de pago, cliente y descuento opcionales.
- **Buscador que perdona**: ignora mayúsculas y tildes (`azucar` encuentra `AZÚCAR`) y entiende precios: `4000`, `2000-5000`, `<3000`, `avena 1800`.
- **Avisos** de stock bajo, vencidos y por vencer.
- **Reportes**: ventas, compras y ganancia estimada por día, semana, mes, año o entre fechas; lo más vendido.
- **Qué comprar**: según lo que se vende por semana y lo que queda, arma el pedido de cada proveedor listo para mandar por WhatsApp.
- **Cierre de caja**: dice cuánto efectivo tendría que haber, escribís cuánto hay y queda anotada la diferencia.
- **Cambiar precios**: sube o baja un porcentaje los de un proveedor o una categoría, con redondeo, viendo antes cómo queda cada uno. Se puede deshacer.
- **Rescatar lo que vence**: cuánta plata hay en juego en lo que está por vencer y a cuánto ofrecerlo sin bajar del costo.
- **Foto de cada producto**: se saca con el celular y aparece también en la PC.
- **Ventas pendientes de cobro**: el cliente se lleva los productos y paga después. Baja el stock en el momento y suma en los reportes el día que se cobra.
- **Historial** de cada venta y compra, con devoluciones (se anulan sin borrar el registro).
- **Códigos de barras**: lector USB en la PC y cámara en el celular.
- **Importar desde Excel**, exportar a CSV, copiar y pegar renglones con planillas, copia de seguridad automática todos los días.
- **Sincronización PC ↔ celular** por la red de la casa (o Tailscale). Se emparejan una vez con un código de 6 números (CPace) y todo viaja cifrado con XChaCha20-Poly1305. El stock se concilia sumando movimientos: vender en un lado y comprar en el otro antes de sincronizar no se pisa.

### Tecnología
| Parte | Con qué |
|---|---|
| Escritorio | C++17, Qt 6 Widgets (pantallas en Qt Designer), SQLite |
| Android | Kotlin, Jetpack Compose, SQLite (Android 11 o más) |
| Sincronización | Biblioteca propia [comun-qt](https://github.com/Sebas-Git-Tail/comun-qt) en la PC y su versión en Kotlin en el celular; Monocypher para el cifrado |
| Pruebas | 6 suites de QtTest en la PC, pruebas JVM en Android y una prueba cruzada que sincroniza el núcleo Kotlin contra el servidor C++ real |
| CI | GitHub Actions compila y corre las pruebas en cada push |

Los dos núcleos (C++ y Kotlin) calculan precios, redondeos y búsquedas exactamente igual, y la base se sigue abriendo con versiones anteriores (los campos nuevos se agregan sin cambiar la versión del esquema).

### Instalar
- **Arch Linux:** bajá `gestor-stock-*.pkg.tar.zst` de [Releases](../../releases/latest) y corré `sudo pacman -U gestor-stock-*.pkg.tar.zst`.
- **Android 11 o más:** instalá `gestor-stock-movil-*.apk` desde [Releases](../../releases/latest).

### Compilar
```bash
sudo pacman -S cmake ninja qt6-base
cmake -S . -B build -G Ninja && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
./build/escritorio/gestor-stock
```
Android: `movil-android/compilar-apk.sh` (necesita JDK 17 y el SDK de Android).

*La captura usa datos de ejemplo inventados.*

### Licencia
[GPL-3.0](LICENSE). Se puede usar, estudiar, cambiar y compartir; quien distribuya una versión modificada tiene que dar también su código, con la misma licencia. [Monocypher](comun/terceros/monocypher/LICENCE.md) conserva la suya (BSD-2-Clause o CC0).
