// La base de datos del gestor: el mismo archivo stock.db, el mismo esquema y las mismas reglas que nucleo/db.cpp,
// db_operaciones.cpp, db_sinc.cpp y db_importacion.cpp de la PC (las pruebas cruzadas lo comparan con el C++).
//
// Esquema 4 (la 2.2.0). Para poder sincronizar, cada producto, columna, venta/compra y ajuste de stock tiene:
//   uuid        el mismo en todos los dispositivos
//   modificado  cuándo se cambió por última vez (milisegundos) y autor = qué dispositivo
//   cambio      número de cambio local (1, 2, 3...): «mandame lo que cambió después del 120»
//   borrado     (productos y columnas) no se borra de verdad: se marca, así el otro dispositivo se entera
// La CANTIDAD no viaja: es la suma de los movimientos (ajustes + compras − ventas), que nunca se pisan.
package ar.gestorstock.app.nucleo

import com.sebastian.comun.sinc.BaseSinc
import com.sebastian.comun.sinc.Par
import com.sebastian.comun.sinc.ResultadoAplicar
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.security.MessageDigest
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.time.temporal.ChronoUnit
import java.util.Base64
import java.util.TreeMap
import java.util.UUID

class Stock(val ruta: String, abrirBd: (String) -> Bd) : BaseSinc {
    companion object {
        const val VERSION_ESQUEMA = 4
        private val FORMATO_ISO: DateTimeFormatter = DateTimeFormatter.ofPattern("uuuu-MM-dd'T'HH:mm:ss")
        private val FORMATO_DIA: DateTimeFormatter = DateTimeFormatter.ofPattern("dd/MM/uuuu")

        private const val COLUMNAS_SINC =
            " modificado INTEGER NOT NULL DEFAULT 0, autor TEXT NOT NULL DEFAULT '', cambio INTEGER NOT NULL DEFAULT 0"

        private val ESQUEMA = listOf(
            "CREATE TABLE IF NOT EXISTS config ( clave TEXT PRIMARY KEY, valor TEXT NOT NULL)",
            "CREATE TABLE IF NOT EXISTS productos ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE, codigo TEXT," +
                " nombre TEXT NOT NULL, categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0)," +
                " stock_minimo INTEGER NOT NULL DEFAULT 0, proveedor TEXT NOT NULL DEFAULT '', vencimiento TEXT," +
                " medida_bolsa TEXT NOT NULL DEFAULT '', notas TEXT NOT NULL DEFAULT ''," + COLUMNAS_SINC + "," +
                " borrado INTEGER NOT NULL DEFAULT 0)",
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_productos_codigo ON productos(codigo) WHERE codigo IS NOT NULL AND borrado = 0",
            "CREATE INDEX IF NOT EXISTS idx_productos_cambio ON productos(cambio)",
            "CREATE TABLE IF NOT EXISTS precios ( id INTEGER PRIMARY KEY AUTOINCREMENT," +
                " producto_id INTEGER NOT NULL REFERENCES productos(id) ON DELETE CASCADE, orden INTEGER NOT NULL DEFAULT 0," +
                " presentacion TEXT NOT NULL DEFAULT '', precio REAL NOT NULL)",
            "CREATE INDEX IF NOT EXISTS idx_precios_producto ON precios(producto_id)",
            "CREATE TABLE IF NOT EXISTS columnas ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE," +
                " clave TEXT NOT NULL DEFAULT '', nombre TEXT NOT NULL, tipo TEXT NOT NULL DEFAULT 'texto'," +
                " orden INTEGER NOT NULL DEFAULT 0, visible INTEGER NOT NULL DEFAULT 1," + COLUMNAS_SINC + "," +
                " borrado INTEGER NOT NULL DEFAULT 0)",
            "CREATE INDEX IF NOT EXISTS idx_columnas_cambio ON columnas(cambio)",
            "CREATE TABLE IF NOT EXISTS valores_extra ( producto_id INTEGER NOT NULL REFERENCES productos(id) ON DELETE CASCADE," +
                " columna_id INTEGER NOT NULL REFERENCES columnas(id) ON DELETE CASCADE, valor TEXT NOT NULL," +
                " PRIMARY KEY (producto_id, columna_id))",
            "CREATE TABLE IF NOT EXISTS operaciones ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE," +
                " tipo TEXT NOT NULL CHECK (tipo IN ('venta', 'compra')), fecha TEXT NOT NULL, total REAL NOT NULL DEFAULT 0," +
                COLUMNAS_SINC + ")",
            "CREATE INDEX IF NOT EXISTS idx_operaciones_cambio ON operaciones(cambio)",
            "CREATE TABLE IF NOT EXISTS operacion_items ( id INTEGER PRIMARY KEY AUTOINCREMENT," +
                " operacion_id INTEGER NOT NULL REFERENCES operaciones(id) ON DELETE CASCADE, producto_id INTEGER," +
                " producto_uuid TEXT NOT NULL DEFAULT '', nombre TEXT NOT NULL, presentacion TEXT NOT NULL DEFAULT ''," +
                " cantidad INTEGER NOT NULL, precio_unitario REAL NOT NULL DEFAULT 0)",
            "CREATE INDEX IF NOT EXISTS idx_items_operacion ON operacion_items(operacion_id)",
            "CREATE INDEX IF NOT EXISTS idx_items_producto ON operacion_items(producto_uuid)",
            "CREATE TABLE IF NOT EXISTS ajustes_stock ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE," +
                " producto_uuid TEXT NOT NULL, delta INTEGER NOT NULL, fecha TEXT NOT NULL, motivo TEXT NOT NULL DEFAULT ''," +
                COLUMNAS_SINC + ")",
            "CREATE INDEX IF NOT EXISTS idx_ajustes_producto ON ajustes_stock(producto_uuid)",
            "CREATE INDEX IF NOT EXISTS idx_ajustes_cambio ON ajustes_stock(cambio)",
            // Cierres de caja (2.17.0). Las versiones anteriores no conocen esta tabla y la dejan como está
            "CREATE TABLE IF NOT EXISTS cierres_caja ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE," +
                " desde TEXT NOT NULL DEFAULT '', fecha TEXT NOT NULL DEFAULT '', inicial REAL NOT NULL DEFAULT 0," +
                " efectivo REAL NOT NULL DEFAULT 0, salidas REAL NOT NULL DEFAULT 0, contado REAL NOT NULL DEFAULT 0," +
                " queda REAL NOT NULL DEFAULT 0, nota TEXT NOT NULL DEFAULT ''," + COLUMNAS_SINC + ", borrado INTEGER NOT NULL DEFAULT 0)",
            "CREATE INDEX IF NOT EXISTS idx_cierres_cambio ON cierres_caja(cambio)",
            // Fotos de los productos (2.20.0): uuid = «foto-<uuid del producto>». falta = 1: se sabe que hay una (o una más
            // nueva) pero todavía no llegó de la PC. Las versiones anteriores no conocen esta tabla y la dejan como está
            "CREATE TABLE IF NOT EXISTS fotos ( id INTEGER PRIMARY KEY AUTOINCREMENT, uuid TEXT NOT NULL UNIQUE," + COLUMNAS_SINC + "," +
                " borrado INTEGER NOT NULL DEFAULT 0, falta INTEGER NOT NULL DEFAULT 0, datos BLOB)",
            "CREATE INDEX IF NOT EXISTS idx_fotos_cambio ON fotos(cambio)",
            "CREATE TABLE IF NOT EXISTS pares ( dispositivo TEXT PRIMARY KEY, nombre TEXT NOT NULL DEFAULT ''," +
                " secreto TEXT NOT NULL, host TEXT NOT NULL DEFAULT '', puerto INTEGER NOT NULL DEFAULT 0," +
                " enviado INTEGER NOT NULL DEFAULT 0, recibido INTEGER NOT NULL DEFAULT 0, ultima_sinc TEXT NOT NULL DEFAULT '')",
        )

        // El esquema de la 2.1.0 y anteriores: solo para llevar bases viejas hasta él antes de rehacerlas
        private val ESQUEMA_ANTERIOR = listOf(
            "CREATE TABLE IF NOT EXISTS productos ( id INTEGER PRIMARY KEY AUTOINCREMENT, codigo TEXT UNIQUE, nombre TEXT NOT NULL," +
                " categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0)," +
                " stock_minimo INTEGER NOT NULL DEFAULT 0, proveedor TEXT NOT NULL DEFAULT '', vencimiento TEXT," +
                " medida_bolsa TEXT NOT NULL DEFAULT '', notas TEXT NOT NULL DEFAULT '')",
            "CREATE TABLE IF NOT EXISTS precios ( id INTEGER PRIMARY KEY AUTOINCREMENT," +
                " producto_id INTEGER NOT NULL REFERENCES productos(id) ON DELETE CASCADE, orden INTEGER NOT NULL DEFAULT 0," +
                " presentacion TEXT NOT NULL DEFAULT '', precio REAL NOT NULL)",
            "CREATE TABLE IF NOT EXISTS operaciones ( id INTEGER PRIMARY KEY AUTOINCREMENT," +
                " tipo TEXT NOT NULL CHECK (tipo IN ('venta', 'compra')), fecha TEXT NOT NULL, total REAL NOT NULL DEFAULT 0)",
            "CREATE TABLE IF NOT EXISTS operacion_items ( id INTEGER PRIMARY KEY AUTOINCREMENT," +
                " operacion_id INTEGER NOT NULL REFERENCES operaciones(id) ON DELETE CASCADE, producto_id INTEGER," +
                " nombre TEXT NOT NULL, presentacion TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL," +
                " precio_unitario REAL NOT NULL DEFAULT 0)",
        )

        private class ColumnaBase(val clave: String, val nombre: String, val tipo: TipoColumna, val visible: Boolean)

        // Las columnas con las que arranca una base (en este orden; «Notas» queda oculta)
        private val COLUMNAS_BASE = listOf(
            ColumnaBase(CLAVE_CODIGO, "Código", TipoColumna.Texto, true),
            ColumnaBase(CLAVE_NOMBRE, "Nombre", TipoColumna.Texto, true),
            ColumnaBase(CLAVE_PRECIOS, "Precios", TipoColumna.Precios, true),
            ColumnaBase(CLAVE_CATEGORIA, "Categoría", TipoColumna.Texto, true),
            ColumnaBase(CLAVE_PROVEEDOR, "Proveedor", TipoColumna.Texto, true),
            ColumnaBase(CLAVE_CANTIDAD, "Cantidad", TipoColumna.Entero, true),
            ColumnaBase(CLAVE_MEDIDA, "Medida bolsa", TipoColumna.Texto, true),
            ColumnaBase(CLAVE_VENCIMIENTO, "Vencimiento", TipoColumna.Fecha, true),
            ColumnaBase(CLAVE_STOCK_MIN, "Stock mín.", TipoColumna.Entero, true),
            ColumnaBase(CLAVE_NOTAS, "Notas", TipoColumna.Texto, false),
        )

        private const val SELECT_PRODUCTO =
            "SELECT id, uuid, codigo, nombre, categoria, cantidad, stock_minimo, proveedor, vencimiento, medida_bolsa, notas FROM productos "
        private const val SELECT_COLUMNA = "SELECT id, uuid, clave, nombre, tipo, orden, visible FROM columnas "

        const val MAX_FOTO = 400 * 1024
        fun fotoValida(jpg: ByteArray) = jpg.size <= MAX_FOTO && jpg.size > 3 &&
            jpg[0] == 0xFF.toByte() && jpg[1] == 0xD8.toByte() && jpg[2] == 0xFF.toByte()

        private const val PREFIJO_PIDE = "pide-"           // no es un cierre ni una foto: ver pedirLoAnterior
        private const val PREFIJO_FOTO = "foto-"
        private const val PREFIJO_PIDE_FOTOS = "fpide-"
        // Lo que pueden sumar las fotos en un mensaje, ya en base64: cientos de una vez no entrarían en la memoria
        private const val FOTOS_POR_MENSAJE = 6L * 1024 * 1024
        private const val DIAS_VENTAS_PEDIDO = 56          // qué comprar: se miran las ventas de las últimas 8 semanas
        private const val DIAS_MINIMOS_PEDIDO = 14         // con menos días, una venta suelta parecería un montón
        private fun ahora() = System.currentTimeMillis()
        private fun uuidNuevo() = UUID.randomUUID().toString()

        // De «div-U-<clave>-c»: U y la clave (ver cobrar). null si la venta no salió de dividir otra
        private class Division(val origen: String, val clave: String)
        private const val LARGO_CLAVE = 8
        private const val LARGO_FINAL = LARGO_CLAVE + 3           // «-<clave>-c»
        private fun divisionDe(uuid: String): Division? {
            if (!uuid.startsWith("div-") || uuid.length <= 4 + LARGO_FINAL) return null
            return Division(uuid.substring(4, uuid.length - LARGO_FINAL), uuid.substring(uuid.length - LARGO_FINAL + 1, uuid.length - 2))
        }
        private fun claveDivision(renglones: List<Int>, recargo: Double): String =
            MessageDigest.getInstance("SHA-1").digest((renglones.joinToString(",") + "|" + Math.round(recargo * 100)).toByteArray())
                .joinToString("") { "%02x".format(it) }.take(LARGO_CLAVE)

        fun fechaAhora(): String = LocalDateTime.now().truncatedTo(ChronoUnit.SECONDS).format(FORMATO_ISO)

        /** codigo y vencimiento: vacío = NULL (así los códigos vacíos no chocan entre sí). */
        private fun textoONulo(s: String): String? = s.ifEmpty { null }

        /** ¿Gana la versión remota? La más nueva; si son del mismo milisegundo, decide el autor (igual en los dos lados). */
        internal fun ganaRemota(modRemoto: Long, autorRemoto: String, modLocal: Long, autorLocal: String) =
            if (modRemoto != modLocal) modRemoto > modLocal else autorRemoto > autorLocal

        private fun mensajeDeError(e: Exception): String {
            val msg = e.message ?: ""
            return if (msg.contains("UNIQUE", ignoreCase = true)) "Ya existe un producto con ese código." else msg
        }

        private fun leerProducto(f: Fila) = Producto(
            id = f.entero(0), uuid = f.texto(1), codigo = f.texto(2), nombre = f.texto(3), categoria = f.texto(4),
            cantidad = f.entero(5).toInt(), stockMinimo = f.entero(6).toInt(), proveedor = f.texto(7), vencimiento = f.texto(8),
            medidaBolsa = f.texto(9), notas = f.texto(10),
        )

        private fun leerColumna(f: Fila) = Columna(
            id = f.entero(0), uuid = f.texto(1), clave = f.texto(2), nombre = f.texto(3), tipo = TipoColumna.deTexto(f.texto(4)),
            orden = f.entero(5).toInt(), visible = f.entero(6) != 0L,
        )

        // Lectura del JSON como QJsonValue: lo que no es del tipo esperado vale "" o 0
        private fun JSONObject.txt(k: String) = opt(k) as? String ?: ""
        private fun JSONObject.ent(k: String): Long = (opt(k) as? Number)?.toLong() ?: 0L
        private fun JSONObject.real(k: String): Double = (opt(k) as? Number)?.toDouble() ?: 0.0
        private fun JSONObject.arreglo(k: String): JSONArray = opt(k) as? JSONArray ?: JSONArray()
        private fun JSONObject.objeto(k: String): JSONObject = opt(k) as? JSONObject ?: JSONObject()
    }

    private var bd: Bd? = null
    var abierta = false
        private set
    var errorApertura = ""
        private set
    override var dispositivo = ""
        private set

    init {
        try {
            if (ruta != ":memory:") File(ruta).absoluteFile.parentFile?.mkdirs()
            val b = abrirBd(ruta)
            bd = b
            b.ejecutar("PRAGMA foreign_keys = ON")
            val version = b.valorEntero("PRAGMA user_version") ?: 0
            if (version > VERSION_ESQUEMA) throw ErrorBD("La base es de una versión más nueva del programa. Actualizá Gestor de Stock.")
            val sinCierres = !existeTabla("cierres_caja")
            val sinFotos = !existeTabla("fotos")
            if (existeTabla("productos") && version < 4) {          // base de la 2.1.0 o anterior
                if (ruta != ":memory:") {
                    // Por las dudas: copia de la base tal como estaba, antes de rehacerla
                    val copia = File(File(ruta).absoluteFile.parentFile, "backups/antes_de_actualizar_" +
                        LocalDateTime.now().format(DateTimeFormatter.ofPattern("uuuuMMdd_HHmmss")) + ".db").path
                    val r = backup(copia)
                    if (!r.ok) throw ErrorBD("No se pudo hacer la copia de seguridad antes de actualizar la base: " + r.error)
                }
                llevarAEsquema3()
                migrarDesdeEsquema3()
            } else {
                crearEsquema()
            }
            b.ejecutar("PRAGMA foreign_keys = ON")

            dispositivo = config("dispositivo")
            if (dispositivo.isEmpty()) {
                dispositivo = uuidNuevo()
                fijarConfigLocal("dispositivo", dispositivo)
            }
            if ((b.valorEntero("SELECT COUNT(*) FROM columnas") ?: 0) == 0L) b.transaccion { crearColumnasBase() }
            asegurarColumnaGanancia()
            asegurarColumnasOperaciones()
            if (sinCierres) pedirLoAnterior("cierres_caja")
            if (sinFotos) pedirLoAnterior("fotos")
            abierta = true
        } catch (e: Exception) {
            errorApertura = e.message ?: e.toString()
        }
    }

    private val db: Bd get() = bd ?: throw ErrorBD(errorApertura.ifEmpty { "La base no está abierta." })

    fun cerrar() { runCatching { bd?.cerrar() }; bd = null; abierta = false }

    private fun existeTabla(nombre: String) =
        (db.valorEntero("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name = ?", nombre) ?: 0) > 0

    private fun crearEsquema() {
        for (sql in ESQUEMA) db.ejecutar(sql)
        db.ejecutar("PRAGMA user_version = $VERSION_ESQUEMA")
    }

    private fun columnasDeTabla(tabla: String): Set<String> {
        val cols = HashSet<String>()
        db.consultar("PRAGMA table_info($tabla)") { cols += it.texto(1) }
        return cols
    }

    // Bases de versiones muy viejas: se llevan al esquema de la 2.1.0 para después rehacerlas (igual que la PC)
    private fun llevarAEsquema3() {
        for (sql in ESQUEMA_ANTERIOR) db.ejecutar(sql)
        val cols = columnasDeTabla("productos")
        val version = db.valorEntero("PRAGMA user_version") ?: 0
        db.transaccion {
            val nuevas = listOf("proveedor" to "TEXT NOT NULL DEFAULT ''", "vencimiento" to "TEXT",
                "medida_bolsa" to "TEXT NOT NULL DEFAULT ''", "notas" to "TEXT NOT NULL DEFAULT ''")
            for ((nombre, definicion) in nuevas) if (nombre !in cols) db.ejecutar("ALTER TABLE productos ADD COLUMN $nombre $definicion")
            if (version < 2 && "precio" in cols) {          // antes había un único precio por producto
                val conMedida = "peso_bolsa" in cols && "unidad" in cols
                val filas = mutableListOf<Triple<Long, Double, String>>()
                db.consultar("SELECT id, precio, ${if (conMedida) "peso_bolsa, unidad" else "0, ''"} FROM productos WHERE precio > 0") { f ->
                    val peso = f.real(2)
                    val etiqueta = if (peso > 0) numeroG(peso, 6) + " " + f.texto(3) else ""
                    filas += Triple(f.entero(0), f.real(1), etiqueta)
                }
                for ((id, precio, etiqueta) in filas)
                    db.ejecutar("INSERT INTO precios (producto_id, orden, presentacion, precio) VALUES (?, 0, ?, ?)", id, etiqueta, precio)
            }
            if (version < 3) db.ejecutar("PRAGMA user_version = 3")
        }
    }

    // 2.1.0 -> 2.2.0: las tablas se rehacen con uuid, marcas de cambio y borrado lógico. Todo o nada.
    private fun migrarDesdeEsquema3() {
        db.ejecutar("PRAGMA foreign_keys = OFF")
        db.transaccion {
            for (tabla in listOf("productos", "precios", "operaciones", "operacion_items"))
                db.ejecutar("ALTER TABLE $tabla RENAME TO ${tabla}_v3")
            db.ejecutar("DROP INDEX IF EXISTS idx_precios_producto")
            db.ejecutar("DROP INDEX IF EXISTS idx_items_operacion")
            for (sql in ESQUEMA) db.ejecutar(sql)

            dispositivo = uuidNuevo()
            fijarConfigLocal("dispositivo", dispositivo)
            val mod = ahora()

            val uuidDe = LinkedHashMap<Long, String>()
            class Viejo(val id: Long, val datos: List<Any?>)
            val viejos = mutableListOf<Viejo>()
            db.consultar("SELECT id, codigo, nombre, categoria, cantidad, stock_minimo, proveedor, vencimiento, medida_bolsa, notas " +
                "FROM productos_v3 ORDER BY id") { f ->
                viejos += Viejo(f.entero(0), listOf(textoONulo(f.texto(1)), f.texto(2), f.texto(3), maxOf(0L, f.entero(4)),
                    f.entero(5), f.texto(6), textoONulo(f.texto(7)), f.texto(8), f.texto(9)))
            }
            for (v in viejos) {
                val uuid = uuidNuevo()
                uuidDe[v.id] = uuid
                db.ejecutar("INSERT INTO productos (id, uuid, codigo, nombre, categoria, cantidad, stock_minimo, proveedor, vencimiento, " +
                    "medida_bolsa, notas, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    v.id, uuid, *v.datos.toTypedArray(), mod, dispositivo, siguienteCambio())
            }
            db.ejecutar("INSERT INTO precios (id, producto_id, orden, presentacion, precio) " +
                "SELECT id, producto_id, orden, presentacion, precio FROM precios_v3 WHERE producto_id IN (SELECT id FROM productos)")

            val ops = mutableListOf<List<Any?>>()
            db.consultar("SELECT id, tipo, fecha, total FROM operaciones_v3 ORDER BY id") { f ->
                ops += listOf(f.entero(0), f.texto(1), f.texto(2), f.real(3))
            }
            for (o in ops)
                db.ejecutar("INSERT INTO operaciones (id, uuid, tipo, fecha, total, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                    o[0], uuidNuevo(), o[1], o[2], o[3], mod, dispositivo, siguienteCambio())
            db.ejecutar("INSERT INTO operacion_items (id, operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, precio_unitario) " +
                "SELECT i.id, i.operacion_id, i.producto_id, COALESCE(p.uuid, ''), i.nombre, i.presentacion, i.cantidad, i.precio_unitario " +
                "FROM operacion_items_v3 i LEFT JOIN productos p ON p.id = i.producto_id " +
                "WHERE i.operacion_id IN (SELECT id FROM operaciones)")

            // Lo que ya estaba cargado y no se explica con las ventas y compras anotadas queda como «stock inicial»
            for ((id, uuid) in uuidDe) {
                val operado = db.valorEntero("SELECT COALESCE(SUM(CASE o.tipo WHEN 'compra' THEN i.cantidad ELSE -i.cantidad END), 0) " +
                    "FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id WHERE i.producto_uuid = ?", uuid) ?: 0
                val actual = db.valorEntero("SELECT cantidad FROM productos WHERE id = ?", id) ?: 0
                if (actual - operado != 0L) anotarAjuste(uuid, actual - operado, "Stock inicial")
            }

            crearColumnasBase()
            for (tabla in listOf("operacion_items_v3", "operaciones_v3", "precios_v3", "productos_v3")) db.ejecutar("DROP TABLE $tabla")
            db.ejecutar("PRAGMA user_version = $VERSION_ESQUEMA")
        }
        db.ejecutar("PRAGMA foreign_keys = ON")
    }

    // Sin transacción propia: la llaman la apertura y la migración, que ya tienen la suya
    private fun crearColumnasBase() {
        COLUMNAS_BASE.forEachIndexed { orden, c ->
            // Mismo uuid, misma fecha (1) y sin autor en todos los dispositivos: no se duplican al sincronizar
            db.ejecutar("INSERT INTO columnas (uuid, clave, nombre, tipo, orden, visible, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, 1, '', ?)",
                "col-" + c.clave, c.clave, c.nombre, c.tipo.texto, orden, if (c.visible) 1 else 0, siguienteCambio())
        }
    }

    // «Ganancia %»: se agrega una sola vez (fecha 1 y sin autor: la PC y el celular la crean idéntica), oculta
    private fun asegurarColumnaGanancia() {
        if ((db.valorEntero("SELECT COUNT(*) FROM columnas WHERE uuid = ?", UUID_COLUMNA_GANANCIA) ?: 0) > 0) return
        db.transaccion {
            val orden = db.valorEntero("SELECT COALESCE(MAX(orden), -1) + 1 FROM columnas") ?: 0
            db.ejecutar("INSERT INTO columnas (uuid, clave, nombre, tipo, orden, visible, modificado, autor, cambio) VALUES (?, '', ?, ?, ?, 0, 1, '', ?)",
                UUID_COLUMNA_GANANCIA, "Ganancia %", TipoColumna.Numero.texto, orden, siguienteCambio())
        }
    }

    // 2.10.0/2.11.0: anulada, medio de pago, cliente, descuento y recargo, con ALTER TABLE y SIN cambiar el esquema
    private fun asegurarColumnasOperaciones() {
        val cols = columnasDeTabla("operaciones")
        val nuevas = listOf("anulada" to "TEXT NOT NULL DEFAULT ''", "medio_pago" to "TEXT NOT NULL DEFAULT ''",
            "cliente" to "TEXT NOT NULL DEFAULT ''", "descuento" to "REAL NOT NULL DEFAULT 0", "recargo" to "REAL NOT NULL DEFAULT 0",
            // 2.14.0: se cobra después, y cuándo se cobró
            "pendiente" to "INTEGER NOT NULL DEFAULT 0", "cobrada" to "TEXT NOT NULL DEFAULT ''")
        if (nuevas.all { it.first in cols }) return
        db.transaccion {
            for ((nombre, definicion) in nuevas) if (nombre !in cols) db.ejecutar("ALTER TABLE operaciones ADD COLUMN $nombre $definicion")
            // Si la PC se actualizó antes, acá pudieron llegar ventas pendientes que se guardaron como comunes. Se
            // vuelven a mandar las que podrían serlo (con cliente y desde que existe la 2.14.0): la PC ve que les falta
            // «pend» y las devuelve completas (ver aplicarOperacion). Las que eran comunes quedan igual en los dos
            if ("pendiente" !in cols) {
                val ids = mutableListOf<Long>()
                db.consultar("SELECT id FROM operaciones WHERE tipo = 'venta' AND cliente != '' AND fecha >= '2026-12-22' ORDER BY id") { ids += it.entero(0) }
                for (id in ids) db.ejecutar("UPDATE operaciones SET cambio = ? WHERE id = ?", siguienteCambio(), id)
            }
        }
    }

    // Una tabla nueva (cierres_caja, 2.17.0; fotos, 2.20.0): si la PC se actualizó antes, lo suyo ya pudo pasar por acá sin
    // que se guardara. Esta fila, que no es ni un cierre ni una foto, se lo pide (ver aplicarCierre y aplicarFoto)
    private fun pedirLoAnterior(tabla: String) {
        if ((db.valorEntero("SELECT COUNT(*) FROM pares") ?: 0) == 0L) return
        db.transaccion { marcar(tabla, db.insertar("INSERT INTO $tabla (uuid, borrado) VALUES (?, 1)", PREFIJO_PIDE + dispositivo)) }
    }

    private fun config(clave: String, porDefecto: String = ""): String =
        db.valorTexto("SELECT valor FROM config WHERE clave = ?", clave) ?: porDefecto

    private fun fijarConfigLocal(clave: String, valor: String) {
        db.ejecutar("INSERT INTO config (clave, valor) VALUES (?, ?) ON CONFLICT(clave) DO UPDATE SET valor = excluded.valor", clave, valor)
    }

    private fun siguienteCambio(): Long {
        val n = (config("secuencia", "0").toLongOrNull() ?: 0L) + 1
        fijarConfigLocal("secuencia", n.toString())
        return n
    }

    override fun secuencia(): Long = try { config("secuencia", "0").toLongOrNull() ?: 0L } catch (_: Exception) { 0L }

    /** Cambio local: fecha (nunca más vieja que la que reemplaza), autor y número de cambio. */
    private fun marcar(tabla: String, id: Long) {
        db.ejecutar("UPDATE $tabla SET modificado = MAX(?, modificado + 1), autor = ?, cambio = ? WHERE id = ?",
            ahora(), dispositivo, siguienteCambio(), id)
    }

    override val nombreDispositivo: String
        get() = try { config("nombre_dispositivo", "Celular") } catch (_: Exception) { "" }

    fun setNombreDispositivo(nombre: String) {
        runCatching { fijarConfigLocal("nombre_dispositivo", nombre.simplificado()) }
    }

    private inline fun intentar(idError: Long, mensaje: (Exception) -> String = { it.message ?: it.toString() },
                                bloque: () -> Resultado): Resultado =
        try { bloque() } catch (e: Exception) { Resultado(false, mensaje(e), idError) }

    // ====================================================================== columnas

    fun columnas(): List<Columna> = try {
        val lista = mutableListOf<Columna>()
        db.consultar(SELECT_COLUMNA + "WHERE borrado = 0 ORDER BY orden, id") { lista += leerColumna(it) }
        lista
    } catch (_: Exception) { emptyList() }

    fun columnasQuitadas(): List<Columna> = try {
        val lista = mutableListOf<Columna>()
        db.consultar(SELECT_COLUMNA + "WHERE borrado = 1 AND clave != '' ORDER BY id") { lista += leerColumna(it) }
        lista
    } catch (_: Exception) { emptyList() }

    fun columna(id: Long): Columna? = try {
        var c: Columna? = null
        db.consultar(SELECT_COLUMNA + "WHERE id = ? AND borrado = 0", id) { if (c == null) c = leerColumna(it) }
        c
    } catch (_: Exception) { null }

    fun columnaPorClave(clave: String): Columna? = try {
        var c: Columna? = null
        db.consultar(SELECT_COLUMNA + "WHERE clave = ? AND borrado = 0", clave) { if (c == null) c = leerColumna(it) }
        c
    } catch (_: Exception) { null }

    /** ¿Una de las que trae el programa sigue puesta? */
    fun columnaActiva(clave: String): Boolean = try {
        (db.valorEntero("SELECT COUNT(*) FROM columnas WHERE clave = ? AND borrado = 0", clave) ?: 0) > 0
    } catch (_: Exception) { true }

    private fun nombreDeColumnaOcupado(columnas: List<Columna>, nombre: String, excepto: Long): Boolean {
        val buscado = normalizarBusqueda(nombre.simplificado())
        return columnas.any { it.id != excepto && normalizarBusqueda(it.nombre.simplificado()) == buscado }
    }

    private fun tipoPropioValido(tipo: TipoColumna) = tipo == TipoColumna.Texto || tipo == TipoColumna.Numero || tipo == TipoColumna.Fecha

    fun agregarColumna(nombre: String, tipo: TipoColumna): Resultado {
        val n = nombre.simplificado()
        if (n.isEmpty()) return Resultado(false, "La columna necesita un nombre.")
        if (!tipoPropioValido(tipo)) return Resultado(false, "Las columnas propias pueden ser de texto, número o fecha.")
        if (nombreDeColumnaOcupado(columnas(), n, 0)) return Resultado(false, "Ya hay una columna con ese nombre.")
        return intentar(0) {
            db.transaccion {
                val orden = db.valorEntero("SELECT COALESCE(MAX(orden), -1) + 1 FROM columnas WHERE borrado = 0") ?: 0
                val id = db.insertar("INSERT INTO columnas (uuid, clave, nombre, tipo, orden, visible) VALUES (?, '', ?, ?, ?, 1)",
                    uuidNuevo(), n, tipo.texto, orden)
                marcar("columnas", id)
                Resultado(true, id = id)
            }
        }
    }

    fun renombrarColumna(id: Long, nombre: String): Resultado {
        val n = nombre.simplificado()
        if (n.isEmpty()) return Resultado(false, "La columna necesita un nombre.", id)
        val existentes = columnas()
        val actual = columna(id) ?: return Resultado(false, "La columna ya no existe.", id)
        if (nombreDeColumnaOcupado(existentes, n, id)) return Resultado(false, "Ya hay una columna con ese nombre.", id)
        if (n == actual.nombre) return Resultado(true, id = id)
        return intentar(id) {
            db.transaccion {
                db.ejecutar("UPDATE columnas SET nombre = ? WHERE id = ?", n, id)
                marcar("columnas", id)
            }
            Resultado(true, id = id)
        }
    }

    fun cambiarTipoColumna(id: Long, tipo: TipoColumna): Resultado {
        val actual = columna(id) ?: return Resultado(false, "La columna ya no existe.", id)
        if (!actual.propia) return Resultado(false, "«${actual.nombre}» es una columna del programa: no se le puede cambiar el tipo.", id)
        if (!tipoPropioValido(tipo)) return Resultado(false, "Las columnas propias pueden ser de texto, número o fecha.", id)
        if (tipo == actual.tipo) return Resultado(true, id = id)
        return intentar(id) {
            db.transaccion {
                db.ejecutar("UPDATE columnas SET tipo = ? WHERE id = ?", tipo.texto, id)
                marcar("columnas", id)
            }
            Resultado(true, id = id)
        }
    }

    fun mostrarColumna(id: Long, visible: Boolean): Resultado {
        val actual = columna(id) ?: return Resultado(false, "La columna ya no existe.", id)
        if (!visible && actual.clave == CLAVE_NOMBRE)
            return Resultado(false, "El nombre siempre se ve: sin él no se sabría de qué producto es cada renglón.", id)
        if (actual.visible == visible) return Resultado(true, id = id)
        return intentar(id) {
            db.transaccion {
                db.ejecutar("UPDATE columnas SET visible = ? WHERE id = ?", if (visible) 1 else 0, id)
                marcar("columnas", id)
            }
            Resultado(true, id = id)
        }
    }

    // Se renumera todo: 0, 1, 2... (solo se marcan como cambiadas las que cambian)
    private fun guardarOrdenDeColumnas(lista: List<Columna>) {
        lista.forEachIndexed { i, c ->
            if (c.orden == i) return@forEachIndexed
            db.ejecutar("UPDATE columnas SET orden = ? WHERE id = ?", i, c.id)
            marcar("columnas", c.id)
        }
    }

    fun moverColumna(id: Long, posicion: Int): Resultado {
        val lista = columnas().toMutableList()
        val actual = lista.indexOfFirst { it.id == id }
        if (actual < 0) return Resultado(false, "La columna ya no existe.", id)
        val pos = posicion.coerceIn(0, lista.size - 1)
        if (pos == actual) return Resultado(true, id = id)
        lista.add(pos, lista.removeAt(actual))
        return intentar(id) {
            db.transaccion { guardarOrdenDeColumnas(lista) }
            Resultado(true, id = id)
        }
    }

    fun ordenarColumnas(ids: List<Long>): Resultado {
        val actuales = columnas()
        val lista = mutableListOf<Columna>()
        for (id in ids) actuales.firstOrNull { it.id == id }?.let { lista += it }
        for (c in actuales) if (lista.none { it.id == c.id }) lista += c
        return intentar(0) {
            db.transaccion { guardarOrdenDeColumnas(lista) }
            Resultado(true)
        }
    }

    fun eliminarColumna(id: Long): Resultado {
        val c = columna(id) ?: return Resultado(false, "La columna ya no existe.", id)
        if (c.esencial)
            return Resultado(false, "La columna «${c.nombre}» no se puede eliminar: el programa la necesita para vender, comprar y buscar. " +
                "Si no querés verla, podés ocultarla.", id)
        return intentar(id) {
            db.transaccion {
                if (c.propia) db.ejecutar("DELETE FROM valores_extra WHERE columna_id = ?", id)
                db.ejecutar("UPDATE columnas SET borrado = 1 WHERE id = ?", id)
                marcar("columnas", id)
            }
            Resultado(true, id = id)
        }
    }

    fun restaurarColumna(id: Long): Resultado = intentar(id) {
        val hay = db.valorEntero("SELECT id FROM columnas WHERE id = ? AND borrado = 1 AND clave != ''", id) != null
        if (!hay) return@intentar Resultado(false, "Esa columna no se puede volver a poner.", id)
        db.transaccion {
            val orden = db.valorEntero("SELECT COALESCE(MAX(orden), -1) + 1 FROM columnas WHERE borrado = 0") ?: 0
            db.ejecutar("UPDATE columnas SET borrado = 0, visible = 1, orden = ? WHERE id = ?", orden, id)
            marcar("columnas", id)
        }
        Resultado(true, id = id)
    }

    // ====================================================================== lectura de productos

    /** Todos los productos (sin los borrados), por nombre; el filtro busca también por precio. */
    fun listar(filtro: String = ""): List<Producto> {
        val productos = try {
            val lista = mutableListOf<Producto>()
            val posicion = HashMap<Long, Int>()
            db.consultar(SELECT_PRODUCTO + "WHERE borrado = 0 ORDER BY nombre COLLATE NOCASE") {
                lista += leerProducto(it)
                posicion[lista.last().id] = lista.size - 1
            }
            val precios = HashMap<Long, MutableList<Precio>>()
            db.consultar("SELECT producto_id, presentacion, precio FROM precios ORDER BY producto_id, orden, id") { f ->
                if (f.entero(0) in posicion) precios.getOrPut(f.entero(0)) { mutableListOf() } += Precio(f.texto(1), f.real(2))
            }
            val extras = HashMap<Long, MutableMap<String, String>>()
            db.consultar("SELECT v.producto_id, c.uuid, v.valor FROM valores_extra v JOIN columnas c ON c.id = v.columna_id WHERE c.borrado = 0") { f ->
                if (f.entero(0) in posicion) extras.getOrPut(f.entero(0)) { LinkedHashMap() }[f.texto(1)] = f.texto(2)
            }
            lista.map { p -> p.copy(precios = precios[p.id] ?: emptyList(), extra = extras[p.id] ?: emptyMap()) }
        } catch (_: Exception) { return emptyList() }
        return filtrarProductos(productos, filtro)
    }

    private fun completarProducto(p: Producto): Producto {
        val precios = mutableListOf<Precio>()
        db.consultar("SELECT presentacion, precio FROM precios WHERE producto_id = ? ORDER BY orden, id", p.id) {
            precios += Precio(it.texto(0), it.real(1))
        }
        val extra = LinkedHashMap<String, String>()
        db.consultar("SELECT c.uuid, v.valor FROM valores_extra v JOIN columnas c ON c.id = v.columna_id " +
            "WHERE v.producto_id = ? AND c.borrado = 0", p.id) { extra[it.texto(0)] = it.texto(1) }
        return p.copy(precios = precios, extra = extra)
    }

    private fun productoDonde(condicion: String, valor: Any): Producto? = try {
        var p: Producto? = null
        db.consultar(SELECT_PRODUCTO + "WHERE $condicion = ? AND borrado = 0", valor) { if (p == null) p = leerProducto(it) }
        p?.let { completarProducto(it) }
    } catch (_: Exception) { null }

    fun obtener(id: Long): Producto? = productoDonde("id", id)
    fun obtenerPorUuid(uuid: String): Producto? = productoDonde("uuid", uuid)

    /** El código exacto (lector de códigos de barras). */
    fun obtenerPorCodigo(codigo: String): Producto? {
        val c = codigo.trim()
        if (c.isEmpty()) return null
        return try {
            db.valorEntero("SELECT id FROM productos WHERE codigo = ? AND borrado = 0", c)?.let { obtener(it) }
        } catch (_: Exception) { null }
    }

    fun categorias() = distintos("categoria")
    fun proveedores() = distintos("proveedor")

    private fun distintos(columna: String): List<String> = try {
        val lista = mutableListOf<String>()
        db.consultar("SELECT DISTINCT $columna FROM productos WHERE $columna != '' AND borrado = 0 ORDER BY $columna") { lista += it.texto(0) }
        lista
    } catch (_: Exception) { emptyList() }

    // ====================================================================== escritura de productos

    private fun guardarPrecios(id: Long, precios: List<Precio>) {
        db.ejecutar("DELETE FROM precios WHERE producto_id = ?", id)
        precios.forEachIndexed { orden, p ->
            db.ejecutar("INSERT INTO precios (producto_id, orden, presentacion, precio) VALUES (?, ?, ?, ?)", id, orden, p.presentacion, p.precio)
        }
    }

    // Lo cargado en las columnas propias. Un valor que no encaja con el tipo es un error (se deshace todo);
    // el de una columna que ya no existe se ignora.
    private fun guardarExtras(productoId: Long, extra: Map<String, String>) {
        db.ejecutar("DELETE FROM valores_extra WHERE producto_id = ?", productoId)
        for ((uuid, valor) in extra) {
            var col: Triple<Long, TipoColumna, String>? = null
            db.consultar("SELECT id, tipo, nombre FROM columnas WHERE uuid = ? AND borrado = 0 AND clave = ''", uuid) { f ->
                if (col == null) col = Triple(f.entero(0), TipoColumna.deTexto(f.texto(1)), f.texto(2))
            }
            val (columnaId, tipo, nombre) = col ?: continue
            val guardado = normalizarValorColumna(tipo, valor)
                ?: throw ErrorBD("El valor de «$nombre» no sirve para una columna de tipo «${tipo.nombre}»: «$valor».")
            if (guardado.isEmpty()) continue
            db.ejecutar("INSERT INTO valores_extra (producto_id, columna_id, valor) VALUES (?, ?, ?)", productoId, columnaId, guardado)
        }
    }

    private fun insertarProducto(p: Producto): Long {
        val id = db.insertar(
            "INSERT INTO productos (uuid, codigo, nombre, categoria, cantidad, stock_minimo, proveedor, vencimiento, medida_bolsa, notas) " +
                "VALUES (?, ?, ?, ?, 0, ?, ?, ?, ?, ?)",
            uuidNuevo(), textoONulo(p.codigo), p.nombre, p.categoria, p.stockMinimo, p.proveedor, textoONulo(p.vencimiento),
            p.medidaBolsa, p.notas)
        marcar("productos", id)
        guardarPrecios(id, p.precios)
        guardarExtras(id, p.extra)
        return id
    }

    /** p.cantidad es el stock inicial; error si el código ya existe. */
    fun crear(p: Producto): Resultado {
        if (p.cantidad < 0) return Resultado(false, "La cantidad no puede ser negativa.")
        return intentar(0, ::mensajeDeError) {
            db.transaccion {
                val id = insertarProducto(p)
                val uuid = db.valorTexto("SELECT uuid FROM productos WHERE id = ?", id) ?: ""
                if (p.cantidad > 0) {
                    anotarAjuste(uuid, p.cantidad.toLong(), "Stock inicial")
                    recalcularCantidad(uuid)
                }
                Resultado(true, id = id)
            }
        }
    }

    /** Todo menos la cantidad (para eso: fijarCantidad). */
    fun actualizar(p: Producto): Resultado = intentar(0, ::mensajeDeError) {
        db.transaccion {
            if (db.valorEntero("SELECT id FROM productos WHERE id = ? AND borrado = 0", p.id) == null) throw Rechazo("El producto ya no existe.")
            db.ejecutar("UPDATE productos SET codigo=?, nombre=?, categoria=?, stock_minimo=?, proveedor=?, vencimiento=?, medida_bolsa=?, notas=? " +
                "WHERE id=?", textoONulo(p.codigo), p.nombre, p.categoria, p.stockMinimo, p.proveedor, textoONulo(p.vencimiento),
                p.medidaBolsa, p.notas, p.id)
            marcar("productos", p.id)
            guardarPrecios(p.id, p.precios)
            guardarExtras(p.id, p.extra)
        }
        Resultado(true, id = p.id)
    }

    fun eliminar(id: Long): Resultado = intentar(0) {
        db.transaccion {
            // No se borra de verdad: queda marcado (el otro dispositivo se entera) y el código se libera
            db.ejecutar("UPDATE productos SET borrado = 1, codigo = NULL WHERE id = ? AND borrado = 0", id)
            marcar("productos", id)
            db.ejecutar("DELETE FROM precios WHERE producto_id = ?", id)
            db.ejecutar("DELETE FROM valores_extra WHERE producto_id = ?", id)
        }
        Resultado(true, id = id)
    }

    /** «Deshacer» después de eliminar: vuelve con los datos que tenía (p es como estaba antes de eliminarlo). */
    fun restaurar(p: Producto): Resultado = intentar(p.id, ::mensajeDeError) {
        db.transaccion {
            var fila: Pair<Long, String>? = null
            db.consultar("SELECT id, uuid FROM productos WHERE id = ? AND borrado = 1", p.id) { if (fila == null) fila = it.entero(0) to it.texto(1) }
            if (fila == null && p.uuid.isNotEmpty())
                db.consultar("SELECT id, uuid FROM productos WHERE uuid = ? AND borrado = 1", p.uuid) { if (fila == null) fila = it.entero(0) to it.texto(1) }
            val (id, uuid) = fila ?: throw Rechazo("El producto no se puede recuperar.")
            // El código vuelve si mientras tanto no lo tomó otro producto
            var codigo = p.codigo.trim()
            if (codigo.isNotEmpty() && (db.valorEntero("SELECT COUNT(*) FROM productos WHERE codigo = ? AND borrado = 0", codigo) ?: 0) > 0)
                codigo = ""
            db.ejecutar("UPDATE productos SET borrado = 0, codigo = ?, nombre = ?, categoria = ?, stock_minimo = ?, proveedor = ?, vencimiento = ?, " +
                "medida_bolsa = ?, notas = ? WHERE id = ?", textoONulo(codigo), p.nombre, p.categoria, p.stockMinimo, p.proveedor,
                textoONulo(p.vencimiento), p.medidaBolsa, p.notas, id)
            marcar("productos", id)
            guardarPrecios(id, p.precios)
            // Lo de las columnas propias que ya no encaja (se borró la columna o le cambiaron el tipo) se deja afuera
            val extra = LinkedHashMap<String, String>()
            for (c in columnas()) {
                val v = p.extra[c.uuid] ?: continue
                if (c.propia && normalizarValorColumna(c.tipo, v) != null) extra[c.uuid] = v
            }
            guardarExtras(id, extra)
            recalcularCantidad(uuid)
            Resultado(true, id = id)
        }
    }

    private fun anotarAjuste(productoUuid: String, delta: Long, motivo: String) {
        val id = db.insertar("INSERT INTO ajustes_stock (uuid, producto_uuid, delta, fecha, motivo) VALUES (?, ?, ?, ?, ?)",
            uuidNuevo(), productoUuid, delta, fechaAhora(), motivo)
        marcar("ajustes_stock", id)
    }

    /** Ajustes + compras − ventas (puede dar negativo). */
    private fun sumaMovimientos(productoUuid: String): Long = db.valorEntero(
        "SELECT COALESCE((SELECT SUM(delta) FROM ajustes_stock WHERE producto_uuid = ?), 0) " +
            "     + COALESCE((SELECT SUM(CASE o.tipo WHEN 'compra' THEN i.cantidad ELSE -i.cantidad END) " +
            "                 FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id WHERE i.producto_uuid = ?), 0)",
        productoUuid, productoUuid) ?: 0L

    // Si entre dos dispositivos se vendió más de lo que había, la suma da negativa: se muestra 0
    private fun recalcularCantidad(productoUuid: String) {
        db.ejecutar("UPDATE productos SET cantidad = ? WHERE uuid = ?", sumaMovimientos(productoUuid).coerceIn(0, 2000000000), productoUuid)
    }

    /** Corrección manual: queda anotada como un movimiento de stock. */
    fun fijarCantidad(id: Long, cantidad: Int): Resultado {
        if (cantidad < 0) return Resultado(false, "La cantidad no puede ser negativa.", id)
        return intentar(id) {
            db.transaccion {
                val uuid = db.valorTexto("SELECT uuid FROM productos WHERE id = ? AND borrado = 0", id) ?: throw Rechazo("El producto ya no existe.")
                val delta = cantidad - sumaMovimientos(uuid)
                if (delta != 0L) anotarAjuste(uuid, delta, "Corrección manual")
                recalcularCantidad(uuid)
            }
            Resultado(true, id = id)
        }
    }

    fun ajustar(id: Long, delta: Int): Resultado = intentar(id) {
        db.transaccion {
            val uuid = db.valorTexto("SELECT uuid FROM productos WHERE id = ? AND borrado = 0", id) ?: throw Rechazo("El producto ya no existe.")
            if (delta < 0 && sumaMovimientos(uuid) + delta < 0) throw Rechazo("No hay stock suficiente para restar esa cantidad.")
            if (delta != 0) anotarAjuste(uuid, delta.toLong(), "Ajuste")
            recalcularCantidad(uuid)
        }
        Resultado(true, id = id)
    }

    // ====================================================================== ventas y compras

    /** Todo o nada. datos: medio de pago, cliente, descuento y recargo (solo en las ventas; en las compras se ignoran). */
    fun registrarOperacion(tipo: TipoOperacion, lineas: List<LineaOperacion>, datos: DatosVenta = DatosVenta()): ResultadoOperacion {
        if (lineas.isEmpty()) return ResultadoOperacion(false, "No hay productos en la operación.")
        if (lineas.any { it.cantidad <= 0 }) return ResultadoOperacion(false, "Las cantidades tienen que ser mayores que cero.")
        val venta = tipo == TipoOperacion.Venta
        val extra = if (venta) datos else DatosVenta()
        if (extra.descuento < 0 || extra.recargo < 0)
            return ResultadoOperacion(false, if (extra.descuento < 0) "El descuento no puede ser negativo." else "El recargo no puede ser negativo.")
        if (extra.descuentoEnPorcentaje && extra.descuento > 100) return ResultadoOperacion(false, "El descuento no puede ser de más del 100 %.")
        if (extra.pendiente && extra.cliente.simplificado().isEmpty())
            return ResultadoOperacion(false, "Para dejar la venta pendiente de cobro hace falta el cliente.")
        return try {
            db.transaccion {
                var total = 0.0
                class Anotada(val linea: LineaOperacion, val uuid: String, val nombre: String)
                val anotadas = mutableListOf<Anotada>()
                val pedido = HashMap<Long, Int>()
                for (l in lineas) {
                    var fila: Triple<String, String, Int>? = null
                    db.consultar("SELECT uuid, nombre, cantidad FROM productos WHERE id = ? AND borrado = 0", l.productoId) { f ->
                        if (fila == null) fila = Triple(f.texto(0), f.texto(1), f.entero(2).toInt())
                    }
                    val (uuid, nombre, hay) = fila ?: throw Rechazo("Uno de los productos ya no existe.")
                    val pedidoAhora = (pedido[l.productoId] ?: 0) + l.cantidad
                    pedido[l.productoId] = pedidoAhora
                    if (venta && pedidoAhora > hay) throw Rechazo("No hay stock suficiente de «$nombre» (hay $hay, se piden $pedidoAhora).")
                    total += l.cantidad * l.precioUnitario
                    anotadas += Anotada(l, uuid, nombre)
                }
                total = aCentavos(total)
                val descuento = montoEnPesos(extra.descuento, extra.descuentoEnPorcentaje, total)
                val recargo = montoEnPesos(extra.recargo, extra.recargoEnPorcentaje, total)
                if (descuento > total + recargo)
                    throw Rechazo("El descuento (${formatearPrecio(descuento)}) no puede ser mayor que el total (${formatearPrecio(aCentavos(total + recargo))}).")
                total = aCentavos(total - descuento + recargo)

                val idOperacion = db.insertar("INSERT INTO operaciones (uuid, tipo, fecha, total, medio_pago, cliente, descuento, recargo, pendiente) " +
                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)", uuidNuevo(), if (venta) "venta" else "compra", fechaAhora(), total,
                    if (extra.pendiente) "" else extra.medioPago.simplificado(),     // cómo pagó se anota al cobrarla
                    extra.cliente.simplificado(), descuento, recargo, if (extra.pendiente) 1 else 0)
                marcar("operaciones", idOperacion)
                val tocados = LinkedHashSet<String>()
                for (a in anotadas) {
                    db.ejecutar("INSERT INTO operacion_items (operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, precio_unitario) " +
                        "VALUES (?, ?, ?, ?, ?, ?, ?)", idOperacion, a.linea.productoId, a.uuid, a.nombre, a.linea.presentacion,
                        a.linea.cantidad, maxOf(0.0, a.linea.precioUnitario))
                    tocados += a.uuid
                }
                for (u in tocados) recalcularCantidad(u)
                ResultadoOperacion(true, id = idOperacion, total = total)
            }
        } catch (e: Exception) {
            ResultadoOperacion(false, e.message ?: e.toString())
        }
    }

    fun operaciones(limite: Int = 100): List<Operacion> = operaciones(FiltroOperaciones(limite = limite))

    /** Historial: por tipo y fechas, de la más nueva a la más vieja. */
    fun operaciones(f: FiltroOperaciones): List<Operacion> {
        val lista = mutableListOf<Operacion>()
        try {
            val sql = StringBuilder("SELECT id, uuid, tipo, fecha, total, anulada, medio_pago, cliente, descuento, recargo, pendiente, cobrada " +
                "FROM operaciones WHERE 1 = 1 ")
            val params = mutableListOf<Any?>()
            f.tipo?.let { sql.append("AND tipo = ? "); params += if (it == TipoOperacion.Venta) "venta" else "compra" }
            // fecha es «2026-11-13T17:05:00»: los primeros 10 caracteres son el día
            f.desde?.let { sql.append("AND substr(fecha, 1, 10) >= ? "); params += it.toString() }
            f.hasta?.let { sql.append("AND substr(fecha, 1, 10) <= ? "); params += it.toString() }
            if (!f.conAnuladas) sql.append("AND anulada = '' ")
            if (f.soloSinCobrar) sql.append("AND pendiente = 1 AND cobrada = '' AND anulada = '' ")
            sql.append("ORDER BY fecha DESC, id DESC LIMIT ?")
            params += f.limite
            class Cabecera(val id: Long, val uuid: String, val tipo: TipoOperacion, val fecha: String, val total: Double, val anulada: String,
                           val medioPago: String, val cliente: String, val descuento: Double, val recargo: Double,
                           val pendiente: Boolean, val cobrada: String)
            val cabeceras = mutableListOf<Cabecera>()
            db.consultar(sql.toString(), *params.toTypedArray()) { q ->
                cabeceras += Cabecera(q.entero(0), q.texto(1), if (q.texto(2) == "venta") TipoOperacion.Venta else TipoOperacion.Compra,
                    q.texto(3), q.real(4), q.texto(5), q.texto(6), q.texto(7), q.real(8), q.real(9),
                    q.entero(10) != 0L, q.texto(11))
            }
            // Las que se reemplazaron al cobrarlas: uuid de la original -> ¿quedó una parte sin cobrar?
            val reemplazadas = HashMap<String, Boolean>()
            db.consultar("SELECT uuid FROM operaciones WHERE uuid LIKE 'div-%'") { q ->
                val uuid = q.texto(0)
                divisionDe(uuid)?.let { d -> reemplazadas[d.origen] = reemplazadas[d.origen] == true || uuid.endsWith("-p") }
            }
            for (c in cabeceras) {
                val items = mutableListOf<ItemOperacion>()
                db.consultar("SELECT producto_id, nombre, presentacion, cantidad, precio_unitario, producto_uuid FROM operacion_items " +
                    "WHERE operacion_id = ? ORDER BY id", c.id) { i ->
                    items += ItemOperacion(i.entero(0), i.texto(1), i.texto(2), i.entero(3).toInt(), i.real(4), i.texto(5))
                }
                lista += Operacion(c.id, c.uuid, c.tipo, c.fecha, c.total, c.anulada, c.medioPago, c.cliente, c.descuento, c.recargo, items,
                    c.pendiente, c.cobrada, c.anulada.isNotEmpty() && c.uuid in reemplazadas, c.anulada.isNotEmpty() && reemplazadas[c.uuid] == true)
            }
        } catch (_: Exception) {
        }
        return lista
    }

    /** Anular (también sirve para una devolución): el stock vuelve con ajustes y queda marcada; no se borra. Todo o nada. */
    fun anularOperacion(id: Long): Resultado = intentar(id) {
        db.transaccion { anularSinConfirmar(id) }
        Resultado(true, id = id)
    }

    /** Lo mismo, dentro de una transacción ya abierta. En «ajustes» deja los uuid de los movimientos de stock. */
    private fun anularSinConfirmar(id: Long, ajustes: MutableList<String>? = null) {
        var fila: Triple<String, Boolean, String>? = null
        db.consultar("SELECT uuid, tipo, anulada FROM operaciones WHERE id = ?", id) { f ->
            if (fila == null) fila = Triple(f.texto(0), f.texto(1) == "venta", f.texto(2))
        }
        val (uuidOperacion, venta, anulada) = fila ?: throw Rechazo("Esa venta o compra ya no existe.")
        if (anulada.isNotEmpty()) throw Rechazo(if (venta) "Esa venta ya estaba anulada." else "Esa compra ya estaba anulada.")

        class Movido(val uuid: String, val nombre: String, val cantidad: Long)
        val movidos = mutableListOf<Movido>()
        db.consultar("SELECT producto_uuid, MAX(nombre), SUM(cantidad) FROM operacion_items " +
            "WHERE operacion_id = ? AND producto_uuid != '' GROUP BY producto_uuid", id) { movidos += Movido(it.texto(0), it.texto(1), it.entero(2)) }

        val ahoraTexto = fechaAhora()
        for (m in movidos) {
            if (!venta) {            // lo comprado ya se pudo haber vendido: el stock no puede quedar negativo
                val existe = (db.valorEntero("SELECT COUNT(*) FROM productos WHERE uuid = ? AND borrado = 0", m.uuid) ?: 0) > 0
                val hay = sumaMovimientos(m.uuid)
                if (existe && hay < m.cantidad)
                    throw Rechazo("No se puede anular la compra: de «${m.nombre}» quedan $hay y se habían comprado ${m.cantidad} " +
                        "(ya se vendió una parte). Si hace falta, corregí la cantidad a mano.")
            }
            // uuid fijo (la venta/compra + el producto): si se anula en los dos lados, queda un solo ajuste
            val uuidAjuste = "anul-$uuidOperacion-${m.uuid}"
            ajustes?.add(uuidAjuste)
            if (db.valorEntero("SELECT id FROM ajustes_stock WHERE uuid = ?", uuidAjuste) != null) continue
            val a = db.insertar("INSERT INTO ajustes_stock (uuid, producto_uuid, delta, fecha, motivo) VALUES (?, ?, ?, ?, ?)",
                uuidAjuste, m.uuid, if (venta) m.cantidad else -m.cantidad, ahoraTexto,
                if (venta) "Anulación de venta" else "Anulación de compra")
            marcar("ajustes_stock", a)
        }
        db.ejecutar("UPDATE operaciones SET anulada = ? WHERE id = ?", ahoraTexto, id)
        marcar("operaciones", id)
        for (m in movidos) recalcularCantidad(m.uuid)
    }

    // ====================================================================== ventas pendientes de cobro

    /** Todas, de la más vieja a la más nueva. */
    fun pendientesDeCobro(): List<Operacion> = operaciones(FiltroOperaciones(soloSinCobrar = true, limite = -1)).reversed()

    /** Todo o nada: anota cuándo y cómo pagó; desde ahí suman en los reportes (el stock ya había bajado). */
    fun cobrarOperaciones(ids: List<Long>, medioPago: String): Resultado = cobrar(ids.map { CobroVenta(it) }, medioPago)

    /**
     * Lo mismo, pero eligiendo productos y con un recargo opcional sobre lo que se paga (2.15.0). Una venta no cambia
     * nunca: si se cobra una parte, o con recargo, la venta U se anula y la reemplazan «div-U-<clave>-c» (lo cobrado) y
     * «div-U-<clave>-p» (lo que falta), con la misma fecha y cliente. La clave sale de qué se cobró: si en la PC y en
     * el celular se cobra lo mismo antes de sincronizar, las dos divisiones son la misma. Igual que Stock::cobrar de la PC.
     */
    fun cobrar(cobros: List<CobroVenta>, medioPago: String, recargo: Double = 0.0, recargoEnPorcentaje: Boolean = false): Resultado {
        if (cobros.isEmpty()) return Resultado(false, "No hay ventas para cobrar.")
        if (recargo < 0) return Resultado(false, "El recargo no puede ser negativo.")
        val pendientes = pendientesDeCobro().associateBy { it.id }
        return intentar(cobros.first().id) {
            db.transaccion {
                val ahoraTexto = fechaAhora()
                val medio = medioPago.simplificado()
                class Parte(val venta: Operacion, val renglones: List<Int>, val monto: ParteVenta)
                val partes = mutableListOf<Parte>()
                var total = 0.0
                for (c in cobros) {
                    val anulada = db.valorTexto("SELECT anulada FROM operaciones WHERE id = ?", c.id) ?: throw Rechazo("Esa venta ya no existe.")
                    if (anulada.isNotEmpty()) throw Rechazo("Esa venta está anulada.")
                    val venta = pendientes[c.id]
                    if (venta == null || partes.any { it.venta.id == c.id }) throw Rechazo("Esa venta ya estaba cobrada.")
                    if (c.renglones.any { it !in venta.items.indices }) throw Rechazo("Ese producto no está en la venta.")
                    val renglones = venta.items.indices.filter { c.renglones.isEmpty() || it in c.renglones }
                    partes += Parte(venta, renglones, parteDeVenta(venta, renglones.toSet()))
                    total = aCentavos(total + partes.last().monto.total)
                }

                // Un recargo en pesos se reparte entre las ventas según lo que se paga de cada una; el resto va a la última
                val recargoTotal = montoEnPesos(recargo, recargoEnPorcentaje, total)
                var repartido = 0.0
                partes.forEachIndexed { n, p ->
                    val o = p.venta
                    val suRecargo = if (n == partes.lastIndex) aCentavos(recargoTotal - repartido)
                                    else if (total > 0) aCentavos(recargoTotal * p.monto.total / total) else 0.0
                    repartido = aCentavos(repartido + suRecargo)
                    val entera = p.renglones.size == o.items.size
                    if (entera && suRecargo <= 0) {
                        db.ejecutar("UPDATE operaciones SET cobrada = ?, medio_pago = ? WHERE id = ?", ahoraTexto, medio, o.id)
                        marcar("operaciones", o.id)
                        return@forEachIndexed
                    }
                    anularSinConfirmar(o.id)
                    val base = "div-${o.uuid}-${claveDivision(p.renglones, suRecargo)}"
                    val tocados = LinkedHashSet<String>()
                    for (cobrada in listOf(true, false)) {
                        if (!cobrada && entera) continue
                        val nueva = db.insertar("INSERT INTO operaciones (uuid, tipo, fecha, total, medio_pago, cliente, descuento, recargo, " +
                            "pendiente, cobrada) VALUES (?, 'venta', ?, ?, ?, ?, ?, ?, 1, ?)", base + (if (cobrada) "-c" else "-p"), o.fecha,
                            if (cobrada) aCentavos(p.monto.total + suRecargo) else aCentavos(o.total - p.monto.total),
                            if (cobrada) medio else "", o.cliente,
                            if (cobrada) p.monto.descuento else aCentavos(o.descuento - p.monto.descuento),
                            if (cobrada) aCentavos(p.monto.recargo + suRecargo) else aCentavos(o.recargo - p.monto.recargo),
                            if (cobrada) ahoraTexto else "")
                        marcar("operaciones", nueva)
                        o.items.forEachIndexed { i, it ->
                            if ((i in p.renglones) != cobrada) return@forEachIndexed
                            db.ejecutar("INSERT INTO operacion_items (operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, " +
                                "precio_unitario) VALUES (?, ?, ?, ?, ?, ?, ?)", nueva, if (it.productoId != 0L) it.productoId else null,
                                it.productoUuid, it.nombre, it.presentacion, it.cantidad, it.precioUnitario)
                            if (it.productoUuid.isNotEmpty()) tocados += it.productoUuid
                        }
                    }
                    for (u in tocados) recalcularCantidad(u)
                }
            }
            Resultado(true, id = cobros.first().id)
        }
    }

    /**
     * Una misma venta dividida de dos formas distintas (en la PC y en el celular, sin sincronizar en el medio): los
     * productos quedarían vendidos dos veces. Vale una sola división, la de clave más chica (los dos equipos eligen la
     * misma), y las ventas de la otra, o las que salieron de dividirlas, se anulan. «divididas»: las que llegaron.
     */
    private fun resolverDivisiones(divididas: List<String>, r: ResultadoAplicar) {
        val raices = divididas.mapNotNull { uuid ->
            generateSequence(divisionDe(uuid)) { divisionDe(it.origen) }.lastOrNull()?.origen
        }.toSet()
        for (raiz in raices) {
            class Venta(val id: Long, val uuid: String, val anulada: Boolean)
            val familia = mutableListOf<Venta>()
            db.consultar("SELECT id, uuid, anulada FROM operaciones WHERE uuid LIKE 'div-%' AND instr(uuid, ?) > 0", raiz) {
                familia += Venta(it.entero(0), it.texto(1), it.texto(2).isNotEmpty())
            }
            // De cada venta dividida, la clave de la división que vale
            val gana = familia.mapNotNull { divisionDe(it.uuid) }.groupBy({ it.origen }, { it.clave }).mapValues { it.value.min() }
            for (v in familia) {
                if (v.anulada || generateSequence(divisionDe(v.uuid)) { divisionDe(it.origen) }.all { gana[it.origen] == it.clave }) continue
                val ajustes = mutableListOf<String>()
                anularSinConfirmar(v.id, ajustes)
                r.aceptadas.removeAll { it == v.uuid }      // quedó distinta de como llegó: hay que devolverla
                r.ganadorasLocales += v.uuid
                r.ganadorasLocales += ajustes
            }
        }
    }

    /** Los clientes ya usados, para no escribirlos distinto («Juana Pérez» y «juana perez» son la misma: queda la última). */
    fun clientes(): List<String> = try {
        val lista = LinkedHashMap<String, String>()
        db.consultar("SELECT cliente FROM operaciones WHERE cliente != '' ORDER BY fecha DESC, id DESC") { f ->
            lista.putIfAbsent(normalizarBusqueda(f.texto(0)), f.texto(0))
        }
        lista.entries.sortedBy { it.key }.map { it.value }
    } catch (_: Exception) { emptyList() }

    // ====================================================================== reportes y avisos

    // El día en que una operación cuenta: el suyo o, si fue una venta que se cobró después, el del cobro. Sin cobrar
    // queda vacío y no entra en ningún período
    private val diaQueCuenta = "substr(CASE WHEN o.pendiente = 1 THEN o.cobrada ELSE o.fecha END, 1, 10)"

    // Costo promedio (ponderado por cantidad) de cada producto, según las compras con costo cargado
    private fun costosPromedio(): Map<String, Double> {
        val costos = HashMap<String, Double>()
        db.consultar("SELECT i.producto_uuid, SUM(i.cantidad * i.precio_unitario) / SUM(i.cantidad) FROM operacion_items i " +
            "JOIN operaciones o ON o.id = i.operacion_id " +
            "WHERE o.tipo = 'compra' AND o.anulada = '' AND i.precio_unitario > 0 AND i.cantidad > 0 GROUP BY i.producto_uuid") {
            costos[it.texto(0)] = it.real(1)
        }
        return costos
    }

    // Lo que costó en la última compra con el costo cargado (con dos de la misma hora, el más caro)
    private fun ultimosCostos(): Map<String, Double> {
        val costos = HashMap<String, Double>()
        db.consultar("SELECT i.producto_uuid, i.precio_unitario FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id " +
            "WHERE o.tipo = 'compra' AND o.anulada = '' AND i.precio_unitario > 0 AND i.cantidad > 0 ORDER BY o.fecha, i.precio_unitario") {
            costos[it.texto(0)] = it.real(1)
        }
        return costos
    }

    // «Ganancia %» de cada producto (si la columna sigue siendo de números y no se quitó; los negativos no cuentan)
    private fun porcentajesGanancia(): Map<String, Double> {
        val porcentajes = HashMap<String, Double>()
        db.consultar("SELECT p.uuid, v.valor FROM valores_extra v JOIN columnas c ON c.id = v.columna_id JOIN productos p ON p.id = v.producto_id " +
            "WHERE c.uuid = ? AND c.borrado = 0 AND c.tipo = 'numero'", UUID_COLUMNA_GANANCIA) { f ->
            val pct = f.texto(1).trim().toDoubleOrNull()
            if (pct != null && pct >= 0) porcentajes[f.texto(0)] = pct
        }
        return porcentajes
    }

    /** De las compras con costo; 0 si no hay. */
    fun costoPromedio(productoId: Long): Double = try {
        val uuid = db.valorTexto("SELECT uuid FROM productos WHERE id = ?", productoId) ?: ""
        costosPromedio()[uuid] ?: 0.0
    } catch (_: Exception) { 0.0 }

    /** Ventas, compras y ganancia del período. */
    fun reporte(desde: LocalDate, hasta: LocalDate): Reporte {
        val r = Reporte(desde, hasta)
        val d = desde.toString()
        val h = hasta.toString()
        try {
            db.consultar("SELECT o.tipo, COUNT(*), COALESCE(SUM(o.total), 0) FROM operaciones o " +
                "WHERE $diaQueCuenta BETWEEN ? AND ? AND o.anulada = '' GROUP BY o.tipo", d, h) { q ->
                if (q.texto(0) == "venta") { r.cantidadVentas = q.entero(1).toInt(); r.ventas = aCentavos(q.real(2)) }
                else r.compras = aCentavos(q.real(2))
            }
            val meses = TreeMap<String, Double>()
            db.consultar("SELECT $diaQueCuenta, SUM(o.total) FROM operaciones o WHERE o.tipo = 'venta' AND o.anulada = '' " +
                "AND $diaQueCuenta BETWEEN ? AND ? GROUP BY 1 ORDER BY 1", d, h) { q ->
                val dia = q.texto(0)
                val importe = aCentavos(q.real(1))
                fechaIso(dia)?.let { r.ventasPorDia += it to importe }
                meses[dia.take(7)] = (meses[dia.take(7)] ?: 0.0) + importe
            }
            for ((mes, importe) in meses) r.ventasPorMes += mes to aCentavos(importe)

            val costos = costosPromedio()
            val porcentajes = porcentajesGanancia()
            val vendidos = mutableListOf<Pair<String, ProductoVendido>>()
            db.consultar("SELECT i.producto_uuid, MAX(i.nombre), SUM(i.cantidad), " +
                "SUM(i.cantidad * i.precio_unitario * CASE WHEN (o.descuento > 0 OR o.recargo > 0) AND o.total + o.descuento - o.recargo > 0 " +
                "THEN o.total / (o.total + o.descuento - o.recargo) ELSE 1 END) FROM operacion_items i " +
                "JOIN operaciones o ON o.id = i.operacion_id WHERE o.tipo = 'venta' AND o.anulada = '' " +
                "AND $diaQueCuenta BETWEEN ? AND ? GROUP BY i.producto_uuid", d, h) { q ->
                vendidos += q.texto(0) to ProductoVendido(q.texto(1), q.entero(2).toInt(), aCentavos(q.real(3)))
            }
            val mas = mutableListOf<ProductoVendido>()
            for ((uuid, v) in vendidos) {
                var pv = v
                // El nombre de ahora, si el producto sigue existiendo
                val actual = db.valorTexto("SELECT nombre FROM productos WHERE uuid = ? AND borrado = 0", uuid) ?: ""
                if (actual.isNotEmpty()) pv = pv.copy(nombre = actual)
                r.unidadesVendidas += pv.cantidad
                val pct = porcentajes[uuid]
                val costo = costos[uuid]
                if (pct != null) {
                    r.ventasConCosto += pv.importe
                    r.costoDeLoVendido += pv.importe * 100.0 / (100.0 + pct)
                } else if (costo != null) {
                    r.ventasConCosto += pv.importe
                    r.costoDeLoVendido += pv.cantidad * costo
                } else {
                    r.unidadesSinCosto += pv.cantidad
                }
                mas += pv
            }
            r.masVendidos = mas.sortedWith(compareByDescending<ProductoVendido> { it.cantidad }.thenByDescending { it.importe }).take(10)
            r.ventasConCosto = aCentavos(r.ventasConCosto)
            r.costoDeLoVendido = aCentavos(r.costoDeLoVendido)
            r.ganancia = aCentavos(r.ventasConCosto - r.costoDeLoVendido)
        } catch (_: Exception) {
        }
        return r
    }

    /** Poco stock, vencido o por vencer. */
    fun alertas(diasVencimiento: Int = 30, hoy: LocalDate = LocalDate.now()): List<Alerta> {
        val lista = mutableListOf<Alerta>()
        try {
            if (columnaActiva(CLAVE_STOCK_MIN)) {
                db.consultar("SELECT id, nombre, cantidad, stock_minimo FROM productos WHERE borrado = 0 AND stock_minimo > 0 " +
                    "AND cantidad <= stock_minimo ORDER BY cantidad, nombre COLLATE NOCASE") { q ->
                    val cantidad = q.entero(2).toInt()
                    val minimo = q.entero(3).toInt()
                    lista += Alerta(Alerta.Tipo.StockBajo, q.entero(0), q.texto(1),
                        if (cantidad == 0) "sin stock (mínimo $minimo)" else "quedan $cantidad (mínimo $minimo)")
                }
            }
            if (columnaActiva(CLAVE_VENCIMIENTO)) {
                db.consultar("SELECT id, nombre, vencimiento FROM productos WHERE borrado = 0 AND cantidad > 0 " +
                    "AND vencimiento IS NOT NULL AND vencimiento <> '' AND vencimiento <= ? ORDER BY vencimiento",
                    hoy.plusDays(diasVencimiento.toLong()).toString()) { q ->
                    val vence = fechaIso(q.texto(2)) ?: return@consultar
                    val dias = ChronoUnit.DAYS.between(hoy, vence)
                    lista += if (dias < 0) Alerta(Alerta.Tipo.Vencido, q.entero(0), q.texto(1), "venció el ${vence.format(FORMATO_DIA)}")
                    else Alerta(Alerta.Tipo.PorVencer, q.entero(0), q.texto(1),
                        when (dias) { 0L -> "vence hoy"; 1L -> "vence mañana"; else -> "vence en $dias días" })
                }
            }
        } catch (_: Exception) {
        }
        return lista
    }

    // ====================================================================== qué comprar

    /**
     * Qué pedirle a cada proveedor para que lo que se vende alcance esas [semanas] y nada quede en su stock mínimo.
     * Ordenado por proveedor (los que no tienen, al final) y por nombre. La misma cuenta que Stock::queComprar de la
     * PC (allá está explicada): ventas de las últimas 8 semanas, contando solo los días que el producto tuvo stock.
     */
    fun queComprar(semanas: Int, hoy: LocalDate = LocalDate.now()): List<ProductoAPedir> = try {
        val conMinimo = columnaActiva(CLAVE_STOCK_MIN)
        val conProveedor = columnaActiva(CLAVE_PROVEEDOR)
        val ritmo = RitmoVentas(hoy)
        val proveedores = Proveedores()
        val lista = mutableListOf<ProductoAPedir>()
        db.consultar("SELECT id, uuid, nombre, proveedor, cantidad, stock_minimo FROM productos WHERE borrado = 0") { q ->
            val proveedor = if (conProveedor) q.texto(3).simplificado() else ""
            proveedores.anotar(proveedor)
            val quedan = q.entero(4).toInt()
            val minimo = if (conMinimo) maxOf(0, q.entero(5).toInt()) else 0
            val (vendidas, dias) = ritmo.de(q.texto(1), quedan)
            var hacenFalta = if (dias > 0) (vendidas.toLong() * semanas.coerceIn(1, 26) * 7 + dias - 1) / dias else 0L    // para arriba
            if (minimo > 0) hacenFalta = maxOf(hacenFalta, minimo + 1L)    // con el mínimo justo ya avisa
            if (hacenFalta > quedan)
                lista += ProductoAPedir(q.entero(0), q.texto(2), proveedor, vendidas, dias, quedan, minimo,
                    minOf(hacenFalta - quedan, 99999L).toInt())
        }
        lista.replaceAll { p -> proveedores.principal(p.proveedor).let { (principal, otro) -> p.copy(proveedor = principal, otroProveedor = otro) } }
        lista.sortWith(compareBy({ it.proveedor.isEmpty() }, { normalizarBusqueda(it.proveedor) }, { normalizarBusqueda(it.nombre) },
            { it.nombre }, { it.productoId }))
        lista
    } catch (_: Exception) { emptyList() }

    /** Cuánto se vende cada producto: cuántas unidades en cuántos días con stock (sin ventas, los dos en 0). Explicado en la PC. */
    private inner class RitmoVentas(private val hoy: LocalDate) {
        private val ventas = HashMap<String, HashMap<String, Int>>()               // producto -> día -> unidades
        private val movimientos = HashMap<String, TreeMap<String, Long>>()         // producto -> día -> cuánto subió o bajó

        init {
            db.consultar("SELECT i.producto_uuid, substr(o.fecha, 1, 10), SUM(i.cantidad) FROM operacion_items i " +
                "JOIN operaciones o ON o.id = i.operacion_id WHERE o.tipo = 'venta' AND o.anulada = '' " +
                "AND substr(o.fecha, 1, 10) BETWEEN ? AND ? GROUP BY 1, 2",
                hoy.minusDays(DIAS_VENTAS_PEDIDO - 1L).toString(), hoy.toString()) { q ->
                ventas.getOrPut(q.texto(0)) { HashMap() }[q.texto(1)] = q.entero(2).toInt()
            }
            db.consultar("SELECT producto_uuid, substr(fecha, 1, 10), SUM(n) FROM (" +
                "SELECT producto_uuid, fecha, delta AS n FROM ajustes_stock WHERE uuid NOT LIKE 'anul-%' " +
                "UNION ALL SELECT i.producto_uuid, o.fecha, CASE o.tipo WHEN 'compra' THEN i.cantidad ELSE -i.cantidad END " +
                "FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id WHERE o.anulada = '') GROUP BY 1, 2") { q ->
                movimientos.getOrPut(q.texto(0)) { TreeMap() }[q.texto(1)] = q.entero(2)
            }
        }

        fun de(uuid: String, quedan: Int): Pair<Int, Int> {
            val suyas = ventas[uuid] ?: return 0 to 0
            val movidos = movimientos[uuid] ?: TreeMap()
            var vendidas = 0
            var dias = 0
            var habia = quedan.toLong()                                    // al terminar cada día, desde hoy para atrás
            for (i in 0 until DIAS_VENTAS_PEDIDO) {
                val dia = hoy.minusDays(i.toLong()).toString()
                if (movidos.isNotEmpty() && dia < movidos.firstKey()) break           // todavía no lo tenía
                val n = suyas[dia] ?: 0
                vendidas += n
                if (habia > 0 || n > 0) dias++
                habia -= movidos[dia] ?: 0L
            }
            return vendidas to maxOf(dias, DIAS_MINIMOS_PEDIDO)
        }
    }

    // ====================================================================== rescatar lo que vence

    /** Cuánto se le suma al costo en general (30 = 30 %; 0 = no se cargó), para los productos sin otro dato. Solo en este equipo. */
    fun gananciaHabitual(): Double = try {
        config("ganancia_habitual").toDoubleOrNull()?.takeIf { it > 0 } ?: 0.0
    } catch (_: Exception) { 0.0 }

    fun fijarGananciaHabitual(porcentaje: Double): Resultado = intentar(0) {
        fijarConfigLocal("ganancia_habitual", if (porcentaje > 0) porcentaje.toString() else "")
        Resultado(true)
    }

    /**
     * Lo vencido y lo que vence en esos [dias] y todavía está, por fecha: cuánto sobraría y a cuánto ofrecerlo. La misma
     * cuenta que Stock::porVencer de la PC (allá está explicada).
     */
    fun porVencer(dias: Int, hoy: LocalDate = LocalDate.now()): List<ProductoPorVencer> = try {
        val lista = mutableListOf<ProductoPorVencer>()
        if (columnaActiva(CLAVE_VENCIMIENTO)) {
            val ritmo = RitmoVentas(hoy)
            val costos = costosPromedio()
            val ultimos = ultimosCostos()
            val porcentajes = porcentajesGanancia()
            val habitual = gananciaHabitual()
            val precios = HashMap<Long, Precio>()
            db.consultar("SELECT producto_id, presentacion, precio FROM precios WHERE precio > 0 ORDER BY producto_id, orden") { q ->
                precios.putIfAbsent(q.entero(0), Precio(q.texto(1), q.real(2)))
            }
            db.consultar("SELECT id, uuid, nombre, cantidad, vencimiento FROM productos WHERE borrado = 0 AND cantidad > 0 " +
                "AND vencimiento IS NOT NULL AND vencimiento <> '' AND vencimiento <= ?", hoy.plusDays(dias.coerceIn(0, 366).toLong()).toString()) { q ->
                val faltan = diasParaVencer(q.texto(4), hoy) ?: return@consultar
                val uuid = q.texto(1)
                val quedan = q.entero(3).toInt()
                val (vendidas, diasVenta) = ritmo.de(uuid, quedan)
                val seVenden = if (faltan > 0 && diasVenta > 0) vendidas.toLong() * faltan / diasVenta else 0L
                val sobran = maxOf(0L, quedan - seVenden).toInt()
                val precio = precios[q.entero(0)] ?: Precio()
                val porcentaje = porcentajes[uuid]
                val comprado = costos[uuid]
                val estimado = porcentaje == null && comprado == null && habitual > 0 && precio.precio > 0
                val costo = when {
                    porcentaje != null -> aCentavos(precio.precio * 100.0 / (100.0 + porcentaje))
                    comprado != null -> aCentavos(maxOf(comprado, ultimos[uuid] ?: 0.0))
                    estimado -> aCentavos(precio.precio * 100.0 / (100.0 + habitual))
                    else -> 0.0
                }
                lista += ProductoPorVencer(q.entero(0), q.texto(2), precio.presentacion, q.texto(4), faltan, quedan, sobran, precio.precio, costo,
                    estimado, if (sobran > 0) ofertaSugerida(precio.precio, costo, faltan) else 0.0)
            }
            lista.sortWith(compareBy({ it.dias }, { normalizarBusqueda(it.nombre) }, { it.nombre }, { it.productoId }))
        }
        lista
    } catch (_: Exception) { emptyList() }

    /** «Molinos» y «MOLINOS» son el mismo proveedor: se escribe de una sola forma, siempre la misma. */
    private class Proveedores {
        private val escrito = HashMap<String, String>()
        private val separador = Regex(" ?[/-] ?| [oO] ")

        fun anotar(proveedor: String) { escrito.merge(normalizarBusqueda(proveedor), proveedor) { a, b -> minOf(a, b) } }

        /**
         * El proveedor y, si se consigue en dos lados, el otro: «SOL/LUNA», «SOL - LUNA» y «SOL o LUNA» van con el primero,
         * pero solo si ese también está escrito solo en otro producto. Con el guion pegado tienen que existir los dos:
         * «SOL-LUNA» son dos, «Juan-Carlos» es uno aunque haya un «Juan».
         */
        fun principal(entero: String): Pair<String, String> {
            val corte = separador.findAll(entero).firstOrNull {
                val primero = normalizarBusqueda(entero.take(it.range.first))
                primero.isNotEmpty() && primero in escrito &&
                    (it.value != "-" || normalizarBusqueda(entero.substring(it.range.last + 1)) in escrito)
            } ?: return escrito.getValue(normalizarBusqueda(entero)) to ""
            return escrito.getValue(normalizarBusqueda(entero.take(corte.range.first))) to entero.substring(corte.range.last + 1)
        }
    }

    // ====================================================================== cambiar precios en tanda

    /** Los que no están en 0, por nombre; «despues» = «antes». */
    fun preciosActuales(): List<CambioPrecio> = try {
        val conProveedor = columnaActiva(CLAVE_PROVEEDOR)
        val conCategoria = columnaActiva(CLAVE_CATEGORIA)
        val proveedores = Proveedores()                      // con todos los productos, como en qué comprar
        val categorias = HashMap<String, String>()
        db.consultar("SELECT proveedor, categoria FROM productos WHERE borrado = 0") { q ->
            if (conProveedor) proveedores.anotar(q.texto(0).simplificado())
            val categoria = q.texto(1).simplificado()
            categorias.merge(normalizarBusqueda(categoria), categoria) { a, b -> minOf(a, b) }
        }
        val lista = mutableListOf<CambioPrecio>()
        db.consultar("SELECT p.id, r.orden, p.nombre, r.presentacion, p.proveedor, p.categoria, r.precio FROM precios r " +
            "JOIN productos p ON p.id = r.producto_id WHERE p.borrado = 0 AND r.precio > 0") { q ->
            val (proveedor, otro) = if (conProveedor) proveedores.principal(q.texto(4).simplificado()) else "" to ""
            lista += CambioPrecio(q.entero(0), q.entero(1).toInt(), q.texto(2), q.texto(3), proveedor, otro,
                if (conCategoria) categorias.getValue(normalizarBusqueda(q.texto(5).simplificado())) else "", q.real(6))
        }
        lista.sortedWith(compareBy({ normalizarBusqueda(it.producto) }, { it.producto }, { it.productoId }, { it.orden }))
    } catch (_: Exception) { emptyList() }

    /** Todo o nada: si algún precio ya no es el «antes» que se mostró, no cambia ninguno. [detalle], para el deshacer. */
    fun cambiarPrecios(cambios: List<CambioPrecio>, detalle: String): Resultado = intentar(0) {
        db.transaccion {
            val hechos = JSONArray()                         // para deshacer: [uuid, presentación, antes, después]
            val productos = LinkedHashSet<Long>()
            for (c in cambios) {
                val despues = aCentavos(c.despues)
                if (!(despues > 0)) throw Rechazo("El precio de «${c.producto}» no puede quedar en 0.")
                var actual: Pair<Double, String>? = null
                db.consultar("SELECT r.precio, p.uuid FROM precios r JOIN productos p ON p.id = r.producto_id " +
                    "WHERE r.producto_id = ? AND r.orden = ? AND r.presentacion = ? AND p.borrado = 0", c.productoId, c.orden, c.presentacion) {
                    if (actual == null) actual = it.real(0) to it.texto(1)
                }
                val a = actual
                if (a == null || a.first != c.antes)
                    throw Rechazo("Mientras mirabas la lista cambió el precio de «${c.producto}». No se cambió ninguno: revisá la lista de nuevo.")
                if (despues == c.antes) continue
                db.ejecutar("UPDATE precios SET precio = ? WHERE producto_id = ? AND orden = ?", despues, c.productoId, c.orden)
                productos += c.productoId
                hechos.put(JSONArray().put(a.second).put(c.presentacion).put(c.antes).put(despues))
            }
            if (hechos.length() == 0) throw Rechazo("No hay ningún precio para cambiar.")
            for (id in productos) marcar("productos", id)
            fijarConfigLocal("cambio_precios", JSONObject().put("f", fechaAhora()).put("d", detalle).put("p", hechos).toString())
        }
        Resultado(true)
    }

    private fun cambioGuardado(): JSONObject = config("cambio_precios").let { if (it.isEmpty()) JSONObject() else JSONObject(it) }

    /** Solo los de este equipo. */
    fun ultimoCambioPrecios(): CambioAnterior = try {
        val o = cambioGuardado()
        CambioAnterior(o.txt("f"), o.txt("d"), o.optJSONArray("p")?.length() ?: 0)
    } catch (_: Exception) { CambioAnterior() }

    /** Vuelve cada precio al que tenía, salvo los que se tocaron después (a mano, en el otro equipo o porque se borró). */
    fun deshacerCambioPrecios(): PreciosDeshechos = try {
        var vueltos = 0
        var distintos = 0
        db.transaccion {
            val hechos = cambioGuardado().optJSONArray("p") ?: JSONArray()
            if (hechos.length() == 0) throw Rechazo("No hay ningún cambio de precios para deshacer.")
            val productos = LinkedHashSet<Long>()
            val devueltos = HashSet<Long>()                  // un precio ya devuelto no se vuelve a tocar
            for (i in 0 until hechos.length()) {
                val h = hechos.getJSONArray(i)
                var fila: Pair<Long, Long>? = null
                db.consultar("SELECT r.id, p.id FROM precios r JOIN productos p ON p.id = r.producto_id " +
                    "WHERE p.uuid = ? AND p.borrado = 0 AND r.presentacion = ? AND r.precio = ? ORDER BY r.orden",
                    h.getString(0), h.getString(1), h.getDouble(3)) { if (fila == null && it.entero(0) !in devueltos) fila = it.entero(0) to it.entero(1) }
                val f = fila
                if (f == null) { distintos++; continue }
                db.ejecutar("UPDATE precios SET precio = ? WHERE id = ?", h.getDouble(2), f.first)
                devueltos += f.first
                productos += f.second
                vueltos++
            }
            for (id in productos) marcar("productos", id)
            fijarConfigLocal("cambio_precios", "")
        }
        PreciosDeshechos(true, "", vueltos, distintos)
    } catch (e: Exception) { PreciosDeshechos(error = e.message ?: e.toString()) }

    // ====================================================================== cierre de caja

    private class CobroCaja(val cuando: String, val anulada: String, val efectivo: Boolean, val sinMedio: Boolean, val total: Double)

    // Una pendiente entra en la caja cuando se cobra. Las que se reemplazaron al cobrarlas nunca se cobraron: no están
    private fun cobrosDeCaja(): List<CobroCaja> {
        val lista = mutableListOf<CobroCaja>()
        db.consultar("SELECT CASE WHEN pendiente = 1 THEN cobrada ELSE fecha END, anulada, medio_pago, total FROM operaciones " +
            "WHERE tipo = 'venta' AND (pendiente = 0 OR cobrada != '') ORDER BY fecha, uuid") { q ->
            val medio = normalizarBusqueda(q.texto(2).simplificado())
            lista += CobroCaja(q.texto(0), q.texto(1), medio == "efectivo", medio.isEmpty(), q.real(3))
        }
        return lista
    }

    // La plata entra al cobrar y sale si después se anula (en el período en que se devolvió). Igual que sumarCaja de la PC
    private fun sumarCaja(cobros: List<CobroCaja>, desde: String, hasta: String): MovimientoCaja {
        var ventas = 0
        var cobrado = 0.0
        var devoluciones = 0
        var devuelto = 0.0
        var ventasSinMedio = 0
        var sinMedio = 0.0
        for (c in cobros) {
            val entro = c.cuando > desde && c.cuando <= hasta
            val salio = c.anulada.isNotEmpty() && c.anulada > desde && c.anulada <= hasta
            if (entro == salio) continue
            if (c.efectivo && entro) { ventas++; cobrado += c.total }
            else if (c.efectivo && c.cuando <= desde) { devoluciones++; devuelto += c.total }
            else if (c.sinMedio && entro && c.anulada.isEmpty()) { ventasSinMedio++; sinMedio += c.total }
        }
        return MovimientoCaja(ventas, aCentavos(cobrado), devoluciones, aCentavos(devuelto), ventasSinMedio, aCentavos(sinMedio))
    }

    /** Lo cobrado en efectivo después de [desde] y hasta [hasta] (como las ventas: «2026-12-27T20:40:00»). */
    fun movimientoCaja(desde: String, hasta: String): MovimientoCaja =
        try { sumarCaja(cobrosDeCaja(), desde, hasta) } catch (_: Exception) { MovimientoCaja() }

    /** De [c] se usan desde, fecha (vacía = ahora), inicial, salidas, contado, queda y nota; el efectivo se calcula acá. */
    fun cerrarCaja(c: CierreCaja): Resultado {
        if (listOf(c.inicial, c.salidas, c.contado, c.queda).any { !(it >= 0) }) return Resultado(false, "La plata no puede ser un número negativo.")
        if (aCentavos(c.queda) > aCentavos(c.contado)) return Resultado(false, "No puede quedar más plata de la que hay en la caja.")
        return intentar(0) {
            db.transaccion {
                val fecha = c.fecha.ifEmpty { fechaAhora() }
                val efectivo = sumarCaja(cobrosDeCaja(), c.desde, fecha).efectivo
                val id = db.insertar("INSERT INTO cierres_caja (uuid, desde, fecha, inicial, efectivo, salidas, contado, queda, nota) " +
                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)", uuidNuevo(), c.desde, fecha, aCentavos(c.inicial), efectivo, aCentavos(c.salidas),
                    aCentavos(c.contado), aCentavos(c.queda), c.nota.simplificado())
                marcar("cierres_caja", id)
                Resultado(true, id = id)
            }
        }
    }

    /** Del más nuevo al más viejo. */
    fun cierresDeCaja(limite: Int = 100): List<CierreCaja> = try {
        val lista = mutableListOf<CierreCaja>()
        db.consultar("SELECT id, uuid, desde, fecha, inicial, efectivo, salidas, contado, queda, nota FROM cierres_caja " +
            "WHERE borrado = 0 ORDER BY fecha DESC, uuid LIMIT ?", limite) { q ->
            lista += CierreCaja(q.entero(0), q.texto(1), q.texto(2), q.texto(3), q.real(4), q.real(5), q.real(6), q.real(7), q.real(8), q.texto(9))
        }
        val cobros = if (lista.isEmpty()) emptyList() else cobrosDeCaja()
        lista.map { it.copy(efectivoAhora = sumarCaja(cobros, it.desde, it.fecha).efectivo) }
    } catch (_: Exception) { emptyList() }

    fun borrarCierre(id: Long): Resultado = intentar(id) {
        db.transaccion {
            db.valorEntero("SELECT id FROM cierres_caja WHERE id = ? AND borrado = 0", id) ?: throw Rechazo("Ese cierre ya no existe.")
            db.ejecutar("UPDATE cierres_caja SET borrado = 1 WHERE id = ?", id)
            marcar("cierres_caja", id)
            Resultado(true, id = id)
        }
    }

    // ====================================================================== fotos

    /** La foto del producto (JPG); null si no tiene o todavía no llegó de la PC. */
    fun foto(id: Long): ByteArray? = try {
        db.valorBytes("SELECT f.datos FROM fotos f JOIN productos p ON f.uuid = 'foto-' || p.uuid WHERE p.id = ? AND f.borrado = 0", id)
    } catch (_: Exception) { null }

    /** Los productos que tienen foto, con un número que cambia cuando cambia la foto. */
    fun conFoto(): Map<Long, Long> {
        val fotos = HashMap<Long, Long>()
        try {
            // Mientras falta la nueva se ve la anterior: tiene que ser otro número que cuando llegue
            db.consultar("SELECT p.id, f.modificado - f.falta FROM fotos f JOIN productos p ON f.uuid = 'foto-' || p.uuid " +
                "WHERE f.borrado = 0 AND p.borrado = 0 AND f.datos IS NOT NULL") { fotos[it.entero(0)] = it.entero(1) }
        } catch (_: Exception) {}
        return fotos
    }

    /** [jpg] null = quitarla. */
    fun fijarFoto(id: Long, jpg: ByteArray?): Resultado {
        if (jpg != null && !fotoValida(jpg)) return Resultado(false, "Esa foto no sirve: tiene que ser un JPG de menos de 400 KB.", id)
        return intentar(id) {
            db.transaccion {
                val producto = db.valorTexto("SELECT uuid FROM productos WHERE id = ? AND borrado = 0", id) ?: throw Rechazo("El producto ya no existe.")
                val uuid = PREFIJO_FOTO + producto
                var fila = db.valorEntero("SELECT id FROM fotos WHERE uuid = ?", uuid)
                if (fila != null) db.ejecutar("UPDATE fotos SET datos = ?, borrado = ?, falta = 0 WHERE id = ?", jpg, if (jpg == null) 1 else 0, fila)
                else if (jpg != null) fila = db.insertar("INSERT INTO fotos (uuid, datos) VALUES (?, ?)", uuid, jpg)
                if (fila != null) marcar("fotos", fila)
                Resultado(true, id = id)
            }
        }
    }

    // ====================================================================== copias de seguridad

    fun backup(destino: String): Resultado = intentar(0) {
        val archivo = File(destino)
        archivo.absoluteFile.parentFile?.mkdirs()
        archivo.delete()                                  // VACUUM INTO no sobrescribe
        db.ejecutar("VACUUM INTO '${destino.replace("'", "''")}'")
        Resultado(true)
    }

    val carpetaCopias: String get() = File(File(ruta).absoluteFile.parentFile, "backups").path

    /**
     * Copia automática de cada día en backups/: automatica_AAAA-MM-DD.db. Si la del día ya está no hace nada;
     * quedan las últimas «conservar» (las hechas a mano no se tocan). id = 1 si hizo una.
     */
    fun copiaDiaria(hoy: LocalDate = LocalDate.now(), conservar: Int = 7): Resultado {
        if (ruta == ":memory:" || !abierta) return Resultado(true)
        val carpeta = File(carpetaCopias)
        val nombre = "automatica_$hoy.db"
        if (File(carpeta, nombre).exists()) return Resultado(true)
        // Primero con otro nombre: una copia que quedó a medias no cuenta como la del día
        val temporal = File(carpeta, "$nombre.tmp")
        val r = backup(temporal.path)
        if (!r.ok || !temporal.renameTo(File(carpeta, nombre))) {
            temporal.delete()
            return Resultado(false, if (r.ok) "No se pudo guardar la copia del día." else r.error)
        }
        val patron = Regex("""^automatica_[0-9]{4}-[0-9]{2}-[0-9]{2}\.db$""")
        val automaticas = (carpeta.list() ?: emptyArray()).filter { patron.matches(it) && File(carpeta, it).isFile }.sorted().toMutableList()
        while (automaticas.size > maxOf(1, conservar)) File(carpeta, automaticas.removeAt(0)).delete()
        return Resultado(true, id = 1)
    }

    // ====================================================================== sincronización: filas
    // El formato de cada fila es el de db_sinc.cpp (la PC y las versiones anteriores lo leen igual)

    private fun jsonColumna(id: Long): JSONObject {
        var o = JSONObject()
        db.consultar("SELECT uuid, modificado, autor, borrado, clave, nombre, tipo, orden, visible FROM columnas WHERE id = ?", id) { q ->
            o = JSONObject().put("t", "col").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2))
                .put("del", q.entero(3).toInt()).put("k", q.texto(4)).put("n", q.texto(5)).put("tp", q.texto(6))
                .put("o", q.entero(7).toInt()).put("vis", q.entero(8).toInt())
        }
        return o
    }

    private fun jsonProducto(id: Long): JSONObject {
        var o: JSONObject? = null
        var borrado = false
        db.consultar("SELECT uuid, modificado, autor, borrado, codigo, nombre, categoria, stock_minimo, proveedor, vencimiento, " +
            "medida_bolsa, notas FROM productos WHERE id = ?", id) { q ->
            borrado = q.entero(3) != 0L
            val j = JSONObject().put("t", "prod").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2)).put("del", q.entero(3).toInt())
            if (!borrado) {
                j.put("cod", q.texto(4)).put("n", q.texto(5)).put("cat", q.texto(6)).put("sm", q.entero(7).toInt()).put("prv", q.texto(8))
                    .put("venc", q.texto(9)).put("med", q.texto(10)).put("nt", q.texto(11))
            }
            o = j
        }
        val j = o ?: return JSONObject()
        if (borrado) return j                       // borrado: alcanza con que el otro sepa que ya no está
        val precios = JSONArray()
        db.consultar("SELECT presentacion, precio FROM precios WHERE producto_id = ? ORDER BY orden, id", id) {
            precios.put(JSONObject().put("p", it.texto(0)).put("v", it.real(1)))
        }
        j.put("pr", precios)
        val extra = JSONObject()
        db.consultar("SELECT c.uuid, v.valor FROM valores_extra v JOIN columnas c ON c.id = v.columna_id " +
            "WHERE v.producto_id = ? AND c.borrado = 0", id) { extra.put(it.texto(0), it.texto(1)) }
        j.put("x", extra)
        return j
    }

    private fun jsonAjuste(id: Long): JSONObject {
        var o = JSONObject()
        db.consultar("SELECT uuid, modificado, autor, producto_uuid, delta, fecha, motivo FROM ajustes_stock WHERE id = ?", id) { q ->
            o = JSONObject().put("t", "aj").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2))
                .put("pu", q.texto(3)).put("d", q.entero(4)).put("f", q.texto(5)).put("m", q.texto(6))
        }
        return o
    }

    private fun jsonOperacion(id: Long): JSONObject {
        var o: JSONObject? = null
        db.consultar("SELECT uuid, modificado, autor, tipo, fecha, total, anulada, medio_pago, cliente, descuento, recargo, " +
            "pendiente, cobrada FROM operaciones WHERE id = ?", id) { q ->
            val j = JSONObject().put("t", "op").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2))
                .put("tp", q.texto(3)).put("f", q.texto(4)).put("tot", q.real(5))
            if (q.texto(6).isNotEmpty()) j.put("anul", q.texto(6))
            if (q.texto(7).isNotEmpty()) j.put("mp", q.texto(7))
            if (q.texto(8).isNotEmpty()) j.put("cli", q.texto(8))
            if (q.real(9) > 0) j.put("desc", q.real(9))
            if (q.real(10) > 0) j.put("rec", q.real(10))
            if (q.entero(11) != 0L) j.put("pend", 1)                  // 2.14.0
            if (q.texto(12).isNotEmpty()) j.put("cob", q.texto(12))
            o = j
        }
        val j = o ?: return JSONObject()
        val items = JSONArray()
        db.consultar("SELECT producto_uuid, nombre, presentacion, cantidad, precio_unitario FROM operacion_items " +
            "WHERE operacion_id = ? ORDER BY id", id) { i ->
            items.put(JSONObject().put("pu", i.texto(0)).put("n", i.texto(1)).put("pr", i.texto(2)).put("c", i.entero(3).toInt()).put("pv", i.real(4)))
        }
        j.put("it", items)
        return j
    }

    /** Cuánto queda libre para las fotos en un mensaje. */
    private class Libre(var bytes: Long = FOTOS_POR_MENSAJE)

    private fun jsonFoto(id: Long, libre: Libre): JSONObject {
        var o = JSONObject()
        db.consultar("SELECT uuid, modificado, autor, borrado, falta, datos FROM fotos WHERE id = ?", id) { q ->
            o = JSONObject().put("t", "foto").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2)).put("del", q.entero(3).toInt())
            if (q.entero(3) == 0L && q.entero(4) == 0L) {
                val datos = Base64.getEncoder().encodeToString(q.bytes(5) ?: ByteArray(0))
                if (datos.length <= libre.bytes) {
                    libre.bytes -= datos.length
                    o.put("d", datos)
                }
            }
        }
        return o
    }

    /** Las fotos que faltan; null si no falta ninguna. */
    private fun jsonPideFotos(): JSONObject? {
        val lista = JSONArray()
        db.consultar("SELECT f.uuid FROM fotos f JOIN productos p ON f.uuid = 'foto-' || p.uuid " +
            "WHERE f.falta = 1 AND f.borrado = 0 AND p.borrado = 0 ORDER BY f.id") { lista.put(it.texto(0)) }
        return if (lista.length() == 0) null else JSONObject().put("t", "fpide").put("u", PREFIJO_PIDE_FOTOS + dispositivo).put("l", lista)
    }

    private fun jsonCierre(id: Long): JSONObject {
        var o = JSONObject()
        db.consultar("SELECT uuid, modificado, autor, borrado, desde, fecha, inicial, efectivo, salidas, contado, queda, nota " +
            "FROM cierres_caja WHERE id = ?", id) { q ->
            o = JSONObject().put("t", "caja").put("u", q.texto(0)).put("mod", q.entero(1)).put("aut", q.texto(2)).put("del", q.entero(3).toInt())
            if (q.entero(3) == 0L)
                o.put("ds", q.texto(4)).put("f", q.texto(5)).put("ini", q.real(6)).put("ef", q.real(7)).put("sal", q.real(8))
                    .put("con", q.real(9)).put("q", q.real(10)).put("nt", q.texto(11))
        }
        return o
    }

    override fun cambiosDesde(desde: Long): JSONArray {
        val filas = JSONArray()
        try {
            fun ids(tabla: String): List<Long> {
                val lista = mutableListOf<Long>()
                db.consultar("SELECT id FROM $tabla WHERE cambio > ? ORDER BY cambio", desde) { lista += it.entero(0) }
                return lista
            }
            for (id in ids("columnas")) filas.put(jsonColumna(id))
            for (id in ids("productos")) filas.put(jsonProducto(id))
            for (id in ids("ajustes_stock")) filas.put(jsonAjuste(id))
            for (id in ids("operaciones")) filas.put(jsonOperacion(id))
            for (id in ids("cierres_caja")) filas.put(jsonCierre(id))
            val libre = Libre()
            for (id in ids("fotos")) filas.put(jsonFoto(id, libre))
            jsonPideFotos()?.let { filas.put(it) }
        } catch (_: Exception) {
        }
        return filas
    }

    override fun filasPorUuid(uuids: List<String>): JSONArray {
        val filas = JSONArray()
        try {
            val libre = Libre()
            for (u in uuids) {
                val fila = if (u.startsWith(PREFIJO_PIDE_FOTOS)) jsonPideFotos() else db.valorEntero("SELECT id FROM columnas WHERE uuid = ?", u)?.let { jsonColumna(it) }
                    ?: db.valorEntero("SELECT id FROM productos WHERE uuid = ?", u)?.let { jsonProducto(it) }
                    ?: db.valorEntero("SELECT id FROM ajustes_stock WHERE uuid = ?", u)?.let { jsonAjuste(it) }
                    ?: db.valorEntero("SELECT id FROM operaciones WHERE uuid = ?", u)?.let { jsonOperacion(it) }
                    ?: db.valorEntero("SELECT id FROM cierres_caja WHERE uuid = ?", u)?.let { jsonCierre(it) }
                    ?: db.valorEntero("SELECT id FROM fotos WHERE uuid = ?", u)?.let { jsonFoto(it, libre) }
                if (fila != null) filas.put(fila)
            }
        } catch (_: Exception) {
        }
        return filas
    }

    /** Lo que mandó el otro: gana lo más nuevo. Todo o nada. */
    override fun aplicarCambios(filas: JSONArray): ResultadoAplicar {
        val r = ResultadoAplicar()
        try {
            db.transaccion {
                val tocados = LinkedHashSet<String>()       // productos cuya cantidad hay que volver a calcular
                // Primero las columnas (los productos las nombran por uuid), después productos, ajustes y ventas/compras
                var avanzaronFotos = false     // llegó alguna, o la noticia de una que hay que pedir
                for (tipoFila in listOf("col", "prod", "aj", "op", "caja", "foto", "fpide")) {
                    for (i in 0 until filas.length()) {
                        val o = filas.opt(i) as? JSONObject ?: JSONObject()
                        if (o.txt("t") != tipoFila) continue
                        val uuid = o.txt("u")
                        val mod = o.ent("mod")
                        val aut = o.txt("aut")
                        val del = if (o.ent("del") != 0L) 1 else 0
                        if (uuid.isEmpty()) { r.ignoradas++; continue }
                        when (tipoFila) {
                            "col" -> aplicarColumna(o, uuid, mod, aut, del, r)
                            "prod" -> aplicarProducto(o, uuid, mod, aut, del, r, tocados)
                            "aj" -> {
                                // Los ajustes no se modifican nunca: si ya está, no hay nada que hacer
                                val pu = o.txt("pu")
                                if (pu.isEmpty()) { r.ignoradas++; continue }
                                if (db.valorEntero("SELECT id FROM ajustes_stock WHERE uuid = ?", uuid) == null) {
                                    db.ejecutar("INSERT INTO ajustes_stock (uuid, producto_uuid, delta, fecha, motivo, modificado, autor, cambio) " +
                                        "VALUES (?, ?, ?, ?, ?, ?, ?, ?)", uuid, pu, o.ent("d"), o.txt("f"), o.txt("m"), mod, aut, siguienteCambio())
                                    tocados += pu
                                    r.aplicadas++
                                }
                                r.aceptadas += uuid
                            }
                            "caja" -> aplicarCierre(o, uuid, mod, aut, del, r)
                            "foto" -> if (aplicarFoto(o, uuid, mod, aut, del, r)) avanzaronFotos = true
                            "fpide" -> {
                                // A la PC le faltan estas: van las que están acá (las que no entren, en la próxima vuelta)
                                val faltan = o.arreglo("l")
                                for (j in 0 until faltan.length()) {
                                    val f = faltan.optString(j)
                                    if (db.valorEntero("SELECT id FROM fotos WHERE uuid = ? AND borrado = 0 AND falta = 0", f) != null) r.ganadorasLocales += f
                                }
                                r.aceptadas += uuid
                            }
                            else -> aplicarOperacion(o, uuid, mod, aut, r, tocados)
                        }
                    }
                }
                for (u in tocados) recalcularCantidad(u)
                // Después de tener todo: puede haber llegado otra división de una venta que acá también se dividió
                resolverDivisiones((0 until filas.length()).mapNotNull { (filas.opt(it) as? JSONObject)?.txt("u") }.filter { it.startsWith("div-") }, r)
                // ¿Falta alguna foto? Se pide ya, en esta misma sincronización, mientras sigan llegando
                if (avanzaronFotos && jsonPideFotos() != null) r.ganadorasLocales += PREFIJO_PIDE_FOTOS + dispositivo
            }
        } catch (e: Exception) {
            return ResultadoAplicar(ok = false, error = e.message ?: e.toString())
        }
        return r
    }

    private fun aplicarColumna(o: JSONObject, uuid: String, mod: Long, aut: String, del: Int, r: ResultadoAplicar) {
        val clave = o.txt("k")
        val nombre = o.txt("n").simplificado()
        val tipo = TipoColumna.deTexto(o.txt("tp")).texto
        val orden = o.ent("o").toInt()
        val esencial = clave == CLAVE_NOMBRE || clave == CLAVE_CANTIDAD || clave == CLAVE_PRECIOS
        val visible = if (o.ent("vis") != 0L || clave == CLAVE_NOMBRE) 1 else 0
        if (nombre.isEmpty() || (esencial && del != 0)) { r.ignoradas++; return }
        var local: Triple<Long, Long, String>? = null
        db.consultar("SELECT id, modificado, autor FROM columnas WHERE uuid = ?", uuid) { if (local == null) local = Triple(it.entero(0), it.entero(1), it.texto(2)) }
        val id: Long
        val l = local
        if (l != null) {
            id = l.first
            if (!ganaRemota(mod, aut, l.second, l.third)) {
                if (mod != l.second || aut != l.third) r.ganadorasLocales += uuid
                return
            }
            db.ejecutar("UPDATE columnas SET nombre = ?, tipo = ?, orden = ?, visible = ?, borrado = ?, modificado = ?, autor = ?, cambio = ? " +
                "WHERE id = ?", nombre, tipo, orden, visible, del, mod, aut, siguienteCambio(), id)
        } else {
            id = db.insertar("INSERT INTO columnas (uuid, clave, nombre, tipo, orden, visible, borrado, modificado, autor, cambio) " +
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", uuid, clave, nombre, tipo, orden, visible, del, mod, aut, siguienteCambio())
        }
        if (del != 0 && clave.isEmpty()) db.ejecutar("DELETE FROM valores_extra WHERE columna_id = ?", id)   // se va con lo cargado
        r.aceptadas += uuid
        r.aplicadas++
    }

    private fun aplicarProducto(o: JSONObject, uuid: String, mod: Long, aut: String, del: Int, r: ResultadoAplicar, tocados: MutableSet<String>) {
        val nombre = o.txt("n")
        if (del == 0 && nombre.isBlank()) { r.ignoradas++; return }
        var local: Triple<Long, Long, String>? = null
        db.consultar("SELECT id, modificado, autor FROM productos WHERE uuid = ?", uuid) { if (local == null) local = Triple(it.entero(0), it.entero(1), it.texto(2)) }
        var id = 0L
        local?.let { l ->
            id = l.first
            if (!ganaRemota(mod, aut, l.second, l.third)) {
                if (mod != l.second || aut != l.third) r.ganadorasLocales += uuid
                return
            }
        }
        // El código es único: si otro producto de acá ya lo tiene, se queda con él el de uuid más chico
        // (los dos dispositivos deciden lo mismo) y el otro queda sin código
        var codigo = if (del != 0) "" else o.txt("cod").trim()
        var codigoQuitado = false
        if (codigo.isNotEmpty()) {
            var otro: Pair<Long, String>? = null
            db.consultar("SELECT id, uuid FROM productos WHERE codigo = ? AND borrado = 0 AND uuid != ?", codigo, uuid) {
                if (otro == null) otro = it.entero(0) to it.texto(1)
            }
            otro?.let { (otroId, otroUuid) ->
                if (uuid < otroUuid) {
                    db.ejecutar("UPDATE productos SET codigo = NULL WHERE id = ?", otroId)
                    marcar("productos", otroId)
                    r.ganadorasLocales += otroUuid
                } else {
                    codigo = ""
                    codigoQuitado = true
                }
            }
        }
        val datos = arrayOf<Any?>(textoONulo(codigo), nombre, o.txt("cat"), o.ent("sm").toInt(), o.txt("prv"), textoONulo(o.txt("venc")),
            o.txt("med"), o.txt("nt"), del, mod, aut, siguienteCambio())
        if (id != 0L) {
            db.ejecutar("UPDATE productos SET codigo = ?, nombre = ?, categoria = ?, stock_minimo = ?, proveedor = ?, vencimiento = ?, " +
                "medida_bolsa = ?, notas = ?, borrado = ?, modificado = ?, autor = ?, cambio = ? WHERE id = ?", *datos, id)
        } else {
            id = db.insertar("INSERT INTO productos (uuid, codigo, nombre, categoria, stock_minimo, proveedor, vencimiento, medida_bolsa, " +
                "notas, borrado, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", uuid, *datos)
        }
        db.ejecutar("DELETE FROM precios WHERE producto_id = ?", id)
        db.ejecutar("DELETE FROM valores_extra WHERE producto_id = ?", id)
        if (del == 0) {
            val precios = o.arreglo("pr")
            for (i in 0 until precios.length()) {
                val po = precios.opt(i) as? JSONObject ?: JSONObject()
                db.ejecutar("INSERT INTO precios (producto_id, orden, presentacion, precio) VALUES (?, ?, ?, ?)", id, i, po.txt("p"), po.real("v"))
            }
            val extra = o.objeto("x")
            for (clave in extra.keys()) {
                val col = db.valorEntero("SELECT id FROM columnas WHERE uuid = ? AND borrado = 0 AND clave = ''", clave)
                val valor = extra.txt(clave)
                if (col != null && valor.isNotEmpty())
                    db.ejecutar("INSERT INTO valores_extra (producto_id, columna_id, valor) VALUES (?, ?, ?)", id, col, valor)
            }
        }
        if (codigoQuitado) {                    // lo que quedó distinto acá tiene que volver al otro dispositivo
            marcar("productos", id)
            r.ganadorasLocales += uuid
        } else {
            r.aceptadas += uuid
        }
        tocados += uuid
        r.aplicadas++
    }

    private fun aplicarCierre(o: JSONObject, uuid: String, mod: Long, aut: String, del: Int, r: ResultadoAplicar) {
        val pide = uuid.startsWith(PREFIJO_PIDE)
        val fecha = o.txt("f")
        if (del == 0 && (pide || fecha.isEmpty())) { r.ignoradas++; return }
        var local: Triple<Long, Long, String>? = null
        db.consultar("SELECT id, modificado, autor FROM cierres_caja WHERE uuid = ?", uuid) { if (local == null) local = Triple(it.entero(0), it.entero(1), it.texto(2)) }
        val l = local
        if (l != null) {
            if (!ganaRemota(mod, aut, l.second, l.third)) {
                if (mod != l.second || aut != l.third) r.ganadorasLocales += uuid
                return
            }
            // Un cierre no cambia: lo único que puede llegar es que se borró
            db.ejecutar("UPDATE cierres_caja SET borrado = ?, modificado = ?, autor = ?, cambio = ? WHERE id = ?", del, mod, aut, siguienteCambio(), l.first)
        } else {
            db.ejecutar("INSERT INTO cierres_caja (uuid, desde, fecha, inicial, efectivo, salidas, contado, queda, nota, " +
                "borrado, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", uuid, o.txt("ds"), fecha,
                aCentavos(o.real("ini")), aCentavos(o.real("ef")), aCentavos(o.real("sal")), aCentavos(o.real("con")), aCentavos(o.real("q")),
                o.txt("nt"), del, mod, aut, siguienteCambio())
        }
        r.aceptadas += uuid
        // El otro se acaba de actualizar: van todos los de acá
        if (pide) db.consultar("SELECT uuid FROM cierres_caja WHERE uuid NOT LIKE 'pide-%' ORDER BY id") { r.ganadorasLocales += it.texto(0) }
        else r.aplicadas++
    }

    /** true si llegó una foto, o la noticia de una que hay que pedir. */
    private fun aplicarFoto(o: JSONObject, uuid: String, mod: Long, aut: String, del: Int, r: ResultadoAplicar): Boolean {
        if (uuid.startsWith(PREFIJO_PIDE)) {                  // la PC se acaba de actualizar: van todas las de acá
            db.consultar("SELECT uuid FROM fotos WHERE uuid LIKE 'foto-%' ORDER BY id") { r.ganadorasLocales += it.texto(0) }
            r.aceptadas += uuid
            return false
        }
        val foto: ByteArray? = if (del != 0) null else runCatching { Base64.getDecoder().decode(o.txt("d")) }.getOrNull()?.takeIf { it.isNotEmpty() }
        if (!uuid.startsWith(PREFIJO_FOTO) || (foto != null && !fotoValida(foto))) { r.ignoradas++; return false }
        val falta = if (del == 0 && foto == null) 1 else 0
        class Local(val id: Long, val mod: Long, val aut: String, val falta: Boolean)
        var local: Local? = null
        db.consultar("SELECT id, modificado, autor, falta FROM fotos WHERE uuid = ?", uuid) { if (local == null) local = Local(it.entero(0), it.entero(1), it.texto(2), it.entero(3) != 0L) }
        val l = local
        if (l != null) {
            if (mod == l.mod && aut == l.aut) {
                r.aceptadas += uuid
                if (!l.falta || falta != 0) return false
                db.ejecutar("UPDATE fotos SET datos = ?, falta = 0 WHERE id = ?", foto, l.id)        // la que faltaba
                r.aplicadas++
                return true
            }
            if (!ganaRemota(mod, aut, l.mod, l.aut)) { r.ganadorasLocales += uuid; return false }
            // Si la nueva todavía no llegó, mientras tanto queda la que había
            if (falta != 0) db.ejecutar("UPDATE fotos SET borrado = 0, falta = 1, modificado = ?, autor = ?, cambio = ? WHERE id = ?", mod, aut, siguienteCambio(), l.id)
            else db.ejecutar("UPDATE fotos SET datos = ?, borrado = ?, falta = 0, modificado = ?, autor = ?, cambio = ? WHERE id = ?",
                foto, del, mod, aut, siguienteCambio(), l.id)
        } else {
            db.ejecutar("INSERT INTO fotos (uuid, datos, borrado, falta, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?)",
                uuid, foto, del, falta, mod, aut, siguienteCambio())
        }
        r.aceptadas += uuid
        if (falta == 0) r.aplicadas++                          // la que falta se cuenta cuando llega
        return true
    }

    private fun aplicarOperacion(o: JSONObject, uuid: String, mod: Long, aut: String, r: ResultadoAplicar, tocados: MutableSet<String>) {
        val anulada = o.txt("anul")
        val pendiente = o.ent("pend") != 0L
        val cobrada = o.txt("cob")
        val medioPago = o.txt("mp")
        class Existente(val id: Long, val anulada: String, val recargo: Double, val pendiente: Boolean, val cobrada: String, val medioPago: String)
        var existente: Existente? = null
        db.consultar("SELECT id, anulada, recargo, pendiente, cobrada, medio_pago FROM operaciones WHERE uuid = ?", uuid) {
            if (existente == null) existente = Existente(it.entero(0), it.texto(1), it.real(2), it.entero(3) != 0L, it.texto(4), it.texto(5))
        }
        val e = existente
        if (e != null) {
            // Si llegó cuando este equipo tenía la 2.10 (sin la columna), el recargo quedó en 0: se completa sin marcar
            val recargo = o.real("rec")
            if (recargo > 0 && e.recargo <= 0) db.ejecutar("UPDATE operaciones SET recargo = ? WHERE id = ?", recargo, e.id)
            // Lo mismo si era pendiente de cobro y llegó cuando este equipo tenía la 2.13
            if (pendiente && !e.pendiente) db.ejecutar("UPDATE operaciones SET pendiente = 1 WHERE id = ?", e.id)
            // Las ventas y compras no cambian nunca, salvo para quedar anuladas (el stock vuelve con los ajustes,
            // aparte) o cobradas (2.14.0)
            if (anulada.isNotEmpty() && e.anulada.isEmpty()) {
                db.ejecutar("UPDATE operaciones SET anulada = ?, modificado = ?, autor = ?, cambio = ? WHERE id = ?",
                    anulada, mod, aut, siguienteCambio(), e.id)
                r.aplicadas++
            }
            // Cobrada en los dos lados antes de sincronizar: vale el primer cobro (a igual hora, el orden del medio de
            // pago), así los dos quedan con lo mismo
            val ganaSuCobro = cobrada.isNotEmpty() &&
                (e.cobrada.isEmpty() || cobrada < e.cobrada || (cobrada == e.cobrada && medioPago < e.medioPago))
            if (ganaSuCobro) {
                db.ejecutar("UPDATE operaciones SET cobrada = ?, medio_pago = ?, modificado = ?, autor = ?, cambio = ? WHERE id = ?",
                    cobrada, medioPago, mod, aut, siguienteCambio(), e.id)
                r.aplicadas++
            }
            // Si acá se sabe algo que el otro todavía no (se anuló o se cobró de este lado), hay que devolvérselo
            if ((anulada.isEmpty() && e.anulada.isNotEmpty()) || (!pendiente && e.pendiente) ||
                (!ganaSuCobro && e.cobrada.isNotEmpty() && (cobrada != e.cobrada || medioPago != e.medioPago))) {
                r.ganadorasLocales += uuid
                return
            }
        } else {
            val tipo = if (o.txt("tp") == "compra") "compra" else "venta"
            val idOperacion = db.insertar("INSERT INTO operaciones (uuid, tipo, fecha, total, anulada, medio_pago, cliente, descuento, " +
                "recargo, pendiente, cobrada, modificado, autor, cambio) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                uuid, tipo, o.txt("f"), o.real("tot"), anulada, medioPago, o.txt("cli"), maxOf(0.0, o.real("desc")),
                maxOf(0.0, o.real("rec")), if (pendiente) 1 else 0, cobrada, mod, aut, siguienteCambio())
            val items = o.arreglo("it")
            for (i in 0 until items.length()) {
                val io = items.opt(i) as? JSONObject ?: JSONObject()
                val pu = io.txt("pu")
                val idProducto = db.valorEntero("SELECT id FROM productos WHERE uuid = ?", pu)
                db.ejecutar("INSERT INTO operacion_items (operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, precio_unitario) " +
                    "VALUES (?, ?, ?, ?, ?, ?, ?)", idOperacion, idProducto, pu, io.txt("n"), io.txt("pr"), io.ent("c").toInt(), io.real("pv"))
                if (pu.isNotEmpty()) tocados += pu
            }
            r.aplicadas++
        }
        r.aceptadas += uuid
    }

    // ====================================================================== sincronización: pares

    fun pares(): List<Par> = try {
        val lista = mutableListOf<Par>()
        db.consultar("SELECT dispositivo, nombre, secreto, host, puerto, enviado, recibido, ultima_sinc FROM pares ORDER BY nombre") { q ->
            lista += Par(q.texto(0), q.texto(1), q.texto(2), q.texto(3), q.entero(4).toInt(), q.entero(5), q.entero(6), q.texto(7))
        }
        lista
    } catch (_: Exception) { emptyList() }

    override fun par(dispositivo: String): Par? = pares().firstOrNull { it.dispositivo == dispositivo }

    override fun guardarPar(p: Par) {
        runCatching {
            db.ejecutar("INSERT INTO pares (dispositivo, nombre, secreto, host, puerto, enviado, recibido, ultima_sinc) VALUES (?, ?, ?, ?, ?, ?, ?, ?) " +
                "ON CONFLICT(dispositivo) DO UPDATE SET nombre = excluded.nombre, secreto = excluded.secreto, host = excluded.host, " +
                "puerto = excluded.puerto, enviado = excluded.enviado, recibido = excluded.recibido, ultima_sinc = excluded.ultima_sinc",
                p.dispositivo, p.nombre, p.secreto, p.host, p.puerto, p.enviado, p.recibido, p.ultimaSinc)
        }
    }

    fun eliminarPar(dispositivo: String) {
        runCatching { db.ejecutar("DELETE FROM pares WHERE dispositivo = ?", dispositivo) }
    }
}
