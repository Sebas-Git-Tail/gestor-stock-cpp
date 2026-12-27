# Novedades del Gestor de Stock

Lo que cambió en cada versión (la PC y el celular). La app lo muestra la primera vez que se abre una versión
nueva y siempre desde «Novedades» en el menú. Los cambios marcados [Sebastián] solo aparecen en sus equipos.

## 2.20.0 (27/12/2026)
- Nuevo: cada producto puede tener su foto. En el celular, abrí el producto y tocá «Sacar foto» o «De la galería», y después
  «Guardar». En la PC, editá el producto y tocá «Elegir foto…», abajo de las notas.
- En el celular, la foto aparece en la lista, al lado de la cantidad. En la PC se ve al dejar el mouse quieto sobre el nombre.
- Tocando la foto en el producto se ve en grande. Con «Quitar» se saca.
- Las fotos pasan solas de un equipo al otro al sincronizar. Para eso, la PC y el celular tienen que tener esta versión. Se
  pueden actualizar en cualquier orden: las que saques antes llegan después.
- Se guarda una copia chica de cada foto, sin la ubicación.
- [Sebastián] Tabla nueva `fotos` en la misma base; el esquema sigue en 4 y las versiones anteriores la dejan como está. Son
  JPG de 800 px como mucho, de unos 50 a 100 KB. Van hasta 6 MB de fotos por mensaje: si hay más de 200 nuevas de golpe, el
  resto llega en la sincronización siguiente. Con unas 300 fotos la base pasa los 25 MB y Google deja de respaldar la app del
  celular; las copias de la PC las llevan todas. Las copias diarias del celular ya no van al respaldo de Google.

## 2.19.0 (27/12/2026)
- Nuevo: «Rescatar lo que vence» (en la PC y en el celular, en el menú y en los avisos). Muestra lo que está por vencer,
  cuántos quedarían sin vender al ritmo de ahora y cuánta plata hay en juego.
- A cada uno le sugiere un precio de oferta: cuanto menos falta para que venza, más baja, pero nunca menos de lo que costó.
- Para eso hay que saber el costo. Si no lo cargaste, escribí ahí mismo cuánto le sumás en general (por ejemplo, 30 %) y lo
  calcula aproximado. Se escribe una sola vez en cada equipo.
- No cambia ningún precio. Para hacer la oferta, corregí el precio al cargar la venta.
- Solo aparecen los productos que tienen cargado el vencimiento.
- La PC y el celular se pueden actualizar por separado.
- [Sebastián] Sin cambios en el esquema ni en la sincronización. El porcentaje queda en `config` (`ganancia_habitual`), solo
  en ese equipo. En las pruebas de GitHub ahora se instala `noto-fonts`: sin letras fallaba una desde la 2.17.0.

## 2.18.0 (27/12/2026)
- Nuevo: «Cambiar precios» (en la PC y en el celular, en el menú). Sube o baja un porcentaje los precios de un proveedor,
  de una categoría o de todos, sin entrar producto por producto.
- Antes de cambiar nada muestra cómo queda cada precio. A los que no quieras cambiar, sacales la tilde.
- Los precios nuevos quedan redondeados a $ 100. También se puede elegir otro redondeo, o ninguno.
- Si te equivocaste, «Deshacer el último cambio» vuelve a los precios de antes. Los que hayas cambiado después quedan como
  están. Se deshace en el mismo equipo donde se hizo.
- Las ventas ya anotadas no cambian.
- Los productos con dos proveedores, como «Juan/Pedro», aparecen con el primero y al lado dice el otro.
- La PC y el celular se pueden actualizar por separado.
- [Sebastián] Sin cambios en el esquema ni en la sincronización: los precios viajan como cualquier producto editado. Lo que
  hace falta para deshacer queda en `config` (`cambio_precios`), solo en ese equipo.

## 2.17.0 (27/12/2026)
- Nuevo: «Cierre de caja» (en la PC, arriba; en el celular, en el menú). Dice cuánto efectivo tendría que haber según lo
  que se cobró, escribís cuánto hay y queda anotado si está justo, sobra o falta.
- Se cuentan las ventas en efectivo desde el último cierre, y las pendientes el día que las pagan. Si anulás una venta
  en efectivo que ya habías contado, esa plata se resta.
- Si dejás cambio en la caja o sacaste plata para pagar algo, anotalo ahí mismo. Lo que queda pasa solo al cierre siguiente.
- Las ventas sin medio de pago no se cuentan, y avisa cuántas son.
- Los cierres anteriores quedan en una lista. Si te equivocaste en uno, se puede borrar: las ventas no cambian.
- La PC y el celular se pueden actualizar por separado. Para ver los cierres en los dos, tienen que tener los dos esta versión.
- [Sebastián] Tabla nueva `cierres_caja` y fila «caja» en la sincronización; el esquema sigue en 4 y las versiones
  anteriores la ignoran. El equipo que se actualiza después pide los cierres que se perdió y llegan en la misma sincronización.

## 2.16.0 (27/12/2026)
- Nuevo: «Qué comprar» (en la PC, arriba; en el celular, en el menú). Mira cuánto se vendió de cada producto en las
  últimas 8 semanas y cuánto queda, y arma el pedido de cada proveedor.
- Se elige para cuánto tiempo tiene que alcanzar (de 1 semana a 2 meses) y se pueden corregir las cantidades.
- En la PC, «Copiar pedido» lo deja listo para pegar en WhatsApp. En el celular también se puede mandar directo.
- Si un producto estuvo agotado, esos días no se cuentan: no lo toma como que no se vende.
- Los productos con dos proveedores, como «Juan/Pedro», van en el pedido del primero y al lado dice el otro.
- El pedido no cambia el stock: cuando llega la mercadería, cargá la compra como siempre.
- En la PC, al pasar de modo oscuro a claro, las filas con poco stock, vencidas o por vencer cambian bien de color.
- La PC y el celular se pueden actualizar por separado.
- [Sebastián] Sin cambios en la base ni en la sincronización. La cuenta: vendidas × días pedidos / días con stock (mínimo
  14), para arriba; con stock mínimo, siempre uno más que el mínimo. Arranca en 2 semanas.

## 2.15.1 (24/12/2026)
- «Nuevo producto» y «Editar producto» ahora entran en pantallas chicas aunque hayas agregado muchas columnas: los
  campos se desplazan con la rueda del mouse, y Aceptar y Cancelar quedan siempre a la vista.
- Al desplazarte, la rueda no cambia la cantidad, el stock mínimo, la fecha, la categoría ni el proveedor.
- Si falta el nombre o hay un dato mal escrito, después del aviso la ventana te lleva a ese campo.
- Solo cambia la PC: el celular sigue igual (se pueden actualizar por separado).
- [Sebastián] La ventana pedía 594 px de alto más 37 por cada columna propia: desde la quinta no entraba en 768. Lo
  encontró el robot probador. Con dos columnas propias o menos, en 1366x768 se ve igual que antes.

## 2.15.0 (24/12/2026)
- En «Pendientes» ahora se ve todo lo que se llevó cada cliente, un producto por renglón, con cantidad y precio.
- Nuevo: cobrar un solo producto. En la PC, elegilo en la lista (con Ctrl, varios) y tocá «Cobrar solo este
  producto»; en el celular, marcalo y tocá «Cobrar lo marcado». Lo demás queda pendiente, con la fecha en que se lo llevó.
- Nuevo: recargo al cobrar, por ejemplo si paga con tarjeta. Se escribe en la misma ventana del cobro, en porcentaje o
  en pesos, y muestra el total antes de confirmar.
- Si la venta tenía descuento, al cobrar un producto se le descuenta la parte que le toca.
- En el historial, la venta original queda como «Dividida al cobrar» o «Cobrada con recargo»: lo que cuenta en
  Reportes son las ventas nuevas, no se suma dos veces. El stock no cambia.
- Conviene actualizar la PC y el celular. Si uno queda con la 2.14, los importes y el stock le quedan bien igual,
  pero ahí la venta original figura como anulada.
- [Sebastián] La venta U se anula y la reemplazan «div-U-<clave>-c» (cobrado) y «div-U-<clave>-p» (lo que falta): sin
  columnas ni campos nuevos en la sincronización. Si se cobró distinto en los dos lados antes de sincronizar, vale una
  sola división (la de clave más chica) y la otra se anula: el stock no se duplica, pero lo cobrado en la que pierde
  vuelve a figurar pendiente. Si en un lado se tocó «Devolvió» y en el otro se cobró una parte o con recargo, vale el
  cobro: hay que anular a mano las ventas nuevas.

## 2.14.0 (22/12/2026)
- Nuevo: vender y cobrar después. Al hacer la venta, marcá «Queda pendiente de cobro» y poné el cliente: los
  productos bajan del stock en el momento, pero el importe no suma todavía.
- Cuando te paguen, entrá a «Pendientes» (arriba en la PC, en el menú del celular): están agrupados por cliente, con
  lo que debe cada uno. Tocá «Cobrar», elegí cómo te pagó y listo: suma en Reportes ese día.
- Se puede cobrar todo lo de un cliente junto o una sola de sus ventas. Si devuelve los productos, «Anular» los
  vuelve al stock. El precio que queda es el del día en que se los llevó.
- Al escribir el cliente, aparecen los que ya usaste, para elegirlo sin volver a escribirlo.
- Importante: actualizá la PC y el celular. Si uno queda con la versión anterior, ese cuenta las ventas pendientes
  como si ya estuvieran cobradas (el stock queda bien en los dos) hasta que lo actualices y sincronices.
- [Sebastián] Columnas pendiente y cobrada en operaciones (ALTER TABLE, esquema 4) y campos «pend» y «cob» en la
  sincronización. Si se cobra en los dos lados antes de sincronizar, vale el primer cobro. Al actualizarse, cada
  equipo vuelve a mandar una vez las ventas con cliente, para completar las pendientes que recibió con la versión vieja.

## 2.13.3 (22/12/2026)
- La ventana de la venta vuelve al tamaño de siempre: en pantallas chicas tapaba casi todo. La columna «Producto»
  sigue siendo ancha, porque el lugar sale de achicar un poco las otras.
- Solo cambia la PC: el celular sigue igual (se pueden actualizar por separado).

## 2.13.2 (22/12/2026)
- En la venta, la columna «Producto» es el doble de ancha, para que los nombres largos se lean enteros, y ya no
  está la de vencimiento.
- Si el producto que vas a vender está vencido o por vencer, lo dice delante del nombre, en color. En la compra,
  la columna de vencimiento sigue como siempre.
- Solo cambia la PC: el celular sigue igual (se pueden actualizar por separado).

## 2.13.1 (15/12/2026)
- Las notas de cada producto se ven al dejar el mouse quieto sobre cualquier parte de su fila, no solo sobre el
  nombre. También en la venta, en la compra y en la lista del buscador.
- En la venta, el precio ya no tiene las flechitas de subir y bajar. Se puede seguir cambiando: se escribe.
- En «Enviar informe de fallas», el texto baja de renglón solo y se lee completo.
- Solo cambia la PC: el celular sigue igual (se pueden actualizar por separado).
- [Sebastián] El cuadro del informe es DialogoInforme (comun-qt) en lugar de QInputDialog::getMultiLineText.

## 2.13.0 (05/12/2026)
- Celular: la app es nueva por dentro. Se ve y se usa igual, con los mismos productos, ventas e historial, y
  sigue sincronizando con la PC como siempre: se actualiza encima sin perder nada.
- Celular: el teclado anda como en cualquier app: se abre al primer toque, no se come letras y la pantalla se
  acomoda sola para que se vea lo que escribís.
- Celular: la primera vez que uses el lector de códigos puede pedir bajar un componente de Google.
- Celular: la app ocupa muchísimo menos: el instalador baja de unos 68 MB a 4 MB.
- Solo cambia el celular: la PC sigue igual (se pueden actualizar por separado).
- [Sebastián] movil-android/: Kotlin + Compose, sin Qt. Núcleo Stock y sincronización v2 en Kotlin
  (comun-android, probada contra el servidor C++), misma base files/stock.db y mismo paquete y firma. La PC
  sigue en C++. publicar.sh compila el celular con movil-android/compilar-apk.sh (Gradle).

## 2.12.0 (03/12/2026)
- Historial: los días se ven en español («jue 03/12/2026»), como en Reportes.
- Historial: el medio de pago (efectivo, transferencia, tarjeta…) tiene su propia columna, «Pago». Las ventas
  en las que no se eligió dicen «Sin indicar».
- En la venta, si no elegiste el medio de pago, al confirmar te lo recuerda. Podés elegirlo o confirmar igual.
- Arreglado: en la venta, escribir un producto en el buscador (o leerlo con el lector de códigos) y apretar
  Enter confirmaba la venta enseguida, sin dejar agregar más productos ni elegir el medio de pago. Ahora el Enter
  solo agrega el producto; la venta se confirma con el botón.
- En la venta, al dejar el mouse sobre un producto se ven también sus notas.
- Recordá: las notas de cada producto se pueden ver en la tabla con ☰ → «Columnas de la tabla…» → «Notas».
- [Sebastián] Solo cambia la PC: el celular sigue igual y la base no cambia (se puede actualizar sin el celular).
  Historial: fechaTexto usa QLocale() (QDateTime::toString(formato) siempre es en inglés); columna ColPago
  nueva, así que Detalle/Total/Estado se corren un lugar. DialogoOperacion::keyPressEvent frena el Enter que el
  QLineEdit del buscador dejaba pasar a QDialog (botón por defecto = Confirmar).

## 2.11.0 (27/11/2026)
- En la venta, además del descuento, se puede cargar un recargo (por ejemplo, por pagar con tarjeta).
- El descuento y el recargo se pueden poner en pesos o en porcentaje. El porcentaje se calcula sobre el subtotal
  y la cuenta se ve antes de confirmar.
- El historial muestra el recargo de cada venta, y los reportes lo tienen en cuenta.
- Celular: si el descuento es mayor que el total, lo avisa y no deja confirmar.
- Actualizá la PC y el celular juntos: con una versión anterior el total de la venta queda bien, pero no se ve
  el recargo y los reportes por producto salen mal en las ventas que lo tienen.
- [Sebastián] Columna nueva operaciones.recargo (ALTER TABLE, user_version sigue en 4) y campo opcional «rec» en
  «op». Los porcentajes se pasan a pesos al registrar (montoEnPesos en modelos.h); reportes: factor
  total / (total + descuento − recargo).

## 2.10.0 (26/11/2026)
- Historial de ventas y compras (botón «Historial» en la PC, en el menú del celular): cada una con su fecha y lo
  que llevó; se puede filtrar por ventas o compras y por fechas.
- Anular una venta o una compra (sirve para una devolución): el stock vuelve a como estaba y los reportes ya no
  la cuentan. No se borra: queda en el historial como «anulada».
- En la venta se puede anotar el medio de pago, el cliente y un descuento (todo opcional).
- Si el lector de códigos (en la PC) o el escáner (en el celular) lee un código que no tiene ningún producto,
  ofrece «Crear producto con este código».
- Celular: «Copia de seguridad» y «Exportar CSV» en el menú, y «Deshacer» al eliminar un producto.
- Celular: en Reportes se pueden elegir las fechas Desde y Hasta, como en la PC.
- Copia automática de los datos una vez por día (quedan las últimas 7), en la PC y en el celular.
- Actualizá la PC y el celular juntos: con una versión anterior el stock queda bien, pero esa versión no ve las
  anulaciones ni los datos nuevos de la venta.
- [Sebastián] Las columnas nuevas de operaciones (anulada, medio_pago, cliente, descuento) se agregan con ALTER
  TABLE sin cambiar user_version (sigue en 4), así la 2.9.x abre la base. Viajan como campos opcionales de «op»
  (anul, mp, cli, desc); la devolución de stock viaja como ajustes con uuid fijo «anul-<op>-<producto>», así una
  anulación hecha en los dos lados no se duplica. Copias diarias: backups/automatica_AAAA-MM-DD.db.
- [Sebastián] Eliminar en la PC ya no se demora en memoria: borra enseguida y «Deshacer» usa Stock::restaurar.

## 2.9.1 (25/11/2026)
- Celular: ahora necesita Android 11 o más nuevo, como las otras apps. No cambia nada más.

## 2.9.0 (21/11/2026)
- Novedades: la primera vez que abrís una versión nueva te cuenta qué cambió. Siempre están en el menú, en
  «Novedades».
- Si la app se cierra por una falla, manda un informe a Sebastián (sin tus productos ni tus ventas) para que
  la pueda arreglar. Si algo anda mal, también podés mandarlo a mano desde Novedades y contar qué pasó.

## 2.8.0 (18/11/2026)
- Modo claro y oscuro con un botón (se recuerda).

## 2.7.0 (18/11/2026)
- Celular: el menú se abre con las 3 rayitas, que muestran un puntito cuando hay una versión nueva.

## 2.6.0 (17/11/2026)
- Interfaz nueva, igual en todas las apps.
- Al eliminar un producto aparece «Deshacer» por unos segundos.
