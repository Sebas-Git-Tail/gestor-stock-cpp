// El gestor en Kotlin contra la PC de verdad: el Stock de nucleo/ y el servidor de comun/ en C++
// (herramientas/servidor_gestor). Comprueba que emparejan, sincronizan y abren la misma base igual que hoy
// (las mismas situaciones que tests/tst_sinc.cpp). Si no está compilado, se saltea:
//   cmake -S herramientas/servidor_gestor -B build/servidor_gestor -G Ninja && cmake --build build/servidor_gestor
package ar.gestorstock.app.nucleo

import com.sebastian.comun.sinc.ClienteSinc
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.BufferedReader
import java.io.File
import java.io.InputStreamReader
import java.util.Locale
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit

class CruzadaGestorTest {
    @get:Rule val dir = TemporaryFolder()

    /** La PC: un proceso servidor_gestor. */
    inner class Pc(ruta: String = ":memory:", conServidor: Boolean = true) {
        private val proceso: Process
        private val lineas = LinkedBlockingQueue<String>()
        val puerto: Int

        init {
            val binario = File(System.getenv("SERVIDOR_GESTOR") ?: "../build/servidor_gestor/servidor_gestor")
            assumeTrue("falta compilar ${binario.path}", binario.canExecute())
            val args = mutableListOf(binario.absolutePath, ruta)
            if (!conServidor) args += "sin-servidor"
            proceso = ProcessBuilder(args).redirectErrorStream(true).start()
            procesos += proceso
            Thread { BufferedReader(InputStreamReader(proceso.inputStream, Charsets.UTF_8)).forEachLine { lineas.put(it) } }
                .apply { isDaemon = true }.start()
            puerto = esperar("PUERTO").toInt()
        }

        fun mandar(c: String) { proceso.outputStream.write("$c\n".toByteArray()); proceso.outputStream.flush() }

        fun esperar(vararg prefijos: String): String {
            while (true) {
                val l = lineas.poll(15, TimeUnit.SECONDS) ?: throw AssertionError("la PC no dijo ${prefijos.toList()}")
                if (l.startsWith("FALLO ") && "FALLO" !in prefijos) continue
                for (p in prefijos) {
                    if (l == p) return ""
                    if (l.startsWith("$p ")) return l.removePrefix("$p ")
                }
            }
        }

        /** Una orden que contesta OK id o NO texto. */
        fun orden(c: String): Long {
            mandar(c)
            val r = esperar("OK", "NO")
            if (r.isNotEmpty() && !r.first().isDigit()) throw AssertionError("la PC dijo que no a «$c»: $r")
            return r.substringBefore(' ').toLongOrNull() ?: 0L
        }

        fun resumen(): List<String> { mandar("resumen"); val a = JSONArray(esperar("RESUMEN")); return List(a.length()) { a.getString(it) } }
        fun lista(): List<JSONObject> { mandar("lista"); val a = JSONArray(esperar("LISTA")); return List(a.length()) { a.getJSONObject(it) } }
        fun columnas(): List<JSONObject> { mandar("columnas"); val a = JSONArray(esperar("COLUMNAS")); return List(a.length()) { a.getJSONObject(it) } }
        fun cambios(): JSONArray { mandar("cambios 0"); return JSONArray(esperar("CAMBIOS")) }
        fun operaciones(): List<JSONObject> { mandar("operaciones"); val a = JSONArray(esperar("OPERACIONES")); return List(a.length()) { a.getJSONObject(it) } }
        fun producto(nombre: String) = lista().first { it.getString("nombre") == nombre }
        fun id(nombre: String) = producto(nombre).getLong("id")
        fun columna(nombre: String) = columnas().first { it.getString("nombre") == nombre }

        fun crear(p: Producto) = orden("crear " + jsonDe(p))
        fun vender(vararg lineas: Triple<Long, Int, Double>, datos: JSONObject = JSONObject()) =
            orden("operar venta " + datos.put("lineas", JSONArray(lineas.map { JSONObject().put("id", it.first).put("c", it.second).put("pr", it.third) })))
        fun comprar(vararg lineas: Triple<Long, Int, Double>) =
            orden("operar compra " + JSONObject().put("lineas", JSONArray(lineas.map { JSONObject().put("id", it.first).put("c", it.second).put("pr", it.third) })))

        // Se cierra también su entrada: si no, el hilo que la lee no lo deja terminar y se esperaban los 5 s enteros
        fun salir() { mandar("salir"); proceso.outputStream.close(); proceso.waitFor(5, TimeUnit.SECONDS) }
    }

    private val procesos = mutableListOf<Process>()
    @After fun terminar() { procesos.forEach { it.destroy() } }

    private fun jsonDe(p: Producto) = JSONObject().put("id", p.id).put("uuid", p.uuid).put("codigo", p.codigo).put("nombre", p.nombre)
        .put("categoria", p.categoria).put("cantidad", p.cantidad).put("stockMinimo", p.stockMinimo).put("proveedor", p.proveedor)
        .put("vencimiento", p.vencimiento).put("medidaBolsa", p.medidaBolsa).put("notas", p.notas)
        .put("precios", JSONArray(p.precios.map { JSONObject().put("p", it.presentacion).put("v", it.precio) }))
        .put("extra", JSONObject(p.extra))

    private fun productoDe(o: JSONObject): Producto {
        val pr = o.getJSONArray("precios")
        val x = o.getJSONObject("extra")
        return Producto(id = o.getLong("id"), uuid = o.getString("uuid"), codigo = o.getString("codigo"), nombre = o.getString("nombre"),
            categoria = o.getString("categoria"), cantidad = o.getInt("cantidad"), stockMinimo = o.getInt("stockMinimo"),
            proveedor = o.getString("proveedor"), vencimiento = o.getString("vencimiento"), medidaBolsa = o.getString("medidaBolsa"),
            notas = o.getString("notas"), precios = List(pr.length()) { Precio(pr.getJSONObject(it).getString("p"), pr.getJSONObject(it).getDouble("v")) },
            extra = x.keys().asSequence().associateWith { x.getString(it) })
    }

    /** Lo mismo que resumen() del servidor C++. */
    private fun resumen(s: Stock): List<String> {
        val l = mutableListOf<String>()
        val nombreDeColumna = HashMap<String, String>()
        for (c in s.columnas()) {
            nombreDeColumna[c.uuid] = c.nombre
            l += "col|${c.clave}|${c.nombre}|${c.tipo.texto}|${c.orden}|${if (c.visible) 1 else 0}"
        }
        for (p in s.listar()) {
            val extras = p.extra.map { (k, v) -> (nombreDeColumna[k] ?: "") + "=" + v }.sorted()
            l += "prod|${p.nombre}|${p.codigo}|${p.cantidad}|${textoPrecios(p.precios)}|${p.vencimiento}|${extras.joinToString(",")}"
        }
        fun f2(x: Double) = String.format(Locale.ROOT, "%.2f", x)
        for (o in s.operaciones(1000)) {
            val items = o.items.joinToString(",") { "${it.nombre}x${it.cantidad}@${f2(it.precioUnitario)}" }
            l += "op|${if (o.tipo == TipoOperacion.Venta) "venta" else "compra"}|${f2(o.total)}|${if (o.estaAnulada) 1 else 0}|" +
                "${o.medioPago}|${o.cliente}|${f2(o.descuento)}|${f2(o.recargo)}|${o.fecha.take(10)}|$items" +
                "|${if (o.pendiente) 1 else 0}|${o.cobrada}"
        }
        for (x in s.cierresDeCaja())
            l += "caja|${x.uuid}|${x.desde}|${x.fecha}|${f2(x.inicial)}|${f2(x.efectivo)}|${f2(x.salidas)}|${f2(x.contado)}|${f2(x.queda)}|" +
                "${x.nota}|${f2(x.efectivoAhora)}|${f2(x.esperado)}|${textoDiferencia(x.diferencia)}"
        return l.sorted()
    }

    /** El celular: el Stock en Kotlin y su cliente. */
    private inner class Escenario {
        val pc = Pc()
        val cel = stockEnMemoria()
        val cliente = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto))
        var dispPc = ""

        fun emparejar(): ClienteSinc.Resultado {
            pc.mandar("codigo")
            val codigo = pc.esperar("CODIGO")
            val r = cliente.emparejar("127.0.0.1", pc.puerto, codigo)
            assertTrue(r.mensaje, r.ok)
            pc.esperar("SINCRONIZADO")
            dispPc = cel.pares().single().dispositivo
            return r
        }

        fun sincronizar(): ClienteSinc.Resultado {
            val r = cliente.sincronizar(dispPc)
            if (r.ok) pc.esperar("SINCRONIZADO")
            return r
        }

        fun iguales() = assertEquals(pc.resumen(), resumen(cel))

        fun porNombre(nombre: String) = cel.listar().first { it.nombre == nombre }
    }

    private fun prod(nombre: String, cantidad: Int = 0, codigo: String = "", precios: List<Precio> = emptyList()) =
        Producto(nombre = nombre, cantidad = cantidad, codigo = codigo, precios = precios, categoria = "Almacén")

    // ---------------------------------------------------------------- emparejar y productos
    @Test fun primeraSincronizacionYCambios() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, "A1", listOf(Precio("500 g", 1900.0), Precio("1000 g", 3500.0))))
        e.pc.crear(prod("Sal", 5))
        e.cel.crear(prod("Yerba", 3, "Y1"))
        e.emparejar()                                   // emparejar ya sincroniza
        e.iguales()
        assertEquals(3, e.cel.listar().size)
        assertEquals(11, e.cel.columnas().size)          // las de fábrica y «Ganancia %» no se duplican
        assertEquals(10, e.porNombre("Avena").cantidad)
        assertEquals("Y1", e.pc.producto("Yerba").getString("codigo"))
        assertEquals("Celular", e.cel.nombreDispositivo)
        assertEquals("PC de prueba", e.cel.pares().single().nombre)

        var r = e.sincronizar()
        assertTrue(r.mensaje, r.ok)
        assertEquals(0, r.recibidas)
        assertEquals(0, r.enviadas)

        val avena = productoDe(e.pc.producto("Avena")).copy(precios = listOf(Precio("500 g", 2100.0)), vencimiento = "2027-05-01")
        e.pc.orden("actualizar " + jsonDe(avena))
        assertTrue(e.cel.actualizar(e.porNombre("Sal").copy(nombre = "Sal fina")).ok)
        assertTrue(e.cel.eliminar(e.porNombre("Yerba").id).ok)
        e.pc.crear(prod("Café", 4))
        r = e.sincronizar()
        assertTrue(r.mensaje, r.ok)
        e.iguales()
        assertEquals(3, e.pc.lista().size)
        assertEquals(2100.0, e.porNombre("Avena").precios.first().precio, 0.0)
        assertEquals("2027-05-01", e.porNombre("Avena").vencimiento)

        // Cada fila quedó idéntica en los dos lados (mismo uuid, fecha, autor y datos)
        val filasPc = e.pc.cambios()
        val uuids = List(filasPc.length()) { filasPc.getJSONObject(it).getString("u") }
        val filasCel = e.cel.filasPorUuid(uuids)
        assertEquals(filasPc.length(), filasCel.length())
        for (i in 0 until filasPc.length()) assertJsonIgual(filasPc.getJSONObject(i), filasCel.getJSONObject(i))
    }

    @Test fun conflictoGanaElCambioMasNuevo() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10))
        e.emparejar()
        e.pc.orden("actualizar " + jsonDe(productoDe(e.pc.producto("Avena")).copy(nombre = "Avena (PC)")))
        Thread.sleep(5)
        assertTrue(e.cel.actualizar(e.porNombre("Avena").copy(nombre = "Avena (celular)")).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals("Avena (celular)", e.pc.lista().single().getString("nombre"))
        e.iguales()
        // y al revés
        assertTrue(e.cel.actualizar(e.porNombre("Avena (celular)").copy(nombre = "Avena B")).ok)
        Thread.sleep(5)
        e.pc.orden("actualizar " + jsonDe(productoDe(e.pc.producto("Avena (celular)")).copy(nombre = "Avena A")))
        assertTrue(e.sincronizar().ok)
        assertEquals("Avena A", e.cel.listar().single().nombre)
        e.iguales()
    }

    @Test fun eliminadoEnLosDosLadosYElCodigoQuedaLibre() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, "A1"))
        e.emparejar()
        e.pc.orden("eliminar ${e.pc.id("Avena")}")
        assertTrue(e.sincronizar().ok)
        assertTrue(e.cel.listar().isEmpty())
        assertTrue(e.cel.crear(prod("Otra avena", 1, "A1")).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals("A1", e.pc.producto("Otra avena").getString("codigo"))
        e.iguales()
    }

    @Test fun elMismoCodigoEnLosDosLadosQuedaEnUnSoloProducto() {
        val e = Escenario()
        e.emparejar()
        e.pc.crear(prod("Yerba de la PC", 1, "A1"))
        assertTrue(e.cel.crear(prod("Yerba del celular", 1, "A1")).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals(2, e.pc.lista().size)
        e.iguales()
        val x = e.porNombre("Yerba de la PC"); val y = e.porNombre("Yerba del celular")
        val (con, sin) = if (x.uuid < y.uuid) x to y else y to x
        assertEquals("A1", con.codigo)
        assertTrue(sin.codigo.isEmpty())
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(0, e.sincronizar().enviadas)
    }

    // ---------------------------------------------------------------- columnas
    @Test fun lasColumnasPropiasYLoCargadoViajan() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10))
        e.emparejar()
        val marca = e.pc.orden("columna texto Marca")
        val peso = e.pc.orden("columna numero Peso (kg)")
        val cols = e.pc.columnas()
        val uMarca = cols.first { it.getLong("id") == marca }.getString("uuid")
        val uPeso = cols.first { it.getLong("id") == peso }.getString("uuid")
        e.pc.orden("actualizar " + jsonDe(productoDe(e.pc.producto("Avena")).copy(extra = mapOf(uMarca to "Krocante", uPeso to "2,5"))))
        assertTrue(e.sincronizar().ok)
        assertEquals(13, e.cel.columnas().size)
        e.iguales()
        assertEquals("2.5", e.porNombre("Avena").extra[uPeso])
        assertEquals(1, e.cel.listar("krocante").size)
        // el celular renombra, mueve y oculta
        val idMarcaCel = e.cel.columnas().first { it.nombre == "Marca" }.id
        assertTrue(e.cel.renombrarColumna(idMarcaCel, "Marca comercial").ok)
        assertTrue(e.cel.moverColumna(idMarcaCel, 0).ok)
        assertTrue(e.cel.mostrarColumna(e.cel.columnaPorClave("proveedor")!!.id, false).ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals("Marca comercial", e.pc.columnas().first().getString("nombre"))
        // la PC elimina una propia y quita una de fábrica
        e.pc.orden("quitarColumna $peso")
        e.pc.orden("quitarColumna ${e.pc.columna("Medida bolsa").getLong("id")}")
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(11, e.cel.columnas().size)
        assertEquals(1, e.porNombre("Avena").extra.size)
        assertFalse(e.cel.columnaActiva(CLAVE_MEDIDA))
        // volverla a poner en el celular llega a la PC
        assertTrue(e.cel.restaurarColumna(e.cel.columnasQuitadas().single().id).ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertTrue(e.pc.columnas().any { it.getString("clave") == CLAVE_MEDIDA })
    }

    // ---------------------------------------------------------------- stock
    @Test fun lasVentasYComprasDeLosDosLadosSeSuman() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, precios = listOf(Precio("", 100.0))))
        e.emparejar()
        val idPc = e.pc.id("Avena"); val idCel = e.porNombre("Avena").id
        e.pc.vender(Triple(idPc, 3, 100.0))
        assertTrue(e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(idCel, 4, "", 100.0))).ok)
        e.pc.comprar(Triple(idPc, 5, 0.0))
        assertEquals(6, e.cel.obtener(idCel)!!.cantidad)
        assertTrue(e.sincronizar().ok)
        assertEquals(8, e.pc.producto("Avena").getInt("cantidad"))
        assertEquals(8, e.cel.obtener(idCel)!!.cantidad)
        assertEquals(3, e.cel.operaciones().size)
        e.iguales()
        val otra = e.sincronizar()
        assertTrue(otra.ok)
        assertEquals(0, otra.recibidas)
        assertEquals(8, e.cel.obtener(idCel)!!.cantidad)
        assertEquals(3 + 4 + 5, e.cel.operaciones().sumOf { o -> o.items.sumOf { it.cantidad } })
    }

    @Test fun elDescuentoEnPorcentajeRedondeaIgualQueLaPc() {
        // 12,5 % de $ 1001 = 125,125: std::round lo lleva a 125,13 (kotlin.math.round daría 125,12)
        val e = Escenario()
        e.pc.crear(prod("Yerba", 10, precios = listOf(Precio("", 1001.0))))
        e.emparejar()
        val idPc = e.pc.id("Yerba"); val idCel = e.porNombre("Yerba").id
        e.pc.vender(Triple(idPc, 1, 1001.0), datos = JSONObject().put("desc", 12.5).put("descPct", true))
        val r = e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(idCel, 1, "", 1001.0)),
            DatosVenta(descuento = 12.5, descuentoEnPorcentaje = true))
        assertTrue(r.ok)
        assertEquals(875.87, r.total, 0.0)
        assertTrue(e.sincronizar().ok)
        val ops = e.cel.operaciones()
        assertEquals(2, ops.size)
        for (o in ops) { assertEquals(875.87, o.total, 0.0); assertEquals(125.13, o.descuento, 0.0) }
        e.iguales()
    }

    @Test fun venderLoMismoEnLosDosLadosYCorreccionesManuales() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 1, precios = listOf(Precio("", 100.0))))
        e.emparejar()
        val idPc = e.pc.id("Avena"); val idCel = e.porNombre("Avena").id
        e.pc.vender(Triple(idPc, 1, 100.0))
        assertTrue(e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(idCel, 1, "", 100.0))).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals(0, e.pc.producto("Avena").getInt("cantidad"))
        assertEquals(0, e.cel.obtener(idCel)!!.cantidad)
        e.pc.comprar(Triple(idPc, 5, 0.0))
        assertTrue(e.sincronizar().ok)
        assertEquals(4, e.cel.obtener(idCel)!!.cantidad)
        e.pc.orden("fijar $idPc 20")
        assertTrue(e.sincronizar().ok)
        assertEquals(20, e.cel.obtener(idCel)!!.cantidad)
        assertTrue(e.cel.ajustar(idCel, -2).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals(18, e.pc.producto("Avena").getInt("cantidad"))
        e.iguales()
    }

    @Test fun anularYDatosDeLaVentaViajanEnLosDosSentidos() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, precios = listOf(Precio("", 100.0))))
        e.emparejar()
        e.pc.vender(Triple(e.pc.id("Avena"), 4, 100.0), datos = JSONObject().put("mp", "Transferencia").put("cli", "Juana").put("desc", 50.0))
        assertTrue(e.sincronizar().ok)
        assertEquals(6, e.porNombre("Avena").cantidad)
        val enCel = e.cel.operaciones().first()
        assertEquals("Transferencia", enCel.medioPago)
        assertEquals("Juana", enCel.cliente)
        assertEquals(50.0, enCel.descuento, 0.0)
        assertEquals(350.0, enCel.total, 0.0)
        // se anula en el celular: el stock vuelve en los dos lados y la PC la ve anulada
        assertTrue(e.cel.anularOperacion(enCel.id).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals(10, e.pc.producto("Avena").getInt("cantidad"))
        e.iguales()
        // una venta del celular con recargo en % y descuento llega igual a la PC
        val r = e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(e.porNombre("Avena").id, 2, "", 100.0)),
            DatosVenta("Débito", "Ana", 10.0, true, 5.0, true))
        assertTrue(r.error, r.ok)
        assertEquals(190.0, r.total, 0.0)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        // y se anula en la PC
        val ultima = e.pc.operaciones().first { it.getString("uuid") == e.cel.operaciones().first().uuid }
        e.pc.orden("anular ${ultima.getLong("id")}")
        assertTrue(e.sincronizar().ok)
        assertTrue(e.cel.operaciones().first().estaAnulada)
        assertEquals(10, e.porNombre("Avena").cantidad)
        e.iguales()
    }

    // 2.14.0: ventas pendientes de cobro
    @Test fun lasPendientesSeCobranDesdeCualquieraDeLosDos() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 20, precios = listOf(Precio("", 100.0))))
        e.emparejar()
        val hoy = java.time.LocalDate.now()
        fun reportePc(): String { e.pc.mandar("reporte $hoy $hoy"); return e.pc.esperar("REPORTE") }
        // de la PC, cobrada en el celular
        e.pc.vender(Triple(e.pc.id("Avena"), 4, 100.0), datos = JSONObject().put("cli", "Juana").put("pend", true))
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(16, e.porNombre("Avena").cantidad)
        assertEquals("0.00 0 0", reportePc())
        assertEquals(0.0, e.cel.reporte(hoy, hoy).ventas, 0.0)
        assertTrue(e.cel.cobrarOperaciones(listOf(e.cel.pendientesDeCobro().single().id), "Efectivo").ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals("400.00 1 4", reportePc())
        // del celular, cobrada en la PC
        val r = e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(e.porNombre("Avena").id, 2, "", 100.0)),
            DatosVenta(cliente = "Beto", pendiente = true))
        assertTrue(r.error, r.ok)
        assertTrue(e.sincronizar().ok)
        val enPc = e.pc.operaciones().first { it.getString("uuid") == e.cel.pendientesDeCobro().single().uuid }.getLong("id")
        e.pc.orden("cobrar $enPc Mercado Pago")
        assertTrue(e.sincronizar().ok)
        assertTrue(e.cel.pendientesDeCobro().isEmpty())
        assertEquals("Mercado Pago", e.cel.operaciones().first { it.cliente == "Beto" }.medioPago)
        assertEquals(600.0, e.cel.reporte(hoy, hoy).ventas, 0.0)
        e.iguales()
    }

    @Test fun cobradaEnLosDosLadosOAnuladaDelOtroQuedaIgual() {
        for (caso in listOf("primero la PC", "primero el celular", "anula la PC", "anula el celular")) {
            val e = Escenario()
            e.pc.crear(prod("Avena", 10, precios = listOf(Precio("", 100.0))))
            e.emparejar()
            val enPc = e.pc.vender(Triple(e.pc.id("Avena"), 1, 100.0), datos = JSONObject().put("cli", "Juana").put("pend", true))
            assertTrue(e.sincronizar().ok)
            val enCel = e.cel.pendientesDeCobro().single().id
            when (caso) {
                "primero la PC" -> {
                    e.pc.orden("cobrar $enPc Transferencia"); Thread.sleep(1100)      // la hora se guarda en segundos
                    assertTrue(e.cel.cobrarOperaciones(listOf(enCel), "Efectivo").ok)
                }
                "primero el celular" -> {
                    assertTrue(e.cel.cobrarOperaciones(listOf(enCel), "Transferencia").ok); Thread.sleep(1100)
                    e.pc.orden("cobrar $enPc Efectivo")
                }
                "anula la PC" -> { e.pc.orden("anular $enPc"); assertTrue(e.cel.cobrarOperaciones(listOf(enCel), "Transferencia").ok) }
                else -> { e.pc.orden("cobrar $enPc Transferencia"); assertTrue(e.cel.anularOperacion(enCel).ok) }
            }
            assertTrue(caso, e.sincronizar().ok)
            assertEquals(caso, e.pc.resumen(), resumen(e.cel))
            assertEquals(caso, "Transferencia", e.cel.operaciones().single().medioPago)
            assertEquals(caso, caso.startsWith("anula"), e.cel.operaciones().single().estaAnulada)
            assertEquals(caso, if (caso.startsWith("anula")) 10 else 9, e.porNombre("Avena").cantidad)
            assertTrue(caso, e.sincronizar().ok)
            assertEquals(caso, e.pc.resumen(), resumen(e.cel))
        }
    }

    // 2.15.0: cobrar por partes y con recargo, en uno, en el otro, igual en los dos o distinto en cada uno
    @Test fun divididaAlCobrarQuedaIgualEnLosDos() {
        val hoy = java.time.LocalDate.now()
        for (caso in listOf("en la PC", "en el celular", "igual en los dos", "distinto en cada uno", "entera en la PC")) {
            val e = Escenario()
            e.pc.crear(prod("Avena", 10, precios = listOf(Precio("", 33.35))))
            e.pc.crear(prod("Maní", 10, precios = listOf(Precio("", 300.0))))
            e.pc.crear(prod("Nuez", 10, precios = listOf(Precio("", 50.0))))
            e.emparejar()
            val enPc = e.pc.vender(Triple(e.pc.id("Avena"), 2, 33.35), Triple(e.pc.id("Maní"), 1, 300.0), Triple(e.pc.id("Nuez"), 1, 50.0),
                datos = JSONObject().put("cli", "Juana").put("pend", true))
            assertTrue(e.sincronizar().ok)
            fun celular(renglon: Int, recargo: Double) =
                e.cel.cobrar(listOf(CobroVenta(e.cel.pendientesDeCobro().single().id, setOf(renglon))), "Crédito", recargo, true).let { assertTrue(it.error, it.ok) }
            when (caso) {
                "en la PC" -> e.pc.orden("cobrarparte $enPc 0 15 Crédito")
                "en el celular" -> celular(0, 15.0)
                "igual en los dos" -> { e.pc.orden("cobrarparte $enPc 0 15 Crédito"); celular(0, 15.0) }
                "distinto en cada uno" -> { e.pc.orden("cobrarparte $enPc 0 0 Crédito"); celular(1, 0.0); celular(1, 0.0) }
                else -> { e.pc.orden("cobrar $enPc Efectivo"); celular(0, 0.0) }
            }
            assertTrue(caso, e.sincronizar().ok)
            assertTrue(caso, e.sincronizar().ok)
            assertEquals(caso, e.pc.resumen(), resumen(e.cel))
            assertEquals(caso, listOf(8, 9, 9), listOf("Avena", "Maní", "Nuez").map { e.porNombre(it).cantidad })
            val recargo = if (caso in listOf("distinto en cada uno", "entera en la PC")) 0.0 else 10.01      // 15 % de 66,70 = 10,005
            assertEquals(caso, 416.70 + recargo, e.cel.reporte(hoy, hoy).ventas + e.cel.pendientesDeCobro().sumOf { it.total }, 0.001)
        }
    }

    // 2.16.0: con dos meses y medio de movimientos al azar, los dos piden lo mismo (y la cuenta no cambia la base)
    @Test fun queComprarDaLoMismo() {
        val azar = java.util.Random(2716)
        val hoy = java.time.LocalDate.of(2026, 12, 26)
        val ruta = dir.root.resolve("comprar.db").path
        val s = stockEn(ruta)
        val proveedores = listOf("Titán", "TITAN", "  Molinos ", "Ñandú", "", "Titán/Molinos", "ñandu O Titán", "molinos -Z", "Z/S", "Coca-Cola", "coca-cola/Titán", "Titán-Pérez", "Ñandú-Molinos")
        val cantidades = HashMap<Long, Int>()
        for (i in 0 until 120) {
            val inicial = azar.nextInt(12)
            val p = prod("Producto ${"áÁeñz"[i % 5]} $i", inicial).copy(proveedor = proveedores[azar.nextInt(proveedores.size)],
                stockMinimo = if (azar.nextInt(6) == 0) 1 + azar.nextInt(5) else 0)
            cantidades[s.crear(p).id] = inicial
        }
        val ids = cantidades.keys.sorted()
        val fechas = mutableListOf<String>()
        for (n in 75 downTo 0) repeat(azar.nextInt(9)) {                       // en orden: nunca se vende lo que no hay
            val id = ids[azar.nextInt(ids.size)]
            val hay = s.obtener(id)!!.cantidad
            val venta = hay > 0 && azar.nextInt(5) != 0
            val r = s.registrarOperacion(if (venta) TipoOperacion.Venta else TipoOperacion.Compra,
                listOf(LineaOperacion(id, if (venta) 1 + azar.nextInt(minOf(hay, 5)) else 1 + azar.nextInt(8), "", 100.0)),
                if (venta && azar.nextInt(6) == 0) DatosVenta(cliente = "Juana", pendiente = true) else DatosVenta())
            assertTrue(r.error, r.ok)
            fechas += "UPDATE operaciones SET fecha = '${hoy.minusDays(n.toLong())}T1${n % 10}:00:00' WHERE id = ${r.id}"
            if (venta && azar.nextInt(10) == 0) assertTrue(s.anularOperacion(r.id).ok)
        }
        s.cerrar()
        sqlCrudo(ruta, *fechas.toTypedArray(), "UPDATE ajustes_stock SET fecha = '${hoy.minusDays(80)}T09:00:00' WHERE uuid NOT LIKE 'anul-%'",
            "UPDATE ajustes_stock SET fecha = '${hoy.minusDays(9)}T09:00:00' WHERE uuid NOT LIKE 'anul-%' AND id % 11 = 0 " +
                "AND producto_uuid NOT IN (SELECT producto_uuid FROM operacion_items)")
        val cel = stockEn(ruta)
        val pc = Pc(ruta, conServidor = false)
        for (semanas in listOf(1, 2, 4, 8)) {
            pc.mandar("quecomprar $semanas $hoy")
            val a = JSONArray(pc.esperar("QUECOMPRAR"))
            val delCelular = cel.queComprar(semanas, hoy).map {
                listOf(it.proveedor, it.nombre, textoRitmo(it.vendidas, it.dias), it.vendidas, it.dias, it.quedan, it.minimo, it.pedir, it.otroProveedor).joinToString("|")
            }
            assertTrue("$semanas: ${delCelular.size}", delCelular.size > 20)
            assertEquals(7, delCelular.map { it.substringBefore('|') }.distinct().size)     // Titán, Molinos, Ñandú, Z/S, Coca-Cola, Titán-Pérez y sin proveedor
            assertEquals("$semanas semanas", List(a.length()) { a.getString(it) }, delCelular)
        }
        cel.cerrar()
    }

    // 2.19.0: con vencimientos, costos y ventas al azar, los dos ven lo mismo en juego y sugieren la misma oferta
    @Test fun loQueVenceDaLoMismo() {
        val azar = java.util.Random(2719)
        val hoy = java.time.LocalDate.of(2026, 12, 27)
        val ruta = dir.root.resolve("vence.db").path
        val s = stockEn(ruta)
        for (i in 0 until 160) {
            val precio = if (azar.nextInt(12) == 0) 0.0 else if (azar.nextInt(4) == 0) azar.nextInt(900000) / 100.0 else 100.0 * (1 + azar.nextInt(90))
            assertTrue(s.crear(prod("Producto ${"áÁeñz"[i % 5]} $i", azar.nextInt(14), precios = listOfNotNull(Precio(if (i % 3 == 0) "500 g" else "", precio), if (i % 2 == 0) Precio("1 kg", 9999.0) else null))
                .copy(vencimiento = if (azar.nextInt(8) == 0) "" else hoy.plusDays(azar.nextInt(110) - 10L).toString(),
                    extra = if (azar.nextInt(4) == 0) mapOf(UUID_COLUMNA_GANANCIA to listOf("0", "30", "45.5", "3")[azar.nextInt(4)]) else emptyMap())).ok)
        }
        val fechas = mutableListOf<String>()
        for (n in 60 downTo 0) repeat(azar.nextInt(9)) {
            val p = s.listar().let { it[azar.nextInt(it.size)] }
            val venta = p.cantidad > 0 && azar.nextInt(5) != 0
            val r = s.registrarOperacion(if (venta) TipoOperacion.Venta else TipoOperacion.Compra, listOf(LineaOperacion(p.id,
                if (venta) 1 + azar.nextInt(minOf(p.cantidad, 4)) else 1 + azar.nextInt(6), "", if (azar.nextBoolean()) p.precios.first().precio * (5 + azar.nextInt(4)) / 10 else 0.0)))
            assertTrue(r.error, r.ok)
            fechas += "UPDATE operaciones SET fecha = '${hoy.minusDays(n.toLong())}T10:00:00' WHERE id = ${r.id}"
        }
        s.cerrar()
        sqlCrudo(ruta, *fechas.toTypedArray(), "UPDATE ajustes_stock SET fecha = '${hoy.minusDays(70)}T09:00:00'")
        val cel = stockEn(ruta)
        val pc = Pc(ruta, conServidor = false)
        val vistos = HashSet<String>()
        for (ganancia in listOf(0.0, 30.0, 12.5)) {
            assertTrue(cel.fijarGananciaHabitual(ganancia).ok)                 // la PC lee la que guardó el celular
            assertEquals(ganancia, cel.gananciaHabitual(), 0.0)
            for (dias in listOf(15, 30, 90)) {
                pc.mandar("porvencer $dias $hoy")
                val a = JSONArray(pc.esperar("PORVENCER"))
                val lista = cel.porVencer(dias, hoy)
                val delCelular = listOf(textoRescate(lista)) + lista.map {
                    listOf(it.nombre, it.presentacion, textoVence(it), it.quedan, it.sobran, formatearPrecio(it.enJuego),
                        String.format(java.util.Locale.US, "%.2f", it.costo), textoCosto(it), textoOferta(it)).joinToString("|")
                }
                assertTrue("$dias: ${lista.size}", lista.size > 15)
                assertEquals("$dias días, $ganancia %", List(a.length()) { a.getString(it) }, delCelular)
                assertTrue(lista.all { it.oferta == 0.0 || (it.oferta >= it.costo && it.oferta < it.precio) })
                vistos += lista.map { textoOferta(it).substringBefore(" (").substringBefore("$") + it.costoEstimado }
            }
        }
        // Con el sorteo aparecieron todos los casos: con oferta (y con el costo estimado), vencido, a tiempo, sin precio, sin costo y sin lugar
        for (caso in listOf("false", "true", "Ya venciófalse", "Se vende a tiempofalse", "No tiene preciofalse", "Falta saber el costofalse", "No se puede bajar sin perderfalse"))
            assertTrue("$caso en $vistos", caso in vistos)
        pc.mandar("ganancia 45.5")
        pc.esperar("OK")
        assertEquals(45.5, cel.gananciaHabitual(), 0.0)
        cel.cerrar()
    }

    // 2.17.0: con ventas, cobros y devoluciones al azar, los dos cuentan el mismo efectivo
    @Test fun elEfectivoDaLoMismo() {
        val azar = java.util.Random(2717)
        val ruta = dir.root.resolve("caja.db").path
        val s = stockEn(ruta)
        val id = s.crear(prod("Avena", 100000)).id
        val base = java.time.LocalDateTime.of(2026, 12, 1, 9, 0)
        fun hora(n: Int) = base.plusMinutes(n * 37L).format(java.time.format.DateTimeFormatter.ofPattern("uuuu-MM-dd'T'HH:mm:ss"))
        val sentencias = mutableListOf<String>()
        val medios = listOf("Efectivo", "Efectivo", "efectivo", "Transferencia", "Débito", "")
        for (n in 0 until 300) {
            val pendiente = azar.nextInt(5) == 0
            val r = s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(id, 1 + azar.nextInt(3), "", azar.nextInt(900000) / 100.0)),
                if (pendiente) DatosVenta(cliente = "Juana", pendiente = true) else DatosVenta(medioPago = medios[azar.nextInt(medios.size)]))
            assertTrue(r.error, r.ok)
            sentencias += "UPDATE operaciones SET fecha = '${hora(n)}' WHERE id = ${r.id}"
            if (pendiente && azar.nextInt(3) != 0) {
                assertTrue(s.cobrar(listOf(CobroVenta(r.id)), medios[azar.nextInt(5)], if (azar.nextBoolean()) 10.0 else 0.0, true).ok)
                val cobrada = s.operaciones(5).first { it.cobrada.isNotEmpty() && it.id >= r.id }
                sentencias += "UPDATE operaciones SET cobrada = '${hora(n + azar.nextInt(60))}' WHERE id = ${cobrada.id}"
            } else if (azar.nextInt(6) == 0) {
                assertTrue(s.anularOperacion(r.id).ok)
                sentencias += "UPDATE operaciones SET anulada = '${hora(n + azar.nextInt(60))}' WHERE id = ${r.id}"
            }
        }
        s.cerrar()
        sqlCrudo(ruta, *sentencias.toTypedArray())
        val cel = stockEn(ruta)
        val pc = Pc(ruta, conServidor = false)
        fun f2(x: Double) = String.format(Locale.ROOT, "%.2f", x)
        var conDevoluciones = 0
        repeat(60) {
            val a = azar.nextInt(300)
            val desde = hora(a)
            val hasta = hora(a + azar.nextInt(80))
            val m = cel.movimientoCaja(desde, hasta)
            if (m.devoluciones > 0) conDevoluciones++
            pc.mandar("caja $desde $hasta")
            assertEquals("$desde $hasta", pc.esperar("CAJA"),
                "${m.ventas}|${f2(m.cobrado)}|${m.devoluciones}|${f2(m.devuelto)}|${m.ventasSinMedio}|${f2(m.sinMedio)}")
        }
        assertTrue("$conDevoluciones", conDevoluciones > 10)
        cel.cerrar()
    }

    // 2.18.0: los mismos precios nuevos, con el mismo proveedor y la misma categoría en cada renglón
    @Test fun losPreciosNuevosDanLoMismo() {
        val azar = java.util.Random(2718)
        val ruta = dir.root.resolve("precios.db").path
        val s = stockEn(ruta)
        val proveedores = listOf("Titán", "TITAN", " Molinos ", "", "Titán/Molinos", "molinos - Z", "Coca-Cola", "Titán-Pérez")
        val categorias = listOf("Almacén", "ALMACEN", " Frutos  secos", "", "ñoquis", "Ñoquis")
        for (i in 0 until 150) {
            val precios = List(1 + azar.nextInt(3)) { n ->
                Precio(if (n == 0) "" else "$n kg", when (azar.nextInt(4)) { 0 -> azar.nextInt(2000000) / 100.0; 1 -> azar.nextInt(300) / 100.0; else -> azar.nextInt(300) * 100.0 })
            }
            assertTrue(s.crear(prod("${listOf("Ñandú", "avena", "Ávena", "Zapallo")[i % 4]} ${i / 7}", 1, precios = precios)
                .copy(proveedor = proveedores[azar.nextInt(proveedores.size)], categoria = categorias[azar.nextInt(categorias.size)])).ok)
        }
        s.cerrar()
        val cel = stockEn(ruta)
        val pc = Pc(ruta, conServidor = false)
        fun f2(x: Double) = String.format(Locale.ROOT, "%.2f", x)
        repeat(60) { vuelta ->
            val porcentaje = if (vuelta % 3 == 0) (azar.nextInt(1990) - 990) / 10.0 else (azar.nextInt(30000) - 9900) / 100.0
            val redondeo = REDONDEOS[vuelta % REDONDEOS.size]
            pc.mandar("precios $porcentaje $redondeo")
            val a = JSONArray(pc.esperar("PRECIOS"))
            val delCelular = cel.preciosActuales().map {
                val nuevo = precioNuevo(it.antes, porcentaje, redondeo.toDouble())
                assertTrue("${it.antes} $porcentaje $redondeo: $nuevo", nuevo > 0 && (if (porcentaje >= 0) nuevo >= it.antes else nuevo <= it.antes))
                listOf(it.proveedor, it.otroProveedor, it.categoria, it.producto, it.presentacion, f2(it.antes), f2(nuevo)).joinToString("|")
            }
            assertTrue(delCelular.size > 200)
            assertEquals("$porcentaje $redondeo", List(a.length()) { a.getString(it) }, delCelular)
        }
        cel.cerrar()
    }

    @Test fun losPreciosCambiadosEnTandaViajanYSeDeshacen() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, "A1", listOf(Precio("500 g", 1900.0), Precio("1 kg", 3500.0))))
        e.pc.crear(prod("Sal", 5, precios = listOf(Precio("", 800.0))))
        e.pc.crear(prod("Té", 5, precios = listOf(Precio("", 0.0))))
        e.emparejar()
        fun precios(nombre: String) = e.porNombre(nombre).precios.map { it.precio }
        // La PC los cambia, el celular los recibe y toca uno: al deshacer en la PC, ese queda
        e.pc.orden("cambiarprecios 10 100")
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(listOf(2100.0, 3900.0), precios("Avena"))
        assertEquals(listOf(900.0), precios("Sal"))
        assertEquals(CambioAnterior(), e.cel.ultimoCambioPrecios())           // se deshace donde se hizo
        assertTrue(e.cel.actualizar(e.porNombre("Sal").copy(precios = listOf(Precio("", 950.0)))).ok)
        assertTrue(e.sincronizar().ok)
        e.pc.mandar("deshacerprecios")
        assertEquals("2 1", e.pc.esperar("OK"))
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(listOf(1900.0, 3500.0), precios("Avena"))
        assertEquals(listOf(950.0), precios("Sal"))

        // Y al revés
        val cambios = e.cel.preciosActuales().map { it.copy(despues = precioNuevo(it.antes, -20.0, 50.0)) }
        assertEquals(3, cambios.size)
        assertTrue(e.cel.cambiarPrecios(cambios, "20 % menos").ok)
        assertEquals(CambioAnterior(e.cel.ultimoCambioPrecios().fecha, "20 % menos", 3), e.cel.ultimoCambioPrecios())
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(listOf(1500.0, 2800.0), precios("Avena"))
        val conLaListaVieja = e.cel.cambiarPrecios(cambios, "otra vez")
        assertFalse(conLaListaVieja.ok)
        assertTrue(conLaListaVieja.error, "No se cambió ninguno" in conLaListaVieja.error)
        e.pc.orden("eliminar ${e.pc.id("Sal")}")
        assertTrue(e.sincronizar().ok)
        assertEquals(PreciosDeshechos(true, "", 2, 1), e.cel.deshacerCambioPrecios())
        assertFalse(e.cel.deshacerCambioPrecios().ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(listOf(1900.0, 3500.0), precios("Avena"))
        assertEquals(10, e.porNombre("Avena").cantidad)

        // Dos precios con la misma presentación: cada uno vuelve al suyo
        assertTrue(e.cel.crear(prod("Doble", 1, precios = listOf(Precio("", 200.0), Precio("", 100.0)))).ok)
        assertTrue(e.cel.cambiarPrecios(e.cel.preciosActuales().filter { it.producto == "Doble" }.map { it.copy(despues = it.antes + 100) }, "dos").ok)
        assertEquals(PreciosDeshechos(true, "", 2, 0), e.cel.deshacerCambioPrecios())
        assertEquals(listOf(200.0, 100.0), precios("Doble"))
    }

    @Test fun losCierresDeCajaViajan() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 100, precios = listOf(Precio("", 100.0))))
        e.emparejar()
        fun cierre(contado: Double, nota: String) = JSONObject().put("desde", "2020-01-01T00:00:00").put("inicial", 1000.0).put("salidas", 50.25)
            .put("contado", contado).put("queda", 500.0).put("nota", nota).toString()
        assertTrue(e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(e.porNombre("Avena").id, 3, "", 100.1)),
            DatosVenta(medioPago = "Efectivo")).ok)
        e.pc.orden("cerrarcaja " + cierre(900.0, "Sin la venta del celular"))
        assertTrue(e.cel.cerrarCaja(CierreCaja(desde = "2020-01-01T00:00:00", inicial = 1000.0, contado = 1300.3, queda = 200.0, nota = "Ñandú  & «co»")).ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(2, e.cel.cierresDeCaja().size)
        assertEquals("Justo", textoDiferencia(e.cel.cierresDeCaja().first { it.nota.startsWith("Ñandú & «co»") }.diferencia))
        assertEquals(300.3, e.cel.cierresDeCaja().first { it.nota.startsWith("Sin") }.let { it.efectivoAhora - it.efectivo }, 0.001)
        assertTrue(e.cel.borrarCierre(e.cel.cierresDeCaja().first { it.nota.startsWith("Sin") }.id).ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(1, e.pc.resumen().count { it.startsWith("caja|") })
    }

    /** Con pinta de JPG y del tamaño pedido; distinta para cada semilla. */
    private fun fotoDe(semilla: Int, bytes: Int = 2000) = ByteArray(bytes).also { java.util.Random(semilla.toLong()).nextBytes(it) }
        .also { it[0] = -1; it[1] = -40; it[2] = -1 }
    private fun base64(b: ByteArray) = java.util.Base64.getEncoder().encodeToString(b)
    private fun fotosDe(pc: Pc): List<String> { pc.mandar("fotos"); val a = JSONArray(pc.esperar("FOTOS")); return List(a.length()) { a.getString(it) } }
    private fun fotosDe(s: Stock): List<String> {
        val con = s.conFoto()
        return s.listar().filter { it.id in con }.map { p ->
            p.nombre + "|" + java.security.MessageDigest.getInstance("MD5").digest(s.foto(p.id)!!).joinToString("") { "%02x".format(it) }
        }.sorted()
    }

    // 2.20.0
    @Test fun lasFotosViajan() {
        val e = Escenario()
        for (n in listOf("Avena", "Sal", "Té")) e.pc.crear(prod(n, 1))
        e.pc.orden("foto ${e.pc.id("Avena")} ${base64(fotoDe(1))}")
        e.emparejar()
        assertEquals(1, e.cel.conFoto().size)
        assertArrayEquals(fotoDe(1), e.cel.foto(e.porNombre("Avena").id))
        assertTrue(e.cel.fijarFoto(e.porNombre("Sal").id, fotoDe(2)).ok)
        assertTrue(e.cel.fijarFoto(e.porNombre("Té").id, fotoDe(5, Stock.MAX_FOTO)).ok)
        assertTrue(e.sincronizar().ok)
        assertEquals(3, fotosDe(e.pc).size)
        assertEquals(fotosDe(e.pc), fotosDe(e.cel))
        // Las dos cambian la misma: gana la última. Y otra se quita
        e.pc.orden("foto ${e.pc.id("Avena")} ${base64(fotoDe(3))}")
        Thread.sleep(5)
        assertTrue(e.cel.fijarFoto(e.porNombre("Avena").id, fotoDe(4)).ok)
        e.pc.orden("foto ${e.pc.id("Sal")}")
        assertTrue(e.sincronizar().ok)
        assertEquals(2, fotosDe(e.pc).size)
        assertEquals(fotosDe(e.pc), fotosDe(e.cel))
        assertArrayEquals(fotoDe(4), e.cel.foto(e.porNombre("Avena").id))
        val r = e.sincronizar()
        assertEquals(0, r.recibidas + r.enviadas)
        // Cada fila quedó idéntica en los dos lados
        val filasPc = e.pc.cambios()
        val filasCel = e.cel.filasPorUuid(List(filasPc.length()) { filasPc.getJSONObject(it).getString("u") })
        assertEquals(filasPc.length(), filasCel.length())
        for (i in 0 until filasPc.length()) assertJsonIgual(filasPc.getJSONObject(i), filasCel.getJSONObject(i))
    }

    // Más de las que entran en una sincronización (4 vueltas de 6 MB): el resto llega en la siguiente, sin perder ninguna
    @Test fun muchasFotosVanEnTandas() {
        val cuantas = 200
        for (delCelular in listOf(true, false)) {
            val e = Escenario()
            for (i in 0 until cuantas) {
                val foto = fotoDe(i, 100000)
                if (delCelular) assertTrue(e.cel.fijarFoto(e.cel.crear(prod("P$i")).id, foto).ok)
                else e.pc.orden("foto ${e.pc.crear(prod("P$i"))} ${base64(foto)}")
            }
            e.emparejar()
            val primera = if (delCelular) fotosDe(e.pc).size else fotosDe(e.cel).size
            assertTrue("$delCelular: $primera", primera in 100 until cuantas)
            assertTrue(e.sincronizar().ok)
            assertEquals(cuantas, fotosDe(e.pc).size)
            assertEquals(fotosDe(e.pc), fotosDe(e.cel))
            val r = e.sincronizar()
            assertEquals(0, r.recibidas + r.enviadas)
        }
    }

    // Uno de los dos no conocía las fotos cuando el otro ya las tenía, y se actualizó después
    @Test fun lasFotosLleganAlQueSeActualizaDespues() {
        for (tarde in listOf("cel", "pc")) {
            val rutaPc = dir.root.resolve("pc_foto_$tarde.db").path
            val rutaCel = dir.root.resolve("cel_foto_$tarde.db").path
            var pc = Pc(rutaPc)
            var cel = stockEn(rutaCel)
            pc.crear(prod("Avena", 1))
            pc.mandar("codigo")
            assertTrue(ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).emparejar("127.0.0.1", pc.puerto, pc.esperar("CODIGO")).ok)
            pc.esperar("SINCRONIZADO")
            if (tarde == "pc") assertTrue(cel.fijarFoto(cel.listar().single().id, fotoDe(9)).ok)
            else pc.orden("foto ${pc.id("Avena")} ${base64(fotoDe(9))}")
            fun sincronizar(): ClienteSinc.Resultado {
                val p = cel.pares().single()
                cel.guardarPar(p.copy(host = "127.0.0.1", puerto = pc.puerto))
                val s = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).sincronizar(p.dispositivo)
                assertTrue("$tarde: ${s.mensaje}", s.ok)
                pc.esperar("SINCRONIZADO")
                return s
            }
            sincronizar()
            cel.cerrar()
            pc.salir()
            sqlCrudo(if (tarde == "pc") rutaPc else rutaCel, "DROP TABLE fotos")       // como lo deja una 2.19
            pc = Pc(rutaPc)
            cel = stockEn(rutaCel)
            sincronizar()
            assertEquals(tarde, 1, fotosDe(pc).size)
            assertEquals(tarde, fotosDe(pc), fotosDe(cel))
            assertEquals(tarde, 0, sincronizar().let { it.recibidas + it.enviadas })
            cel.cerrar()
            pc.salir()
        }
    }

    // Uno de los dos no conocía los cierres cuando el otro ya los hacía, y se actualizó después
    @Test fun losCierresLleganAlQueSeActualizaDespues() {
        for (tarde in listOf("el celular", "la PC")) {
            val rutaPc = dir.root.resolve("pc_caja_${tarde.takeLast(2)}.db").path
            val rutaCel = dir.root.resolve("cel_caja_${tarde.takeLast(2)}.db").path
            var pc = Pc(rutaPc)
            var cel = stockEn(rutaCel)
            pc.mandar("codigo")
            val r = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).emparejar("127.0.0.1", pc.puerto, pc.esperar("CODIGO"))
            assertTrue(r.mensaje, r.ok)
            pc.esperar("SINCRONIZADO")
            if (tarde == "la PC") assertTrue(cel.cerrarCaja(CierreCaja(contado = 700.0)).ok)
            else pc.orden("cerrarcaja {\"contado\":700}")
            fun sincronizar() {
                val p = cel.pares().single()
                cel.guardarPar(p.copy(host = "127.0.0.1", puerto = pc.puerto))
                val s = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).sincronizar(p.dispositivo)
                assertTrue("$tarde: ${s.mensaje}", s.ok)
                pc.esperar("SINCRONIZADO")
            }
            sincronizar()
            cel.cerrar()
            pc.salir()
            // Como lo deja una 2.16: la fila pasó, la sincronización quedó al día y no guardó nada
            sqlCrudo(if (tarde == "la PC") rutaPc else rutaCel, "DROP TABLE cierres_caja")
            pc = Pc(rutaPc)
            cel = stockEn(rutaCel)
            sincronizar()
            assertEquals(tarde, 1, cel.cierresDeCaja().size)
            assertEquals(tarde, pc.resumen(), resumen(cel))
            assertTrue(tarde, pc.resumen().any { it.startsWith("caja|") })
            cel.cerrar()
            pc.salir()
        }
    }

    // Uno de los dos recibió la venta pendiente con la 2.13 (sin entenderla) y se actualizó después
    @Test fun laPendienteSeCompletaEnElQueSeActualizaDespues() {
        fun comoLa213(ruta: String) = sqlCrudo(ruta, "ALTER TABLE operaciones DROP COLUMN pendiente", "ALTER TABLE operaciones DROP COLUMN cobrada")
        for (tarde in listOf("el celular", "la PC")) {
            val rutaPc = dir.root.resolve("pc $tarde.db").path.replace(' ', '_')
            val rutaCel = dir.root.resolve("cel $tarde.db").path.replace(' ', '_')
            var pc = Pc(rutaPc)
            var cel = stockEn(rutaCel)
            pc.crear(prod("Avena", 10))
            pc.mandar("codigo")
            val r = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).emparejar("127.0.0.1", pc.puerto, pc.esperar("CODIGO"))
            assertTrue(r.mensaje, r.ok)
            pc.esperar("SINCRONIZADO")
            pc.vender(Triple(pc.id("Avena"), 3, 100.0), datos = JSONObject().put("cli", "Juana").put("pend", true))
            fun sincronizar() {
                val p = cel.pares().single()
                cel.guardarPar(p.copy(host = "127.0.0.1", puerto = pc.puerto))       // la PC cambia de puerto al reabrirse
                val s = ClienteSinc(cel, PERFIL_GESTOR.copy(puerto = pc.puerto)).sincronizar(p.dispositivo)
                assertTrue("$tarde: ${s.mensaje}", s.ok)
                pc.esperar("SINCRONIZADO")
            }
            sincronizar()
            cel.cerrar()
            pc.salir()
            comoLa213(if (tarde == "la PC") rutaPc else rutaCel)
            pc = Pc(rutaPc)
            cel = stockEn(rutaCel)
            sincronizar()
            assertEquals(tarde, 1, cel.pendientesDeCobro().size)
            assertEquals(tarde, pc.resumen(), resumen(cel))
            assertTrue(tarde, pc.resumen().any { it.startsWith("op|") && it.endsWith("|1|") })
            cel.cerrar()
            pc.salir()
        }
    }

    @Test fun vendidoEnUnLadoYEliminadoEnElOtro() {
        val e = Escenario()
        e.pc.crear(prod("Avena", 10, precios = listOf(Precio("", 100.0))))
        e.pc.crear(prod("Sal", 10, precios = listOf(Precio("", 50.0))))
        e.emparejar()
        e.pc.orden("eliminar ${e.pc.id("Avena")}")
        assertTrue(e.cel.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(e.porNombre("Avena").id, 1, "", 100.0),
            LineaOperacion(e.porNombre("Sal").id, 1, "", 50.0))).ok)
        assertTrue(e.sincronizar().ok)
        e.iguales()
        assertEquals(1, e.cel.listar().size)
        assertEquals(9, e.pc.producto("Sal").getInt("cantidad"))
    }

    @Test fun laPcOlvidaElCelular() {
        val e = Escenario()
        e.emparejar()
        e.pc.orden("olvidar")
        val r = e.cliente.sincronizar(e.dispPc)
        assertFalse(r.ok)
        assertTrue(r.mensaje, r.mensaje.contains("emparej", ignoreCase = true))
    }

    // ---------------------------------------------------------------- la misma base, abierta por los dos
    @Test fun laBaseDelCelularQtLaAbreKotlinYAlReves() {
        val ruta = File(dir.root, "stock.db").path
        // La «versión Qt» (el mismo Stock C++ que corre hoy en el celular) arma una base con de todo
        Pc(ruta, conServidor = false).let { pc ->
            val avena = pc.crear(prod("Avena", 10, "779123", listOf(Precio("500 g", 1900.5), Precio("1 kg", 3500.0))).copy(
                proveedor = "Zucchi", vencimiento = "2027-03-01", notas = "fina", stockMinimo = 2))
            val sal = pc.crear(prod("Sal", 5, precios = listOf(Precio("", 300.0))))
            val marca = pc.orden("columna texto Marca")
            val uMarca = pc.columnas().first { it.getLong("id") == marca }.getString("uuid")
            pc.orden("actualizar " + jsonDe(productoDe(pc.producto("Sal")).copy(extra = mapOf(uMarca to "Celusal", UUID_COLUMNA_GANANCIA to "30"))))
            pc.vender(Triple(avena, 3, 1900.5), Triple(sal, 1, 300.0), datos = JSONObject().put("mp", "Efectivo").put("rec", 10.0).put("recPct", true))
            pc.comprar(Triple(sal, 10, 200.0))
            val v = pc.vender(Triple(avena, 1, 1900.5))
            pc.orden("anular $v")
            pc.orden("eliminar ${pc.crear(prod("Borrado", 1, "B1"))}")
            pc.orden("quitarColumna ${pc.columna("Proveedor").getLong("id")}")
            val antes = pc.resumen()
            pc.salir()
            // Kotlin la abre sin perder nada
            val s = stockEn(ruta)
            assertTrue(s.errorApertura, s.abierta)
            assertEquals(antes, resumen(s))
            val dispositivo = s.dispositivo
            val secuencia = s.secuencia()
            // y sigue: vende, compra, edita y agrega una columna
            assertTrue(s.registrarOperacion(TipoOperacion.Venta, listOf(LineaOperacion(s.listar("avena").single().id, 2, "500 g", 1900.5))).ok)
            assertTrue(s.actualizar(s.listar("sal").single().copy(notas = "gruesa")).ok)
            assertTrue(s.agregarColumna("Llega", TipoColumna.Fecha).ok)
            assertTrue(s.secuencia() > secuencia)
            val despues = resumen(s)
            s.cerrar()
            // La PC (o una versión Qt) la vuelve a abrir igual
            val pc2 = Pc(ruta, conServidor = false)
            assertEquals(despues, pc2.resumen())
            pc2.salir()
            // y el celular sigue siendo el mismo dispositivo para la sincronización
            assertEquals(dispositivo, stockEn(ruta).dispositivo)
        }
    }

    private fun assertJsonIgual(a: Any?, b: Any?) {
        when {
            a is JSONObject && b is JSONObject -> {
                assertEquals(a.toString() + " / " + b.toString(), a.keys().asSequence().toSet(), b.keys().asSequence().toSet())
                for (k in a.keys()) assertJsonIgual(a.get(k), b.get(k))
            }
            a is JSONArray && b is JSONArray -> {
                assertEquals(a.length(), b.length())
                for (i in 0 until a.length()) assertJsonIgual(a.get(i), b.get(i))
            }
            a is Number && b is Number -> assertEquals(a.toDouble(), b.toDouble(), 0.0)
            else -> assertEquals(a, b)
        }
    }
}
