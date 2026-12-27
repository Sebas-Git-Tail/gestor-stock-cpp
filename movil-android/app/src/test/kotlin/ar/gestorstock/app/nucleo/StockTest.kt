// Las mismas pruebas que tests/tst_db.cpp de la PC (menos la importación desde Excel, que el celular no tiene).
package ar.gestorstock.app.nucleo

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.sql.DriverManager
import java.time.LocalDate

fun stockEnMemoria() = Stock(":memory:") { BdJdbc(it) }
fun stockEn(ruta: String) = Stock(ruta) { BdJdbc(it) }

fun producto(nombre: String, cantidad: Int, precios: List<Precio> = emptyList(), codigo: String = "", categoria: String = "Almacén") =
    Producto(codigo = codigo, nombre = nombre, categoria = categoria, cantidad = cantidad, precios = precios)

fun pr(presentacion: String, precio: Double) = Precio(presentacion, precio)

fun sqlCrudo(ruta: String, vararg sentencias: String) {
    DriverManager.getConnection("jdbc:sqlite:$ruta").use { c -> c.createStatement().use { s -> sentencias.forEach { s.execute(it) } } }
}

/** Una base como la dejaba la 2.1.0 (esquema 3, con «precio» de las muy viejas) y ya con ventas. */
fun crearBaseDe2_1(ruta: String) = sqlCrudo(ruta,
    "CREATE TABLE productos (id INTEGER PRIMARY KEY AUTOINCREMENT, codigo TEXT UNIQUE, nombre TEXT NOT NULL," +
        " categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0)," +
        " precio REAL NOT NULL DEFAULT 0, stock_minimo INTEGER NOT NULL DEFAULT 0, proveedor TEXT NOT NULL DEFAULT ''," +
        " vencimiento TEXT, medida_bolsa TEXT NOT NULL DEFAULT '', notas TEXT NOT NULL DEFAULT '')",
    "CREATE TABLE precios (id INTEGER PRIMARY KEY AUTOINCREMENT, producto_id INTEGER NOT NULL REFERENCES productos(id) ON DELETE CASCADE," +
        " orden INTEGER NOT NULL DEFAULT 0, presentacion TEXT NOT NULL DEFAULT '', precio REAL NOT NULL)",
    "CREATE INDEX idx_precios_producto ON precios(producto_id)",
    "CREATE TABLE operaciones (id INTEGER PRIMARY KEY AUTOINCREMENT, tipo TEXT NOT NULL CHECK (tipo IN ('venta', 'compra'))," +
        " fecha TEXT NOT NULL, total REAL NOT NULL DEFAULT 0)",
    "CREATE TABLE operacion_items (id INTEGER PRIMARY KEY AUTOINCREMENT," +
        " operacion_id INTEGER NOT NULL REFERENCES operaciones(id) ON DELETE CASCADE, producto_id INTEGER, nombre TEXT NOT NULL," +
        " presentacion TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL, precio_unitario REAL NOT NULL DEFAULT 0)",
    "CREATE INDEX idx_items_operacion ON operacion_items(operacion_id)",
    "INSERT INTO productos (id, codigo, nombre, categoria, cantidad, vencimiento) VALUES (1, 'A1', 'Avena', 'Almacén', 8, '2027-03-01')",
    "INSERT INTO productos (id, nombre, categoria, cantidad) VALUES (2, 'Harina', 'Almacén', 0)",
    "INSERT INTO productos (id, nombre, categoria, cantidad, notas) VALUES (3, 'Sal', 'Almacén', 5, 'fina')",
    "INSERT INTO precios (producto_id, orden, presentacion, precio) VALUES (1, 0, '500 g', 1900), (1, 1, '1000 g', 3500), (3, 0, '', 300)",
    "INSERT INTO operaciones (id, tipo, fecha, total) VALUES (1, 'compra', '2026-10-20T10:00:00', 0), (2, 'venta', '2026-10-25T12:30:00', 300)",
    "INSERT INTO operacion_items (operacion_id, producto_id, nombre, presentacion, cantidad, precio_unitario) VALUES" +
        " (1, 1, 'Avena', '', 5, 0), (2, 1, 'Avena', '500 g', 2, 100), (2, 99, 'Producto que se borró', '', 1, 100)",
    "PRAGMA user_version = 3",
)

fun crearBaseVieja(ruta: String, conMedida: Boolean) {
    val crear = "CREATE TABLE productos (id INTEGER PRIMARY KEY AUTOINCREMENT, codigo TEXT UNIQUE, nombre TEXT NOT NULL," +
        " categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0)," +
        " precio REAL NOT NULL DEFAULT 0, stock_minimo INTEGER NOT NULL DEFAULT 0" +
        (if (conMedida) ", proveedor TEXT NOT NULL DEFAULT '', vencimiento TEXT, peso_bolsa REAL NOT NULL DEFAULT 0, unidad TEXT NOT NULL DEFAULT 'kg'" else "") + ")"
    if (conMedida) sqlCrudo(ruta, crear,
        "INSERT INTO productos (codigo, nombre, cantidad, precio, peso_bolsa, unidad, proveedor) VALUES ('X1', 'Harina', 4, 600, 500, 'g', 'Smile')",
        "INSERT INTO productos (codigo, nombre, cantidad, precio) VALUES ('X2', 'Sal', 2, 300)")
    else sqlCrudo(ruta, crear, "INSERT INTO productos (codigo, nombre, cantidad, precio) VALUES ('X1', 'Viejo', 4, 100)")
}

class StockTest {
    // 2.20.0: lo mismo que laFotoDeCadaProducto de tst_db.cpp
    @Test fun laFotoDeCadaProducto() {
        val s = stockEnMemoria()
        val avena = s.crear(Producto(nombre = "Avena", cantidad = 1)).id
        val sal = s.crear(Producto(nombre = "Sal")).id
        fun jpg(resto: String) = byteArrayOf(-1, -40, -1) + resto.toByteArray()
        assertNull(s.foto(avena))
        val antes = s.secuencia()
        assertTrue(s.fijarFoto(avena, null).ok)                      // quitar la que no hay no es un cambio
        assertEquals(antes, s.secuencia())
        assertTrue(s.fijarFoto(avena, jpg("\u0000uno'")).ok)
        assertArrayEquals(jpg("\u0000uno'"), s.foto(avena))
        assertNull(s.foto(sal))
        val version = s.conFoto().getValue(avena)
        assertTrue(s.fijarFoto(avena, jpg("otra")).ok)
        assertArrayEquals(jpg("otra"), s.foto(avena))
        assertNotEquals(version, s.conFoto().getValue(avena))
        assertFalse(s.fijarFoto(avena, "hola".toByteArray()).ok)
        assertFalse(s.fijarFoto(avena, ByteArray(0)).ok)
        assertFalse(s.fijarFoto(avena, jpg("x".repeat(Stock.MAX_FOTO))).ok)
        assertFalse(s.fijarFoto(9999, jpg("uno")).ok)
        assertArrayEquals(jpg("otra"), s.foto(avena))
        val p = s.obtener(avena)!!
        assertTrue(s.eliminar(avena).ok)
        assertTrue(s.conFoto().isEmpty() && !s.fijarFoto(avena, jpg("uno")).ok)
        assertTrue(s.restaurar(p).ok)
        assertArrayEquals(jpg("otra"), s.foto(avena))
        assertTrue(s.fijarFoto(avena, null).ok)
        assertTrue(s.foto(avena) == null && s.conFoto().isEmpty())
        assertTrue(s.fijarFoto(avena, jpg("uno")).ok)
        assertArrayEquals(jpg("uno"), s.foto(avena))
    }

    @get:Rule val dir = TemporaryFolder()

    private fun Stock.ganancia() = columnas().firstOrNull { it.uuid == UUID_COLUMNA_GANANCIA }
    private val hoy get() = LocalDate.now()

    // ---------------------------------------------------------------- productos
    @Test fun crearYListar() {
        val s = stockEnMemoria()
        assertTrue(s.errorApertura, s.abierta)
        val r = s.crear(producto("Yerba", 10, listOf(pr("500 g", 1500.0), pr("1000 g", 2800.0)), "A1")
            .copy(proveedor = "Zucchi", vencimiento = "2027-01-31", medidaBolsa = "10x20", notas = "una nota"))
        assertTrue(r.error, r.ok && r.id > 0)
        val lista = s.listar()
        assertEquals(1, lista.size)
        assertEquals("Yerba", lista[0].nombre)
        assertEquals("Zucchi", lista[0].proveedor)
        assertEquals("2027-01-31", lista[0].vencimiento)
        assertEquals("10x20", lista[0].medidaBolsa)
        assertEquals(2, lista[0].precios.size)
        assertEquals("500 g", lista[0].precios[0].presentacion)
        assertEquals(2800.0, lista[0].precios[1].precio, 0.0)
    }

    @Test fun codigoDuplicadoYCodigosVacios() {
        val s = stockEnMemoria()
        assertTrue(s.crear(producto("Yerba", 1, codigo = "A1")).ok)
        val r = s.crear(producto("Otra", 1, codigo = "A1"))
        assertFalse(r.ok)
        assertEquals("Ya existe un producto con ese código.", r.error)
        assertTrue(s.crear(producto("Uno", 1)).ok)
        assertTrue(s.crear(producto("Dos", 1)).ok)
        assertEquals(3, s.listar().size)
    }

    @Test fun actualizarReemplazaPreciosYEliminarLosBorra() {
        val s = stockEnMemoria()
        val id = s.crear(producto("Yerba", 10, listOf(pr("500 g", 1500.0), pr("1000 g", 2800.0)), "A1")).id
        val p = s.obtener(id)!!.copy(precios = listOf(pr("250 g", 900.0)), cantidad = 7)
        assertTrue(s.actualizar(p).ok)
        assertEquals(1, s.obtener(id)!!.precios.size)
        assertEquals(10, s.obtener(id)!!.cantidad)
        assertTrue(s.fijarCantidad(id, 7).ok)
        assertEquals(7, s.obtener(id)!!.cantidad)
        assertTrue(s.eliminar(id).ok)
        assertTrue(s.listar().isEmpty())
        assertNull(s.obtener(id))
    }

    @Test fun unProductoEliminadoLiberaSuCodigo() {
        val s = stockEnMemoria()
        val id = s.crear(producto("Yerba", 1, codigo = "A1")).id
        assertTrue(s.eliminar(id).ok)
        assertTrue(s.crear(producto("Otra yerba", 1, codigo = "A1")).ok)
        assertFalse(s.crear(producto("Repetida", 1, codigo = "A1")).ok)
        assertTrue(s.eliminar(id).ok)
        assertEquals(1, s.listar().size)
    }

    @Test fun laCantidadEsLaSumaDeLosMovimientos() {
        val s = stockEnMemoria()
        val id = s.crear(producto("Yerba", 10, listOf(pr("", 100.0)))).id
        assertEquals(10, s.obtener(id)!!.cantidad)
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(id, 4, "", 100.0))).ok)
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(id, 6, "", 0.0))).ok)
        assertEquals(12, s.obtener(id)!!.cantidad)
        assertTrue(s.fijarCantidad(id, 20).ok)
        assertEquals(20, s.obtener(id)!!.cantidad)
        assertTrue(s.fijarCantidad(id, 20).ok)
        assertFalse(s.fijarCantidad(id, -1).ok)
        assertTrue(s.ajustar(id, -5).ok)
        assertEquals(15, s.obtener(id)!!.cantidad)
        assertFalse(s.ajustar(id, -16).ok)
        assertEquals(15, s.obtener(id)!!.cantidad)
        var ajustes = 0; var operaciones = 0; var suma = 0L
        val c = s.cambiosDesde(0)
        for (i in 0 until c.length()) {
            val o = c.getJSONObject(i)
            if (o.getString("t") == "aj") { ajustes++; suma += o.getLong("d") }
            if (o.getString("t") == "op") operaciones++
        }
        assertEquals(3, ajustes)
        assertEquals(13L, suma)
        assertEquals(2, operaciones)
    }

    // ---------------------------------------------------------------- columnas
    @Test fun columnasDeFabrica() {
        val s = stockEnMemoria()
        val cols = s.columnas()
        assertEquals(listOf("Código", "Nombre", "Precios", "Categoría", "Proveedor", "Cantidad", "Medida bolsa", "Vencimiento",
            "Stock mín.", "Notas", "Ganancia %"), cols.map { it.nombre })
        for (c in cols) assertTrue(c.nombre, !c.propia || c.uuid == UUID_COLUMNA_GANANCIA)
        assertFalse(cols.last().visible)
        assertTrue(cols[1].esencial && cols[2].esencial && cols[5].esencial)
        assertFalse(cols[0].esencial)
        assertTrue(s.columnasQuitadas().isEmpty())
        assertEquals("col-nombre", cols[1].uuid)
    }

    @Test fun agregarRenombrarYEliminarUnaColumnaPropia() {
        val s = stockEnMemoria()
        val r = s.agregarColumna("  Marca  ", TipoColumna.Texto)
        assertTrue(r.error, r.ok)
        assertEquals("Marca", s.columna(r.id)!!.nombre)
        assertTrue(s.columna(r.id)!!.propia)
        assertEquals(r.id, s.columnas().last().id)
        assertFalse(s.agregarColumna("marca", TipoColumna.Texto).ok)
        assertFalse(s.agregarColumna("Categoria", TipoColumna.Texto).ok)
        assertFalse(s.agregarColumna("   ", TipoColumna.Texto).ok)
        assertFalse(s.agregarColumna("Algo", TipoColumna.Precios).ok)
        assertTrue(s.renombrarColumna(r.id, "Marca / fabricante").ok)
        assertFalse(s.renombrarColumna(r.id, "proveedor").ok)
        assertTrue(s.renombrarColumna(r.id, "MARCA / FABRICANTE").ok)
        assertTrue(s.renombrarColumna(s.columnaPorClave("proveedor")!!.id, "Marca del proveedor").ok)
        assertEquals("Marca del proveedor", s.columnaPorClave("proveedor")!!.nombre)
        assertTrue(s.cambiarTipoColumna(r.id, TipoColumna.Numero).ok)
        assertEquals(TipoColumna.Numero, s.columna(r.id)!!.tipo)
        assertFalse(s.cambiarTipoColumna(s.columnaPorClave("codigo")!!.id, TipoColumna.Numero).ok)
        assertTrue(s.eliminarColumna(r.id).ok)
        assertNull(s.columna(r.id))
        assertTrue(s.columnasQuitadas().isEmpty())
        assertTrue(s.agregarColumna("Marca", TipoColumna.Texto).ok)
    }

    @Test fun ocultarMoverYQuitarColumnasDeFabrica() {
        val s = stockEnMemoria()
        val nombre = s.columnaPorClave("nombre")!!.id
        val proveedor = s.columnaPorClave("proveedor")!!.id
        val cantidad = s.columnaPorClave("cantidad")!!.id
        assertFalse(s.mostrarColumna(nombre, false).ok)
        assertTrue(s.mostrarColumna(proveedor, false).ok)
        assertFalse(s.columna(proveedor)!!.visible)
        assertTrue(s.mostrarColumna(proveedor, true).ok)
        assertTrue(s.moverColumna(cantidad, 0).ok)
        assertEquals("cantidad", s.columnas().first().clave)
        assertEquals("codigo", s.columnas()[1].clave)
        s.columnas().forEachIndexed { i, c -> assertEquals(i, c.orden) }
        assertTrue(s.moverColumna(cantidad, 99).ok)
        assertEquals("cantidad", s.columnas().last().clave)
        assertTrue(s.moverColumna(cantidad, 5).ok)
        assertEquals("cantidad", s.columnas()[5].clave)
        assertFalse(s.eliminarColumna(nombre).ok)
        assertFalse(s.eliminarColumna(cantidad).ok)
        assertFalse(s.eliminarColumna(s.columnaPorClave("precios")!!.id).ok)
        s.crear(producto("Avena", 3, codigo = "A1"))
        assertTrue(s.actualizar(s.listar().first().copy(proveedor = "Zucchi")).ok)
        assertTrue(s.eliminarColumna(proveedor).ok)
        assertFalse(s.columnaActiva(CLAVE_PROVEEDOR))
        assertEquals(1, s.columnasQuitadas().size)
        assertTrue(s.restaurarColumna(proveedor).ok)
        assertTrue(s.columnaActiva(CLAVE_PROVEEDOR))
        assertEquals("proveedor", s.columnas().last().clave)
        assertEquals("Zucchi", s.listar().first().proveedor)
        assertFalse(s.restaurarColumna(proveedor).ok)
    }

    @Test fun ordenarTodasLasColumnasDeUnaVez() {
        val s = stockEnMemoria()
        assertTrue(s.ordenarColumnas(s.columnas().map { it.id }.reversed()).ok)
        assertEquals(UUID_COLUMNA_GANANCIA, s.columnas().first().uuid)
        assertEquals("codigo", s.columnas().last().clave)
        s.columnas().forEachIndexed { i, c -> assertEquals(i, c.orden) }
        assertTrue(s.ordenarColumnas(listOf(s.columnaPorClave("cantidad")!!.id)).ok)
        assertEquals("cantidad", s.columnas().first().clave)
        assertEquals(UUID_COLUMNA_GANANCIA, s.columnas()[1].uuid)
        assertEquals("notas", s.columnas()[2].clave)
        assertEquals(11, s.columnas().size)
    }

    @Test fun valoresDeColumnasPropias() {
        val s = stockEnMemoria()
        val marca = s.agregarColumna("Marca", TipoColumna.Texto).id
        val peso = s.agregarColumna("Peso (kg)", TipoColumna.Numero).id
        val compra = s.agregarColumna("Última compra", TipoColumna.Fecha).id
        val uMarca = s.columna(marca)!!.uuid; val uPeso = s.columna(peso)!!.uuid; val uCompra = s.columna(compra)!!.uuid
        val r = s.crear(producto("Avena", 3).copy(extra = mapOf(uMarca to "  Krocante ", uPeso to "1.234,5", uCompra to "01/11/2026")))
        assertTrue(r.error, r.ok)
        val g = s.obtener(r.id)!!
        assertEquals("Krocante", g.extra[uMarca])
        assertEquals("1234.5", g.extra[uPeso])
        assertEquals("2026-11-01", g.extra[uCompra])
        assertEquals(3, s.listar().first().extra.size)
        assertEquals(1, s.listar("krocante").size)

        assertFalse(s.crear(producto("Sal", 1).copy(extra = mapOf(uPeso to "mucho"))).ok)
        assertEquals(1, s.listar().size)
        val mala = s.crear(producto("Sal", 1).copy(extra = mapOf(uPeso to "mucho")))
        assertEquals("El valor de «Peso (kg)» no sirve para una columna de tipo «Número»: «mucho».", mala.error)
        assertFalse(s.actualizar(g.copy(nombre = "Avena integral", extra = mapOf(uCompra to "ayer"))).ok)
        assertEquals("Avena", s.obtener(r.id)!!.nombre)
        assertEquals("2026-11-01", s.obtener(r.id)!!.extra[uCompra])

        assertTrue(s.actualizar(g.copy(extra = mapOf(uMarca to "", "no-existe" to "x", uPeso to "2,5"))).ok)
        assertEquals(1, s.obtener(r.id)!!.extra.size)
        assertEquals("2.5", s.obtener(r.id)!!.extra[uPeso])

        assertTrue(s.eliminarColumna(peso).ok)
        assertTrue(s.obtener(r.id)!!.extra.isEmpty())
    }

    // ---------------------------------------------------------------- bases de versiones anteriores
    @Test fun migraBaseDeLaVersion2_1ConVentasYStock() {
        val ruta = File(dir.root, "v21.db").path
        crearBaseDe2_1(ruta)
        stockEn(ruta).let { s ->
            assertTrue(s.errorApertura, s.abierta)
            val lista = s.listar()
            assertEquals(3, lista.size)
            val avena = lista.first { it.nombre == "Avena" }
            assertEquals(8, avena.cantidad)
            assertEquals("A1", avena.codigo)
            assertEquals(2, avena.precios.size)
            assertEquals("2027-03-01", avena.vencimiento)
            assertTrue(avena.uuid.isNotEmpty())
            assertEquals(avena.id, s.obtener(avena.id)!!.id)
            assertEquals(8 + 0 + 5, lista.sumOf { it.cantidad })
            val ops = s.operaciones()
            assertEquals(2, ops.size)
            assertEquals("Avena", ops.first().items.first().nombre)
            assertEquals(11, s.columnas().size)
            assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena.id, 3, "", 100.0))).ok)
            assertEquals(5, s.obtener(avena.id)!!.cantidad)
            assertTrue(s.fijarCantidad(avena.id, 9).ok)
            assertEquals(9, s.obtener(avena.id)!!.cantidad)
            s.cerrar()
        }
        val copias = { File(dir.root, "backups").list()!!.filter { it.startsWith("antes_de_actualizar_") } }
        assertEquals(1, copias().size)
        stockEn(ruta).let { s ->
            assertTrue(s.abierta)
            assertEquals(3, s.listar().size)
            assertEquals(11, s.columnas().size)
            s.cerrar()
        }
        assertEquals(1, copias().size)
    }

    @Test fun unaBaseDeUnaVersionMasNuevaNoSeAbre() {
        val ruta = File(dir.root, "futura.db").path
        sqlCrudo(ruta, "PRAGMA user_version = 99")
        val s = stockEn(ruta)
        assertFalse(s.abierta)
        assertTrue(s.errorApertura, s.errorApertura.contains("más nueva"))
        // y no la tocó
        DriverManager.getConnection("jdbc:sqlite:$ruta").use { c ->
            c.createStatement().executeQuery("SELECT COUNT(*) FROM sqlite_master").use { r -> r.next(); assertEquals(0, r.getInt(1)) }
        }
    }

    @Test fun listarBuscaPorTextoYPorPrecio() {
        val s = stockEnMemoria()
        s.crear(producto("Yerba", 1, listOf(pr("500 g", 1500.0)), "", "Almacén"))
        s.crear(producto("Lavandina", 1, listOf(pr("1 L", 900.0)), "", "Limpieza"))
        assertEquals(1, s.listar("limp").size)
        assertEquals("Yerba", s.listar("1500").first().nombre)
        assertEquals("Lavandina", s.listar("800-1000").first().nombre)
        assertEquals("Yerba", s.listar(">1000").first().nombre)
        assertEquals(1, s.listar("almacen").size)
    }

    // ---------------------------------------------------------------- ventas y compras
    @Test fun ventaDeVariosProductosSumaElImporteYBajaElStock() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 10, listOf(pr("500 g", 1500.0)))).id
        val b = s.crear(producto("Avena", 5, listOf(pr("1000 g", 2800.5)))).id
        val c = s.crear(producto("Sal", 8)).id
        val r = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 2, "500 g", 1500.0), LineaOperacion(b, 3, "1000 g", 2800.5)))
        assertTrue(r.error, r.ok)
        assertEquals(11401.5, r.total, 0.0)
        assertEquals(8, s.obtener(a)!!.cantidad)
        assertEquals(2, s.obtener(b)!!.cantidad)
        assertEquals(8, s.obtener(c)!!.cantidad)
        val ops = s.operaciones()
        assertEquals(1, ops.size)
        assertEquals(TipoOperacion.Venta, ops[0].tipo)
        assertEquals(11401.5, ops[0].total, 0.0)
        assertEquals(2, ops[0].items.size)
        assertEquals("Yerba", ops[0].items[0].nombre)
        assertEquals(3, ops[0].items[1].cantidad)
    }

    @Test fun compraSumaStock() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 10, listOf(pr("500 g", 1500.0)))).id
        val b = s.crear(producto("Avena", 0)).id
        val r = s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(a, 5), LineaOperacion(b, 20)))
        assertTrue(r.error, r.ok)
        assertEquals(15, s.obtener(a)!!.cantidad)
        assertEquals(20, s.obtener(b)!!.cantidad)
        assertEquals(TipoOperacion.Compra, s.operaciones().first().tipo)
    }

    @Test fun ventaSinStockNoTocaNada() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 10, listOf(pr("", 1500.0)))).id
        val b = s.crear(producto("Avena", 1, listOf(pr("", 2800.0)))).id
        val r = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 3, "", 1500.0), LineaOperacion(b, 2, "", 2800.0)))
        assertFalse(r.ok)
        assertEquals("No hay stock suficiente de «Avena» (hay 1, se piden 2).", r.error)
        assertEquals(10, s.obtener(a)!!.cantidad)
        assertEquals(1, s.obtener(b)!!.cantidad)
        assertTrue(s.operaciones().isEmpty())
    }

    @Test fun mismoProductoDosVecesEnLaVenta() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 5, listOf(pr("", 100.0)))).id
        assertFalse(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 3, "", 100.0), LineaOperacion(a, 3, "", 100.0))).ok)
        assertEquals(5, s.obtener(a)!!.cantidad)
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 3, "", 100.0), LineaOperacion(a, 2, "", 100.0))).ok)
        assertEquals(0, s.obtener(a)!!.cantidad)
    }

    @Test fun operacionesInvalidas() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 5)).id
        assertFalse(s.registrarOperacion(TipoOperacion.Venta, emptyList()).ok)
        assertFalse(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 0, "", 1.0))).ok)
        assertFalse(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(a, -1))).ok)
        assertEquals("Uno de los productos ya no existe.", s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(9999, 1, "", 1.0))).error)
        assertEquals(5, s.obtener(a)!!.cantidad)
    }

    @Test fun elHistorialConservaElNombreSiSeBorraElProducto() {
        val s = stockEnMemoria()
        val a = s.crear(producto("Yerba", 5, listOf(pr("", 100.0)))).id
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(a, 1, "", 100.0))).ok)
        s.eliminar(a)
        assertEquals("Yerba", s.operaciones().first().items.first().nombre)
    }

    @Test fun migraBaseDeLaVersion1_1() {
        val ruta = File(dir.root, "vieja.db").path
        crearBaseVieja(ruta, true)
        stockEn(ruta).let { s ->
            assertTrue(s.errorApertura, s.abierta)
            val lista = s.listar()
            assertEquals(2, lista.size)
            val harina = lista.first { it.nombre == "Harina" }
            val sal = lista.first { it.nombre == "Sal" }
            assertEquals(4, harina.cantidad)
            assertEquals("Smile", harina.proveedor)
            assertEquals(1, harina.precios.size)
            assertEquals("500 g", harina.precios[0].presentacion)
            assertEquals(600.0, harina.precios[0].precio, 0.0)
            assertEquals("", sal.precios[0].presentacion)
            assertEquals(300.0, sal.precios[0].precio, 0.0)
            assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(harina.id, 1, "500 g", 600.0))).ok)
            s.cerrar()
        }
        for (p in stockEn(ruta).listar()) assertEquals(1, p.precios.size)
    }

    @Test fun migraBaseDeLaVersion1_0() {
        val ruta = File(dir.root, "v10.db").path
        crearBaseVieja(ruta, false)
        val s = stockEn(ruta)
        assertTrue(s.errorApertura, s.abierta)
        val p = s.listar().first()
        assertEquals("Viejo", p.nombre)
        assertEquals(100.0, p.precios.first().precio, 0.0)
        assertEquals("", p.proveedor)
    }

    @Test fun backupGeneraUnaCopiaQueSeAbre() {
        stockEn(File(dir.root, "stock.db").path).let { s ->
            s.crear(producto("Yerba", 3, listOf(pr("", 100.0))))
            assertTrue(s.backup(File(dir.root, "copias/copia.db").path).ok)
            s.cerrar()
        }
        assertEquals("Yerba", stockEn(File(dir.root, "copias/copia.db").path).listar().first().nombre)
    }

    // ---- 2.3.0: costo en las compras, reportes y avisos
    @Test fun compraGuardaElCostoYElTotal() {
        val s = stockEnMemoria()
        val id = s.crear(producto("Avena", 0, listOf(pr("500 g", 4000.0)))).id
        val r = s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(id, 10, "", 2500.0)))
        assertTrue(r.error, r.ok)
        assertEquals(25000.0, r.total, 0.0)
        assertEquals(10, s.obtener(id)!!.cantidad)
        assertEquals(2500.0, s.operaciones(1).first().items.first().precioUnitario, 0.0)
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(id, 5, "", 0.0))).ok)
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(id, 10, "", 3500.0))).ok)
        assertEquals(3000.0, s.costoPromedio(id), 0.0)
    }

    @Test fun reporteDeVentasYGanancia() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 0, listOf(pr("500 g", 4000.0)))).id
        val sal = s.crear(producto("Sal", 20, listOf(pr("", 300.0)))).id
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(avena, 10, "", 2500.0))).ok)
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 3, "500 g", 4000.0), LineaOperacion(sal, 2, "", 300.0))).ok)
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 1, "500 g", 3800.0))).ok)
        val r = s.reporte(hoy.minusDays(1), hoy)
        assertEquals(2, r.cantidadVentas)
        assertEquals(3.0 * 4000 + 2 * 300 + 3800, r.ventas, 0.0)
        assertEquals(25000.0, r.compras, 0.0)
        assertEquals(6, r.unidadesVendidas)
        assertEquals(2, r.unidadesSinCosto)
        assertEquals(3.0 * 4000 + 3800, r.ventasConCosto, 0.0)
        assertEquals(4.0 * 2500, r.costoDeLoVendido, 0.0)
        assertEquals(3.0 * 4000 + 3800 - 4 * 2500, r.ganancia, 0.0)
        assertEquals("Avena", r.masVendidos.first().nombre)
        assertEquals(4, r.masVendidos.first().cantidad)
        assertEquals(1, r.ventasPorDia.size)
        assertEquals(hoy, r.ventasPorDia.first().first)
        assertEquals(1, r.ventasPorMes.size)
        assertEquals(hoy.toString().take(7), r.ventasPorMes.first().first)
        val vacio = s.reporte(hoy.minusDays(30), hoy.minusDays(2))
        assertEquals(0, vacio.cantidadVentas)
        assertEquals(0.0, vacio.ventas, 0.0)
        assertTrue(vacio.masVendidos.isEmpty())
    }

    @Test fun gananciaConPorcentajeDelProducto() {
        val s = stockEnMemoria()
        val col = s.ganancia()!!
        assertTrue(col.propia)
        assertEquals(TipoColumna.Numero, col.tipo)
        assertFalse(col.visible)
        val idYerba = s.crear(producto("Yerba", 10, listOf(pr("1 kg", 1300.0))).copy(extra = mapOf(UUID_COLUMNA_GANANCIA to "30"))).id
        val idArroz = s.crear(producto("Arroz", 10, listOf(pr("", 500.0))).copy(extra = mapOf(UUID_COLUMNA_GANANCIA to "25"))).id
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(idArroz, 5, "", 450.0))).ok)
        val idSal = s.crear(producto("Sal", 10, listOf(pr("", 300.0)))).id
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(idYerba, 2, "1 kg", 1300.0),
            LineaOperacion(idArroz, 1, "", 500.0), LineaOperacion(idSal, 1, "", 300.0))).ok)
        var r = s.reporte(hoy, hoy)
        assertEquals(2600.0 + 500, r.ventasConCosto, 0.0)
        assertEquals(2000.0 + 400, r.costoDeLoVendido, 0.0)
        assertEquals(600.0 + 100, r.ganancia, 0.0)
        assertEquals(1, r.unidadesSinCosto)
        val arroz = s.obtener(idArroz)!!
        assertTrue(s.actualizar(arroz.copy(extra = arroz.extra - UUID_COLUMNA_GANANCIA)).ok)
        r = s.reporte(hoy, hoy)
        assertEquals(600.0 + 50, r.ganancia, 0.0)
        assertTrue(s.eliminarColumna(col.id).ok)
        r = s.reporte(hoy, hoy)
        assertEquals(3, r.unidadesSinCosto)
    }

    @Test fun columnaGananciaSeCreaUnaSolaVez() {
        val ruta = File(dir.root, "ganancia.db").path
        stockEn(ruta).let { s -> assertTrue(s.eliminarColumna(s.ganancia()!!.id).ok); s.cerrar() }
        val s = stockEn(ruta)
        assertNull(s.ganancia())
        assertEquals(10, s.columnas().size)
    }

    @Test fun alertasDeStockYVencimiento() {
        val s = stockEnMemoria()
        val dia = LocalDate.of(2026, 11, 13)
        for (p in listOf(producto("Avena", 2).copy(stockMinimo = 5), producto("Harina", 0).copy(stockMinimo = 1),
            producto("Sal", 10).copy(stockMinimo = 3), producto("Yogur", 4).copy(vencimiento = "2026-11-01"),
            producto("Queso", 4).copy(vencimiento = "2026-11-20"), producto("Arroz", 4).copy(vencimiento = "2027-06-01"),
            producto("Leche", 0).copy(vencimiento = "2026-10-01"))) assertTrue(s.crear(p).ok)
        val a = s.alertas(30, dia)
        assertEquals(listOf("Harina: sin stock (mínimo 1)", "Avena: quedan 2 (mínimo 5)", "Yogur: venció el 01/11/2026", "Queso: vence en 7 días"),
            a.map { "${it.nombre}: ${it.detalle}" })
        assertEquals(Alerta.Tipo.Vencido, a[2].tipo)
        assertEquals(Alerta.Tipo.PorVencer, a[3].tipo)
        assertEquals(3, s.alertas(3, dia).size)
    }

    // ---------------------------------------------------------------- 2.10.0: historial, anular, deshacer, copias
    @Test fun anularVentaDevuelveElStockYNoCuentaEnReportes() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("500 g", 100.0)))).id
        val venta = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 3, "500 g", 100.0)))
        assertTrue(venta.ok)
        assertEquals(7, s.obtener(avena)!!.cantidad)
        assertEquals(300.0, s.reporte(hoy, hoy).ventas, 0.0)
        assertTrue(s.anularOperacion(venta.id).ok)
        assertEquals(10, s.obtener(avena)!!.cantidad)
        val r = s.reporte(hoy, hoy)
        assertEquals(0.0, r.ventas, 0.0)
        assertEquals(0, r.cantidadVentas)
        assertTrue(r.masVendidos.isEmpty())
        val ops = s.operaciones()
        assertEquals(1, ops.size)
        assertTrue(ops.first().estaAnulada)
        assertEquals("Esa venta ya estaba anulada.", s.anularOperacion(venta.id).error)
        assertEquals(10, s.obtener(avena)!!.cantidad)
        assertFalse(s.anularOperacion(9999).ok)
    }

    @Test fun anularCompraNoDejaElStockNegativo() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 0)).id
        val compra = s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(avena, 5, "", 80.0))).id
        assertEquals(80.0, s.costoPromedio(avena), 0.0)
        val venta = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 4, "", 100.0))).id
        assertEquals(1, s.obtener(avena)!!.cantidad)
        val r = s.anularOperacion(compra)
        assertFalse(r.ok)
        assertTrue(r.error, r.error.contains("Avena"))
        assertEquals(1, s.obtener(avena)!!.cantidad)
        assertFalse(s.operaciones().last().estaAnulada)
        assertTrue(s.anularOperacion(venta).ok)
        assertTrue(s.anularOperacion(compra).ok)
        assertEquals(0, s.obtener(avena)!!.cantidad)
        assertEquals(0.0, s.costoPromedio(avena), 0.0)
    }

    @Test fun historialPorTipoYFechas() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("", 100.0)))).id
        val v1 = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 1, "", 100.0))).id
        s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(avena, 2)))
        s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 2, "", 100.0), LineaOperacion(avena, 1, "", 90.0)))
        assertTrue(s.anularOperacion(v1).ok)
        assertEquals(3, s.operaciones(FiltroOperaciones()).size)
        assertEquals(2, s.operaciones(FiltroOperaciones(tipo = TipoOperacion.Venta)).size)
        val vigentes = s.operaciones(FiltroOperaciones(tipo = TipoOperacion.Venta, conAnuladas = false))
        assertEquals(1, vigentes.size)
        assertEquals(2, vigentes.first().items.size)
        assertEquals(s.obtener(avena)!!.uuid, vigentes.first().items.first().productoUuid)
        assertEquals(290.0, vigentes.first().total, 0.0)
        assertEquals(1, s.operaciones(FiltroOperaciones(tipo = TipoOperacion.Compra)).size)
        assertEquals(0, s.operaciones(FiltroOperaciones(desde = hoy.plusDays(1))).size)
        assertEquals(3, s.operaciones(FiltroOperaciones(desde = hoy, hasta = hoy)).size)
        assertEquals(0, s.operaciones(FiltroOperaciones(hasta = hoy.minusDays(1))).size)
        assertEquals(2, s.operaciones(FiltroOperaciones(limite = 2)).size)
    }

    // 2.14.0: ventas pendientes de cobro
    @Test fun ventaPendienteBajaElStockYSumaRecienAlCobrarla() {
        val ruta = dir.root.resolve("pendiente.db").path
        val ayer = hoy.minusDays(1)
        var id = 0L
        var avena = 0L
        stockEn(ruta).let { s ->
            avena = s.crear(producto("Avena", 10, listOf(pr("", 1000.0)))).id
            val linea = listOf(LineaOperacion(avena, 2, "", 1000.0))
            assertFalse(s.registrarOperacion(TipoOperacion.Venta, linea, DatosVenta(pendiente = true)).ok)       // falta el cliente
            val v = s.registrarOperacion(TipoOperacion.Venta, linea, DatosVenta("Efectivo", " Juana  Pérez ", pendiente = true))
            assertTrue(v.error, v.ok)
            id = v.id
            assertEquals(8, s.obtener(avena)!!.cantidad)
            val rep = s.reporte(hoy, hoy)
            assertEquals(0.0, rep.ventas, 0.0)
            assertEquals(0, rep.cantidadVentas)
            assertEquals(0, rep.unidadesVendidas)
            assertEquals("", s.pendientesDeCobro().single().medioPago)
            s.cerrar()
        }
        sqlCrudo(ruta, "UPDATE operaciones SET fecha = '${ayer}T10:00:00'")          // se la llevó ayer y la paga hoy
        val s = stockEn(ruta)
        assertTrue(s.cobrarOperaciones(listOf(id), "Transferencia").ok)
        assertEquals(8, s.obtener(avena)!!.cantidad)
        assertEquals(0.0, s.reporte(ayer, ayer).ventas, 0.0)
        val rep = s.reporte(hoy, hoy)
        assertEquals(2000.0, rep.ventas, 0.0)
        assertEquals(hoy, rep.ventasPorDia.single().first)
        assertEquals(2, rep.masVendidos.single().cantidad)
        assertTrue(s.pendientesDeCobro().isEmpty())
        assertEquals("Esa venta ya estaba cobrada.", s.cobrarOperaciones(listOf(id), "Efectivo").error)
        assertEquals("Transferencia", s.operaciones().single().medioPago)
        s.cerrar()
    }

    @Test fun cobrarVariasEsTodoONadaYAnularDevuelveElStock() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("", 100.0)))).id
        fun vender(n: Int, d: DatosVenta) = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, n, "", 100.0)), d).id
        val a = vender(1, DatosVenta(cliente = "Juana", pendiente = true))
        val b = vender(3, DatosVenta(cliente = "Beto", pendiente = true))
        val comun = vender(1, DatosVenta("Efectivo", "JUANA"))
        assertEquals(listOf("Beto", "JUANA"), s.clientes())
        assertEquals(listOf(a, b), s.pendientesDeCobro().map { it.id })
        assertFalse(s.cobrarOperaciones(listOf(a, comun), "Efectivo").ok)
        assertFalse(s.cobrarOperaciones(emptyList(), "Efectivo").ok)
        assertEquals(2, s.pendientesDeCobro().size)
        assertTrue(s.anularOperacion(b).ok)
        assertEquals(8, s.obtener(avena)!!.cantidad)
        assertEquals("Esa venta está anulada.", s.cobrarOperaciones(listOf(b), "Efectivo").error)
        assertTrue(s.cobrarOperaciones(listOf(a), "Efectivo").ok)
        assertEquals(200.0, s.reporte(hoy, hoy).ventas, 0.0)
    }

    // 2.15.0: cobrar solo algunos productos
    @Test fun cobrarUnProductoDivideLaVenta() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("", 100.0)))).id
        val mani = s.crear(producto("Maní", 10, listOf(pr("", 300.0)))).id
        val nuez = s.crear(producto("Nuez", 10, listOf(pr("", 50.0)))).id
        val v = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 2, "1 kg", 100.0), LineaOperacion(mani, 1, "", 300.0),
            LineaOperacion(nuez, 2, "", 50.0)), DatosVenta(cliente = "Juana", descuento = 100.0, pendiente = true)).id
        val original = s.pendientesDeCobro().single()
        assertEquals(250.0, parteDeVenta(original, setOf(1)).total, 0.0)
        assertFalse(s.cobrar(listOf(CobroVenta(v, setOf(3))), "Efectivo").ok)
        assertFalse(s.cobrar(listOf(CobroVenta(v, setOf(0)), CobroVenta(v, setOf(1))), "Efectivo").ok)
        assertFalse(s.cobrar(listOf(CobroVenta(v, setOf(0))), "Efectivo", -1.0).ok)
        assertEquals(1, s.operaciones().size)

        val r = s.cobrar(listOf(CobroVenta(v, setOf(1))), " Transferencia ")
        assertTrue(r.error, r.ok)
        assertEquals(250.0, s.reporte(hoy, hoy).ventas, 0.0)
        assertEquals("Maní", s.reporte(hoy, hoy).masVendidos.single().nombre)
        assertEquals(listOf(8, 9, 8), listOf(avena, mani, nuez).map { s.obtener(it)!!.cantidad })
        var resto = s.pendientesDeCobro().single()
        assertEquals(250.0, resto.total, 0.0)
        assertEquals(50.0, resto.descuento, 0.0)
        assertEquals(original.fecha, resto.fecha)
        assertEquals("Juana", resto.cliente)
        assertEquals(listOf("1 kg", ""), resto.items.map { it.presentacion })
        for (o in s.operaciones()) {
            assertEquals(o.id == v, o.dividida && o.reemplazada && o.estaAnulada)
            if (o.cobrada.isNotEmpty()) assertEquals("Transferencia", o.medioPago)
        }
        assertTrue(s.cobrar(listOf(CobroVenta(resto.id, setOf(0))), "Efectivo").ok)      // se vuelve a dividir lo que quedaba
        resto = s.pendientesDeCobro().single()
        assertEquals("Nuez", resto.items.single().nombre)
        assertTrue(s.cobrarOperaciones(listOf(resto.id), "Efectivo").ok)
        assertEquals(500.0, s.reporte(hoy, hoy).ventas, 0.0)
        assertEquals(listOf(8, 9, 8), listOf(avena, mani, nuez).map { s.obtener(it)!!.cantidad })
    }

    @Test fun recargoAlCobrar() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 20, listOf(pr("", 100.0)))).id
        fun fiar(vararg n: Int) = s.registrarOperacion(TipoOperacion.Venta, n.map { LineaOperacion(avena, it, "", 100.0) },
            DatosVenta(cliente = "Juana", pendiente = true)).id
        val a = fiar(1)
        val b = fiar(2)
        assertTrue(s.cobrar(listOf(CobroVenta(a), CobroVenta(b)), "Crédito", 10.0).ok)       // $ 10 entre las dos: 3,33 y 6,67
        assertEquals(310.0, s.reporte(hoy, hoy).ventas, 0.001)
        assertEquals(17, s.obtener(avena)!!.cantidad)
        for (o in s.operaciones()) {
            if (o.estaAnulada) { assertTrue(o.reemplazada && !o.dividida); continue }
            assertEquals("Crédito", o.medioPago)
            assertEquals(if (o.items.single().cantidad == 1) 3.33 else 6.67, o.recargo, 0.0)
        }
        assertTrue(s.cobrar(listOf(CobroVenta(fiar(1, 3), setOf(0))), "Crédito", 15.0, true).ok)
        assertEquals(425.0, s.reporte(hoy, hoy).ventas, 0.001)
        assertEquals(300.0, s.pendientesDeCobro().single().total, 0.0)
        assertEquals(13, s.obtener(avena)!!.cantidad)
    }

    @Test fun ventaConMedioDePagoClienteYDescuento() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("", 1000.0)))).id
        val linea = listOf(LineaOperacion(avena, 2, "", 1000.0))
        val mucho = s.registrarOperacion(TipoOperacion.Venta, linea, DatosVenta("Efectivo", "", 2500.0))
        assertEquals("El descuento ($ 2.500) no puede ser mayor que el total ($ 2.000).", mucho.error)
        assertFalse(s.registrarOperacion(TipoOperacion.Venta, linea, DatosVenta("", "", -1.0)).ok)
        assertEquals(10, s.obtener(avena)!!.cantidad)
        val r = s.registrarOperacion(TipoOperacion.Venta, linea, DatosVenta(" Efectivo ", "Juana  Pérez", 500.0))
        assertTrue(r.error, r.ok)
        assertEquals(1500.0, r.total, 0.0)
        val o = s.operaciones().first()
        assertEquals("Efectivo", o.medioPago)
        assertEquals("Juana Pérez", o.cliente)
        assertEquals(500.0, o.descuento, 0.0)
        assertEquals(1500.0, o.total, 0.0)
        val rep = s.reporte(hoy, hoy)
        assertEquals(1500.0, rep.ventas, 0.0)
        assertEquals(1500.0, rep.masVendidos.first().importe, 0.0)
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(avena, 1, "", 300.0)), DatosVenta("Efectivo", "X", 100.0)).ok)
        val compra = s.operaciones().first()
        assertEquals(300.0, compra.total, 0.0)
        assertTrue(compra.medioPago.isEmpty())
        assertEquals(0.0, compra.descuento, 0.0)
    }

    @Test fun ventaConRecargoYPorcentajes() {
        val s = stockEnMemoria()
        val avena = s.crear(producto("Avena", 10, listOf(pr("", 1000.0)))).id
        fun datos(desc: Double, descPct: Boolean, rec: Double, recPct: Boolean) =
            DatosVenta(descuento = desc, descuentoEnPorcentaje = descPct, recargo = rec, recargoEnPorcentaje = recPct)
        val una = listOf(LineaOperacion(avena, 1, "", 1000.0))
        assertEquals("El descuento no puede ser de más del 100 %.", s.registrarOperacion(TipoOperacion.Venta, una, datos(101.0, true, 0.0, false)).error)
        assertEquals("El recargo no puede ser negativo.", s.registrarOperacion(TipoOperacion.Venta, una, datos(0.0, false, -5.0, false)).error)
        assertFalse(s.registrarOperacion(TipoOperacion.Venta, una, datos(1200.0, false, 100.0, false)).ok)
        assertEquals(10, s.obtener(avena)!!.cantidad)
        var r = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 2, "", 1000.0)), datos(10.0, true, 300.0, false))
        assertTrue(r.error, r.ok)
        assertEquals(2100.0, r.total, 0.0)
        val o = s.operaciones().first()
        assertEquals(200.0, o.descuento, 0.0)
        assertEquals(300.0, o.recargo, 0.0)
        assertEquals(2100.0, o.total, 0.0)
        r = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 1, "", 999.99)), datos(0.0, false, 10.0, true))
        assertTrue(r.error, r.ok)
        assertEquals(1099.99, r.total, 0.0)
        assertEquals(100.0, s.operaciones().first().recargo, 0.0)
        r = s.registrarOperacion(TipoOperacion.Venta, una, datos(100.0, true, 5.0, true))
        assertTrue(r.error, r.ok)
        assertEquals(50.0, r.total, 0.0)
        val rep = s.reporte(hoy, hoy)
        assertEquals(2100.0 + 1099.99 + 50.0, rep.ventas, 1e-9)
        assertEquals(2100.0 + 1099.99 + 50.0, rep.masVendidos.first().importe, 1e-9)
        assertTrue(s.registrarOperacion(TipoOperacion.Compra, listOf(LineaOperacion(avena, 1, "", 300.0)), datos(0.0, false, 50.0, false)).ok)
        assertEquals(300.0, s.operaciones().first().total, 0.0)
        assertEquals(0.0, s.operaciones().first().recargo, 0.0)
    }

    @Test fun restaurarDeshaceEliminar() {
        val s = stockEnMemoria()
        val marca = s.columna(s.agregarColumna("Marca", TipoColumna.Texto).id)!!.uuid
        val id = s.crear(producto("Avena", 5, listOf(pr("500 g", 1900.0), pr("1 kg", 3500.0)), "779123")
            .copy(extra = mapOf(marca to "Sol"), notas = "fina")).id
        assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(id, 2, "500 g", 1900.0))).ok)
        val antes = s.obtener(id)!!
        assertTrue(s.eliminar(id).ok)
        assertNull(s.obtener(id))
        assertTrue(s.listar().isEmpty())
        val r = s.restaurar(antes)
        assertTrue(r.error, r.ok)
        assertEquals(id, r.id)
        val despues = s.obtener(id)
        assertNotNull(despues)
        assertEquals(antes.uuid, despues!!.uuid)
        assertEquals("779123", despues.codigo)
        assertEquals(3, despues.cantidad)
        assertEquals(2, despues.precios.size)
        assertEquals("Sol", despues.extra[marca])
        assertEquals("fina", despues.notas)
        assertEquals("El producto no se puede recuperar.", s.restaurar(antes).error)
        assertTrue(s.eliminar(id).ok)
        assertTrue(s.crear(producto("Otra avena", 0, codigo = "779123")).ok)
        assertTrue(s.restaurar(antes).ok)
        assertTrue(s.obtener(id)!!.codigo.isEmpty())
    }

    @Test fun obtenerPorCodigoExacto() {
        val s = stockEnMemoria()
        val id = s.crear(producto("Avena", 1, codigo = "779123")).id
        assertEquals(id, s.obtenerPorCodigo(" 779123 ")!!.id)
        assertNull(s.obtenerPorCodigo("77912"))
        assertNull(s.obtenerPorCodigo(""))
        assertTrue(s.eliminar(id).ok)
        assertNull(s.obtenerPorCodigo("779123"))
    }

    @Test fun copiaDiariaGuardaLasUltimasSiete() {
        val s = stockEn(File(dir.root, "stock.db").path)
        assertTrue(s.crear(producto("Avena", 3)).ok)
        assertTrue(s.backup(File(dir.root, "backups/stock_20261101_100000.db").path).ok)
        val inicio = LocalDate.of(2026, 11, 1)
        for (i in 0L until 9) {
            val r = s.copiaDiaria(inicio.plusDays(i))
            assertTrue(r.error, r.ok)
            assertEquals(1L, r.id)
        }
        assertEquals(0L, s.copiaDiaria(inicio.plusDays(8)).id)
        val copias = File(s.carpetaCopias)
        val automaticas = copias.list()!!.filter { it.startsWith("automatica_") }.sorted()
        assertEquals(7, automaticas.size)
        assertEquals("automatica_2026-11-03.db", automaticas.first())
        assertEquals("automatica_2026-11-09.db", automaticas.last())
        assertTrue(File(copias, "stock_20261101_100000.db").exists())
        val copia = stockEn(File(copias, automaticas.last()).path)
        assertTrue(copia.abierta)
        assertEquals(1, copia.listar().size)
        assertEquals(0L, stockEnMemoria().copiaDiaria().id)
    }

    @Test fun columnasNuevasSinCambiarElEsquema() {
        val ruta = File(dir.root, "v21.db").path
        crearBaseDe2_1(ruta)
        stockEn(ruta).let { s ->
            assertTrue(s.abierta)
            val avena = s.listar().first().id
            assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(avena, 1, "", 100.0)), DatosVenta("Débito", "", 10.0)).ok)
            assertTrue(s.anularOperacion(s.operaciones().first().id).ok)
            s.cerrar()
        }
        DriverManager.getConnection("jdbc:sqlite:$ruta").use { c ->
            c.createStatement().use { st ->
                st.executeQuery("PRAGMA user_version").use { r -> r.next(); assertEquals(4, r.getInt(1)) }
                st.execute("INSERT INTO operaciones (uuid, tipo, fecha, total) VALUES ('vieja', 'venta', '2026-11-26T10:00:00', 5)")
            }
        }
        val s = stockEn(ruta)
        assertTrue(s.abierta)
        assertEquals(4, s.operaciones().size)
    }
}
