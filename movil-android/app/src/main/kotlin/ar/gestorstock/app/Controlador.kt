// Todo lo que usan las pantallas (lo mismo que movil/controlador.cpp de la versión Qt, con los mismos textos):
// buscar, agregar, editar y eliminar productos, administrar las columnas, registrar ventas y compras,
// historial, reportes, archivos y la sincronización con la PC.
package ar.gestorstock.app

import android.content.Context
import android.net.Uri
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import ar.gestorstock.app.nucleo.*
import com.sebastian.comun.sinc.BaseSinc
import com.sebastian.comun.sinc.ClienteSinc
import com.sebastian.comun.sinc.Par
import com.sebastian.comun.sinc.ResultadoAplicar
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import java.io.File
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter

/** Un renglón de la lista de productos. estado: 0 normal, 1 stock bajo, 2 por vencer, 3 vencido. */
data class FilaProducto(val id: Long, val nombre: String, val precios: String, val cantidad: Int, val detalle: String,
                        val estado: Int, val notas: String, val foto: Long = 0)      // foto: su versión, 0 = no tiene

/** Lo que muestra el editor, todo como texto (como lo escribe la persona). */
data class Formulario(
    val id: Long = 0,
    val codigo: String = "",
    val nombre: String = "",
    val categoria: String = "",
    val proveedor: String = "",
    val cantidad: String = "",
    val stockMinimo: String = "",
    val vencimiento: String = "",
    val medidaBolsa: String = "",
    val notas: String = "",
    val precios: List<Pair<String, String>> = emptyList(),   // presentación, precio
    val extra: Map<String, String> = emptyMap(),             // uuid de la columna propia -> texto
)

/** La foto que se cambió en el editor (null = se quitó). */
class FotoNueva(val jpg: ByteArray?)

/** Una línea de venta o compra como la arma la pantalla (el precio, como texto). */
data class LineaPantalla(val id: Long, val cantidad: Int, val presentacion: String, val precio: String)

class RespuestaOperacion(val ok: Boolean, val error: String = "", val total: String = "")

data class ItemHistorial(val texto: String, val subtotal: String)

data class FilaHistorial(val id: Long, val venta: Boolean, val tipo: String, val fecha: String, val total: String,
                         val resumen: String, val datos: String, val items: List<ItemHistorial>, val anulada: Boolean,
                         val estado: String, val faltaCobrar: Boolean = false)

/** Una venta sin cobrar, y las de un mismo cliente juntas. */
/** «productos»: los primeros items (se pueden cobrar de a uno); los demás son el descuento y el recargo. */
data class FilaPendiente(val id: Long, val fecha: String, val total: String, val productos: Int, val items: List<ItemHistorial>)

data class ClientePendiente(val clave: String, val nombre: String, val debe: String, val ventas: List<FilaPendiente>)

data class Vendido(val nombre: String, val cantidad: Int, val importe: String)

data class DatosReporte(val periodo: String, val ventas: String, val detalleVentas: String, val compras: String,
                        val ganancia: String, val nota: String, val masVendidos: List<Vendido>,
                        val meses: List<Pair<String, String>>)

/** Mensajito abajo de la pantalla, con un botón opcional («Deshacer»). */
class Aviso(val texto: String, val boton: String? = null, val milisegundos: Long = 3500, val alBoton: (() -> Unit)? = null)

/**
 * La sincronización corre en otro hilo y la pantalla en el principal: los dos tocan la base. Cada uso del
 * Stock pasa por el mismo candado (el objeto stock), así un cambio a mano y uno que llega de la PC no se mezclan.
 */
private class BaseConCandado(private val s: Stock) : BaseSinc {
    override val dispositivo get() = synchronized(s) { s.dispositivo }
    override val nombreDispositivo get() = synchronized(s) { s.nombreDispositivo }
    override fun secuencia() = synchronized(s) { s.secuencia() }
    override fun cambiosDesde(desde: Long): JSONArray = synchronized(s) { s.cambiosDesde(desde) }
    override fun filasPorUuid(uuids: List<String>): JSONArray = synchronized(s) { s.filasPorUuid(uuids) }
    override fun aplicarCambios(filas: JSONArray): ResultadoAplicar = synchronized(s) { s.aplicarCambios(filas) }
    override fun par(dispositivo: String): Par? = synchronized(s) { s.par(dispositivo) }
    override fun guardarPar(p: Par) = synchronized(s) { s.guardarPar(p) }
}

val NOMBRES_MESES = listOf("Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio", "Julio", "Agosto", "Septiembre",
    "Octubre", "Noviembre", "Diciembre")

private val FORMATO_DIA = DateTimeFormatter.ofPattern("dd/MM/uuuu")
private val FORMATO_DIA_HORA = DateTimeFormatter.ofPattern("dd/MM/uuuu HH:mm")

/** "AAAA-MM-DD…" -> fecha, o null. */
fun fechaDeIso(iso: String): LocalDate? = fechaIso(iso.take(10))

/** "26/11/2026" (vacío si no es una fecha). */
fun fechaCorta(iso: String): String = fechaDeIso(iso)?.format(FORMATO_DIA) ?: ""

fun fechaHoraCorta(iso: String): String =
    runCatching { LocalDateTime.parse(iso.take(19)).format(FORMATO_DIA_HORA) }.getOrNull() ?: iso

class Controlador(private val contexto: Context, private val stock: Stock) {
    private val alcance = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val cliente = ClienteSinc(BaseConCandado(stock), PERFIL_GESTOR)
    val version: String = BuildConfig.VERSION_NAME

    private inline fun <T> s(bloque: Stock.() -> T): T = synchronized(stock) { stock.bloque() }

    // ---- lo que miran las pantallas
    var busqueda by mutableStateOf(""); private set
    var productos by mutableStateOf<List<FilaProducto>>(emptyList()); private set
    var resumen by mutableStateOf(""); private set
    var columnas by mutableStateOf<List<Columna>>(emptyList()); private set           // las puestas, en orden
    var columnasQuitadas by mutableStateOf<List<Columna>>(emptyList()); private set
    var alertas by mutableStateOf<List<Alerta>>(emptyList()); private set              // poco stock, vencidos y por vencer
    var resumenAlertas by mutableStateOf(""); private set                              // "2 con poco stock · 1 por vencer"
    /** Sube con cada cambio en la base: historial y reportes se vuelven a armar. */
    var revision by mutableIntStateOf(0); private set

    // ---- sincronización
    private var pares by mutableStateOf<List<Par>>(emptyList())
    var sincronizando by mutableStateOf(false); private set
    var estadoSinc by mutableStateOf(""); private set
    var nombreDispositivo by mutableStateOf(""); private set
    val pcEmparejada get() = pares.isNotEmpty()
    val nombrePc get() = pares.firstOrNull()?.nombre ?: ""
    val direccionPc get() = pares.firstOrNull()?.let { "${it.host}:${it.puerto}" } ?: ""
    val ultimaSincTexto: String get() {
        val p = pares.firstOrNull()
        val cuando = p?.ultimaSinc?.let { runCatching { LocalDateTime.parse(it.take(19)) }.getOrNull() }
        return if (cuando == null) "Todavía no se sincronizó" else "Última vez: " + cuando.format(FORMATO_DIA_HORA)
    }
    val puertoPorDefecto = PUERTO_SINC

    /** Mensajitos para abajo de la pantalla. */
    val avisos = MutableSharedFlow<Aviso>(extraBufferCapacity = 16)
    /** Cada vez que termina una sincronización o un emparejamiento: si salió bien. */
    val sincTerminadas = MutableSharedFlow<Boolean>(extraBufferCapacity = 4)

    private var ultimoEliminado: Producto? = null                    // para «Deshacer»
    private var sincEnSilencio = false
    private var ultimoIntentoAuto = 0L
    private var temporizadorSinc: Job? = null

    init {
        nombreDispositivo = s { nombreDispositivo }
        pares = s { pares() }
        refrescar()
        // Copia automática de la base, una por día (quedan las últimas 7, en la carpeta de datos de la app):
        // al rato de abrir y cada hora, por si la app queda abierta varios días
        alcance.launch {
            delay(5000)
            while (true) {
                withContext(Dispatchers.IO) { s { copiaDiaria() } }
                delay(60 * 60 * 1000L)
            }
        }
    }

    fun avisar(texto: String) { avisos.tryEmit(Aviso(texto)) }

    fun precioTexto(precio: Double) = formatearPrecio(precio)

    // ================================================================ lista de productos

    fun fijarBusqueda(b: String) {
        if (b == busqueda) return
        busqueda = b
        refrescar()
    }

    fun refrescar() {
        val cols = s { columnas() }
        val conVence = s { columnaActiva(CLAVE_VENCIMIENTO) }
        val conMinimo = s { columnaActiva(CLAVE_STOCK_MIN) }
        val lista = s { listar(busqueda.simplificado()) }
        val fotos = s { conFoto() }
        var bajos = 0
        var vencidos = 0
        productos = lista.map { p ->
            var estado = 0
            var vence = ""
            if (conVence) {
                when (estadoVencimiento(p.vencimiento)) {
                    EstadoVencimiento.Vencido -> { estado = 3; vencidos++ }
                    EstadoVencimiento.PorVencer -> estado = 2
                    else -> {}
                }
            }
            if (conMinimo && p.stockMinimo > 0 && p.cantidad <= p.stockMinimo) { bajos++; if (estado == 0) estado = 1 }
            // El resto de las columnas que se ven, en una línea: «Categoría: Almacén · Marca: Sol»
            val detalle = mutableListOf<String>()
            for (c in cols) {
                if (!c.visible || c.esencial || c.clave == CLAVE_NOTAS) continue
                val v = when {
                    c.clave == CLAVE_CODIGO -> p.codigo
                    c.clave == CLAVE_CATEGORIA -> p.categoria
                    c.clave == CLAVE_PROVEEDOR -> p.proveedor
                    c.clave == CLAVE_MEDIDA -> p.medidaBolsa
                    c.clave == CLAVE_STOCK_MIN -> if (p.stockMinimo > 0) p.stockMinimo.toString() else ""
                    c.clave == CLAVE_VENCIMIENTO -> textoValorColumna(TipoColumna.Fecha, p.vencimiento).also { vence = it }
                    c.propia -> textoValorColumna(c.tipo, p.extra[c.uuid] ?: "")
                    else -> ""
                }
                if (v.isNotEmpty() && c.clave != CLAVE_VENCIMIENTO) detalle += "${c.nombre}: $v"
            }
            if (vence.isNotEmpty()) detalle += "Vence: $vence"
            FilaProducto(p.id, p.nombre, textoPrecios(p.precios), p.cantidad, detalle.joinToString(" · "), estado, p.notas, fotos[p.id] ?: 0)
        }
        val r = mutableListOf("${lista.size} productos")
        if (conMinimo) r += "$bajos con stock bajo"
        if (conVence) r += "$vencidos vencidos"
        resumen = r.joinToString(" · ")
        columnas = cols
        columnasQuitadas = s { columnasQuitadas() }
        val a = s { alertas() }
        alertas = a
        resumenAlertas = textoAlertas(a)
        revision++
    }

    private fun textoAlertas(a: List<Alerta>): String {
        val poco = a.count { it.tipo == Alerta.Tipo.StockBajo }
        val vencidos = a.count { it.tipo == Alerta.Tipo.Vencido }
        val porVencer = a.count { it.tipo == Alerta.Tipo.PorVencer }
        val partes = mutableListOf<String>()
        if (poco > 0) partes += "$poco con poco stock"
        if (vencidos > 0) partes += if (vencidos == 1) "1 vencido" else "$vencidos vencidos"
        if (porVencer > 0) partes += "$porVencer por vencer"
        return partes.joinToString(" · ")
    }

    /** Avisa al sincronizador y devuelve el error ("" si salió bien). */
    private fun resultado(r: Resultado): String {
        if (!r.ok) return r.error.ifEmpty { "No se pudo guardar." }
        refrescar()
        programarSincronizacion()
        return ""
    }

    // ================================================================ productos

    /** Para el editor; id 0 = uno vacío. null si ya no existe. */
    fun formulario(id: Long): Formulario? {
        val p = if (id != 0L) s { obtener(id) } ?: return null else Producto()
        val extra = LinkedHashMap<String, String>()
        for (c in s { columnas() }) if (c.propia) extra[c.uuid] = textoValorColumna(c.tipo, p.extra[c.uuid] ?: "")
        return Formulario(
            id = p.id, codigo = p.codigo, nombre = p.nombre, categoria = p.categoria, proveedor = p.proveedor,
            cantidad = if (id != 0L) p.cantidad.toString() else "",
            stockMinimo = if (p.stockMinimo != 0) p.stockMinimo.toString() else "",
            vencimiento = textoValorColumna(TipoColumna.Fecha, p.vencimiento), medidaBolsa = p.medidaBolsa, notas = p.notas,
            precios = p.precios.map { it.presentacion to formatearNumero(it.precio) }, extra = extra,
        )
    }

    fun foto(id: Long): ByteArray? = s { foto(id) }

    /** [foto]: la que se cambió en el editor; null si no se tocó. */
    fun guardarProducto(d: Formulario, foto: FotoNueva? = null): String {
        val nombre = d.nombre.trim()
        if (nombre.isEmpty()) return "El producto necesita un nombre."

        fun entero(texto: String, titulo: String): Pair<Int, String> {
            val t = texto.trim()
            if (t.isEmpty()) return 0 to ""
            val n = t.toIntOrNull()
            if (n == null || n < 0) return 0 to "«$titulo» tiene que ser un número entero (escribiste «$t»)."
            return n to ""
        }
        val (cantidad, e1) = entero(d.cantidad, "Cantidad")
        if (e1.isNotEmpty()) return e1
        val (minimo, e2) = entero(d.stockMinimo, "Stock mínimo")
        if (e2.isNotEmpty()) return e2
        val vencimiento = normalizarValorColumna(TipoColumna.Fecha, d.vencimiento)
            ?: return "El vencimiento tiene que ser una fecha, por ejemplo 01/11/2026 (escribiste «${d.vencimiento.trim()}»)."
        val precios = mutableListOf<Precio>()
        for ((presentacion, precio) in d.precios) {
            val pres = presentacion.trim()
            val texto = precio.trim()
            if (pres.isEmpty() && texto.isEmpty()) continue
            val valor = parsearPrecio(texto) ?: return "El precio «$texto» no es un número válido."
            precios += Precio(pres, valor)
        }
        val extra = LinkedHashMap<String, String>()
        for (c in s { columnas() }) {
            if (!c.propia || !d.extra.containsKey(c.uuid)) continue
            val escrito = d.extra[c.uuid] ?: ""
            val guardado = normalizarValorColumna(c.tipo, escrito)
                ?: return "«${c.nombre}» no es válido (${c.tipo.nombre.lowercase()}): «${escrito.trim()}»"
            if (guardado.isNotEmpty()) extra[c.uuid] = guardado
        }
        val p = Producto(
            id = d.id, codigo = d.codigo.trim(), nombre = nombre, categoria = d.categoria.trim(), proveedor = d.proveedor.trim(),
            cantidad = cantidad, stockMinimo = minimo, vencimiento = vencimiento, medidaBolsa = d.medidaBolsa.trim(),
            notas = d.notas.trim(), precios = precios, extra = extra,
        )
        var r: Resultado
        if (p.id == 0L) {
            r = s { crear(p) }                                            // la cantidad es el stock inicial
        } else {
            val antes = s { obtener(p.id) }
            r = s { actualizar(p) }
            if (r.ok && antes != null && antes.cantidad != p.cantidad) r = s { fijarCantidad(p.id, p.cantidad) }   // solo si la cambió la persona
        }
        // El producto ya quedó guardado: si falla la foto se avisa, pero no se lo vuelve a crear
        var aviso = "Producto guardado"
        if (r.ok && foto != null) {
            val deLaFoto = s { fijarFoto(if (p.id == 0L) r.id else p.id, foto.jpg) }
            if (!deLaFoto.ok) aviso = "El producto se guardó, pero la foto no: " + deLaFoto.error
        }
        return resultado(r).also { if (it.isEmpty()) avisar(aviso) }        // un solo aviso: el segundo taparía al primero
    }

    /** Se borra ya (y le llega a la PC); «Deshacer» lo trae de vuelta con sus datos, hasta el próximo. */
    fun eliminarProducto(id: Long): String {
        val antes = s { obtener(id) }
        val error = resultado(s { eliminar(id) })
        if (error.isEmpty() && antes != null) ultimoEliminado = antes
        return error
    }

    fun deshacerEliminar(): String {
        val p = ultimoEliminado ?: return "No hay nada para deshacer."
        ultimoEliminado = null
        return resultado(s { restaurar(p) })
    }

    /** Producto eliminado: el aviso trae «Deshacer» (como en la PC). */
    fun avisarEliminado(nombre: String) {
        avisos.tryEmit(Aviso("Se eliminó «$nombre»", "Deshacer", 7000) {
            val e = deshacerEliminar()
            avisar(if (e.isEmpty()) "Listo, volvió «$nombre»" else e)
        })
    }

    /** 0 si ningún producto tiene ese código. */
    fun idPorCodigo(codigo: String): Long = s { obtenerPorCodigo(codigo) }?.id ?: 0L

    /** Para armar una venta o compra (hasta 40). */
    fun buscarProductos(texto: String): List<Producto> = s { listar(texto.simplificado()) }.take(40)

    // ================================================================ columnas

    private fun tipoDeIndice(i: Int) = when (i) { 1 -> TipoColumna.Numero; 2 -> TipoColumna.Fecha; else -> TipoColumna.Texto }

    fun agregarColumna(nombre: String, tipo: Int) = resultado(s { agregarColumna(nombre, tipoDeIndice(tipo)) })
    fun renombrarColumna(id: Long, nombre: String) = resultado(s { renombrarColumna(id, nombre) })
    fun cambiarTipoColumna(id: Long, tipo: Int) = resultado(s { cambiarTipoColumna(id, tipoDeIndice(tipo)) })
    fun mostrarColumna(id: Long, visible: Boolean) = resultado(s { mostrarColumna(id, visible) })
    fun eliminarColumna(id: Long) = resultado(s { eliminarColumna(id) })
    fun restaurarColumna(id: Long) = resultado(s { restaurarColumna(id) })

    /** -1 sube, +1 baja. */
    fun moverColumna(id: Long, delta: Int): String {
        val cols = s { columnas() }
        val i = cols.indexOfFirst { it.id == id }
        if (i < 0) return "La columna ya no existe."
        return resultado(s { moverColumna(id, i + delta) })
    }

    // ================================================================ ventas y compras

    /**
     * compra: el precio es el costo de cada uno (opcional). Solo en la venta: medio de pago, cliente, descuento y
     * recargo (en pesos, o en % del subtotal si viene el «Porcentaje» o el número trae «%»).
     */
    fun registrarOperacion(venta: Boolean, lineas: List<LineaPantalla>, medioPago: String = "", cliente: String = "",
                           descuento: String = "", descuentoPorcentaje: Boolean = false,
                           recargo: String = "", recargoPorcentaje: Boolean = false,
                           pendiente: Boolean = false): RespuestaOperacion {
        var extra = DatosVenta()
        if (venta) {
            val d = descuento.replace("%", "").trim()
            val valorDescuento = if (d.isEmpty()) 0.0 else parsearPrecio(d)
                ?: return RespuestaOperacion(false, "El descuento «$d» no es un número válido.")
            val rc = recargo.replace("%", "").trim()
            val valorRecargo = if (rc.isEmpty()) 0.0 else parsearPrecio(rc)
                ?: return RespuestaOperacion(false, "El recargo «$rc» no es un número válido.")
            extra = DatosVenta(
                medioPago = medioPago.simplificado(), cliente = cliente.simplificado(),
                descuento = valorDescuento, descuentoEnPorcentaje = descuentoPorcentaje || descuento.contains('%'),
                recargo = valorRecargo, recargoEnPorcentaje = recargoPorcentaje || recargo.contains('%'),
                pendiente = pendiente,
            )
        }
        val ls = mutableListOf<LineaOperacion>()
        for (l in lineas) {
            // Venta: el precio de cada uno. Compra: el costo de cada uno (opcional, para la ganancia en Reportes)
            val t = l.precio.trim()
            val precio = if (t.isEmpty()) 0.0 else parsearPrecio(t)
                ?: return RespuestaOperacion(false, if (venta) "El precio «$t» no es un número válido." else "El costo «$t» no es un número válido.")
            ls += LineaOperacion(l.id, l.cantidad, l.presentacion, precio)
        }
        val r = s { registrarOperacion(if (venta) TipoOperacion.Venta else TipoOperacion.Compra, ls, extra) }
        if (!r.ok) return RespuestaOperacion(false, r.error + " No se modificó el stock de ningún producto.")
        refrescar()
        programarSincronizacion()
        return RespuestaOperacion(true, total = formatearPrecio(r.total))
    }

    // ================================================================ historial

    /** tipo: 0 todas, 1 ventas, 2 compras; fechas "AAAA-MM-DD" (vacías = sin límite). */
    fun historial(tipo: Int, desdeIso: String, hastaIso: String, conAnuladas: Boolean): List<FilaHistorial> {
        var desde = fechaDeIso(desdeIso)
        var hasta = fechaDeIso(hastaIso)
        if (desde != null && hasta != null && desde > hasta) { val x = desde; desde = hasta; hasta = x }
        val f = FiltroOperaciones(
            tipo = when (tipo) { 1 -> TipoOperacion.Venta; 2 -> TipoOperacion.Compra; else -> null },
            desde = desde, hasta = hasta, conAnuladas = conAnuladas,
        )
        return s { operaciones(f) }.map { o ->
            val venta = o.tipo == TipoOperacion.Venta
            val resumen = o.items.joinToString(", ") { "${it.nombre} ×${it.cantidad}" }
            val items = renglones(o)
            val datos = mutableListOf<String>()
            if (o.cliente.isNotEmpty()) datos += "Cliente: ${o.cliente}"
            if (o.medioPago.isNotEmpty()) datos += o.medioPago
            FilaHistorial(
                id = o.id, venta = venta, tipo = if (venta) "Venta" else "Compra", fecha = fechaHoraCorta(o.fecha),
                total = if (venta || o.total > 0) formatearPrecio(o.total) else "",
                resumen = resumen, datos = datos.joinToString(" · "), items = items, anulada = o.estaAnulada,
                estado = when {
                    o.dividida -> "Dividida al cobrar (${fechaCorta(o.anulada)})"
                    o.reemplazada -> "Cobrada con recargo (${fechaCorta(o.anulada)})"
                    o.estaAnulada -> "Anulada el ${fechaCorta(o.anulada)}"
                    o.faltaCobrar -> "Pendiente de cobro"
                    o.cobrada.isNotEmpty() -> "Cobrada el ${fechaCorta(o.cobrada)}"
                    else -> ""
                },
                faltaCobrar = o.faltaCobrar,
            )
        }
    }

    /** El detalle de una venta o compra: cada producto, el descuento y el recargo. */
    private fun renglones(o: Operacion): List<ItemHistorial> {
        val items = o.items.map { i ->
            ItemHistorial(
                (if (i.presentacion.isEmpty()) i.nombre else i.nombre + " — " + i.presentacion) +
                    (if (i.precioUnitario > 0) ": ${i.cantidad} × ${formatearPrecio(i.precioUnitario)}" else ": ×${i.cantidad}"),
                if (i.precioUnitario > 0) formatearPrecio(i.cantidad * i.precioUnitario) else "",
            )
        }.toMutableList()
        if (o.descuento > 0) items += ItemHistorial("Descuento", "− " + formatearPrecio(o.descuento))
        if (o.recargo > 0) items += ItemHistorial("Recargo", "+ " + formatearPrecio(o.recargo))
        return items
    }

    // ================================================================ ventas pendientes de cobro

    /** Por cliente (sin distinguir tildes ni mayúsculas), en orden alfabético. */
    fun pendientes(): List<ClientePendiente> = s { pendientesDeCobro() }
        .groupBy { normalizarBusqueda(it.cliente) }.toSortedMap()
        .map { (clave, ventas) ->
            ClientePendiente(clave, ventas.last().cliente, formatearPrecio(ventas.sumOf { it.total }), ventas.map { o ->
                FilaPendiente(o.id, fechaHoraCorta(o.fecha), formatearPrecio(o.total),
                    o.items.size, renglones(o))
            })
        }

    fun totalPendiente(): String = formatearPrecio(s { pendientesDeCobro() }.sumOf { it.total })
    fun clientes(): List<String> = s { clientes() }

    /** Cuánto se paga por lo elegido, sin el recargo. */
    fun importeDe(cobros: List<CobroVenta>): Double = s { pendientesDeCobro() }.let { ventas ->
        aCentavos(cobros.sumOf { c -> ventas.firstOrNull { it.id == c.id }?.let { parteDeVenta(it, c.renglones).total } ?: 0.0 })
    }

    /** El recargo escrito, en pesos; null si no es un número. Con «%» adentro vale como porcentaje. */
    fun recargoDe(texto: String, porcentaje: Boolean, importe: Double): Double? {
        val t = texto.replace("%", "").trim()
        val valor = if (t.isEmpty()) 0.0 else parsearPrecio(t) ?: return null
        return montoEnPesos(valor, porcentaje || texto.contains('%'), importe)
    }

    /** Anota el pago de lo elegido (todo o nada); el recargo, en pesos. Devuelve el error ("" si salió bien). */
    fun cobrar(cobros: List<CobroVenta>, medioPago: String, recargo: Double) = resultado(s { cobrar(cobros, medioPago, recargo) })

    /** Devuelve el stock y la deja anulada. */
    fun anularOperacion(id: Long) = resultado(s { anularOperacion(id) })

    // ================================================================ cierre de caja

    fun ahora(): String = Stock.fechaAhora()
    fun movimientoCaja(desde: String, hasta: String): MovimientoCaja = s { movimientoCaja(desde, hasta) }
    fun cierresDeCaja(): List<CierreCaja> = s { cierresDeCaja() }
    /** Devuelven el error ("" si salió bien). */
    fun cerrarCaja(cierre: CierreCaja) = resultado(s { cerrarCaja(cierre) })
    fun borrarCierre(id: Long) = resultado(s { borrarCierre(id) })

    // ================================================================ cambiar precios

    private val prefsPrecios = contexto.getSharedPreferences("precios", Context.MODE_PRIVATE)
    /** A cuánto se redondea (0 = sin redondear): queda el último elegido. */
    var redondeoPrecios: Int
        get() = prefsPrecios.getInt("redondeo", 100).let { if (it in REDONDEOS) it else 100 }
        set(v) { prefsPrecios.edit().putInt("redondeo", v).apply() }

    fun preciosActuales(): List<CambioPrecio> = s { preciosActuales() }
    /** Devuelve el error ("" si salió bien). */
    fun cambiarPrecios(cambios: List<CambioPrecio>, detalle: String) = resultado(s { cambiarPrecios(cambios, detalle) })
    fun ultimoCambioPrecios(): CambioAnterior = s { ultimoCambioPrecios() }
    fun deshacerCambioPrecios(): PreciosDeshechos = s { deshacerCambioPrecios() }.also { resultado(Resultado(it.ok, it.error)) }

    // ================================================================ rescatar lo que vence

    fun porVencer(dias: Int): List<ProductoPorVencer> = s { porVencer(dias) }
    fun gananciaHabitual(): Double = s { gananciaHabitual() }
    fun fijarGananciaHabitual(porcentaje: Double) { s { fijarGananciaHabitual(porcentaje) } }

    // ================================================================ qué comprar

    private val prefsCompras = contexto.getSharedPreferences("compras", Context.MODE_PRIVATE)
    /** Para cuántas semanas se pide: queda la última elegida. */
    var semanasPedido: Int
        get() = prefsCompras.getInt("semanas", 2).let { if (it in listOf(1, 2, 4, 8)) it else 2 }
        set(v) { prefsCompras.edit().putInt("semanas", v).apply() }

    fun queComprar(semanas: Int): List<ProductoAPedir> = s { queComprar(semanas) }

    // ================================================================ reportes

    /** periodo: 0 hoy, 1 últimos 7 días, 2 este mes, 3 mes anterior, 4 este año -> desde, hasta. */
    fun rangoPeriodo(periodo: Int, hoy: LocalDate = LocalDate.now()): Pair<LocalDate, LocalDate> = when (periodo) {
        1 -> hoy.minusDays(6) to hoy
        2 -> hoy.withDayOfMonth(1) to hoy
        3 -> { val d = hoy.withDayOfMonth(1).minusMonths(1); d to d.plusMonths(1).minusDays(1) }
        4 -> hoy.withDayOfYear(1) to hoy
        else -> hoy to hoy
    }

    fun reporte(desdeIso: String, hastaIso: String): DatosReporte {
        var desde = fechaDeIso(desdeIso) ?: LocalDate.now()
        var hasta = fechaDeIso(hastaIso) ?: desde
        if (desde > hasta) { val x = desde; desde = hasta; hasta = x }
        val r = s { reporte(desde, hasta) }
        val meses = r.ventasPorMes.map { (mes, importe) ->
            val d = fechaIso("$mes-01")
            (if (d != null) NOMBRES_MESES[d.monthValue - 1] + " " + d.year else mes) to formatearPrecio(importe)
        }
        val nota = if (r.unidadesSinCosto > 0)
            "${r.unidadesSinCosto} unidad(es) vendida(s) sin costo no entran en la ganancia: cargá la «Ganancia %» del producto o el costo al registrar las compras."
        else ""
        return DatosReporte(
            periodo = if (desde == hasta) desde.format(FORMATO_DIA) else desde.format(FORMATO_DIA) + " al " + hasta.format(FORMATO_DIA),
            ventas = formatearPrecio(r.ventas),
            detalleVentas = "${r.cantidadVentas} venta(s), ${r.unidadesVendidas} unidades",
            compras = formatearPrecio(r.compras),
            ganancia = if (r.ventasConCosto > 0) formatearPrecio(r.ganancia) else "—",
            nota = nota,
            masVendidos = r.masVendidos.map { Vendido(it.nombre, it.cantidad, formatearPrecio(it.importe)) },
            meses = meses,
        )
    }

    // ================================================================ archivos (Android: content://… del selector)

    fun nombreExportacion() = "stock-${LocalDate.now()}.csv"
    fun nombreBackup() = "stock-${LocalDate.now()}.db"

    private fun escribir(uri: Uri, datos: ByteArray): String = try {
        val salida = contexto.contentResolver.openOutputStream(uri, "wt") ?: throw Exception("no se pudo abrir el archivo")
        salida.use { it.write(datos) }
        ""
    } catch (e: Exception) { e.message ?: e.toString() }

    /** La lista en CSV (para Excel), el mismo que en la PC. Devuelve el error ("" si salió bien). */
    fun exportar(uri: Uri): String {
        val propias = s { columnas() }.filter { it.propia }
        val lista = s { listar() }
        val error = escribir(uri, csvDeProductos(lista, propias))
        if (error.isEmpty()) avisar("Exportado: ${lista.size} productos")
        return error
    }

    /** Copia de la base. Devuelve el error ("" si salió bien). */
    fun backup(uri: Uri): String {
        val temporal = File(contexto.cacheDir, "copia-temporal.db")
        val r = s { backup(temporal.path) }
        if (!r.ok) return r.error
        val error = try { escribir(uri, temporal.readBytes()) } catch (e: Exception) { e.message ?: e.toString() }
        temporal.delete()
        if (error.isEmpty()) avisar("Copia de seguridad guardada")
        return error
    }

    // ================================================================ sincronización

    private fun alTerminar(r: ClienteSinc.Resultado) {
        sincronizando = false
        estadoSinc = r.mensaje
        // Siempre con una sola PC: si se emparejó con otra, la anterior se olvida
        val lista = s { pares() }
        if (r.ok && lista.size > 1) {
            val masNuevo = lista.maxBy { it.ultimaSinc }
            for (p in lista) if (p.dispositivo != masNuevo.dispositivo) s { eliminarPar(p.dispositivo) }
        }
        pares = s { pares() }
        if (r.ok && r.recibidas > 0) refrescar()
        // En silencio solo se avisa si trajo algo; si falla en silencio (fuera de casa) no se molesta
        if (!sincEnSilencio || (r.ok && r.recibidas > 0)) avisar(r.mensaje)
        sincEnSilencio = false
        sincTerminadas.tryEmit(r.ok)
    }

    private fun alEstado(t: String) { alcance.launch { if (sincronizando) estadoSinc = t } }

    fun emparejar(host: String, puerto: Int, codigo: String) {
        if (sincronizando) return
        sincronizando = true
        sincEnSilencio = false
        estadoSinc = "Emparejando…"
        alcance.launch {
            val r = withContext(Dispatchers.IO) { cliente.emparejar(host, if (puerto > 0) puerto else PUERTO_SINC, codigo, ::alEstado) }
            alTerminar(r)
        }
    }

    fun sincronizar() {
        if (sincronizando) return
        val p = pares.firstOrNull()
        if (p == null) {
            avisar("Primero emparejá el celular con la PC (menú → Sincronizar con la PC)")
            return
        }
        temporizadorSinc?.cancel()
        sincronizando = true
        estadoSinc = "Conectando…"
        alcance.launch {
            val r = withContext(Dispatchers.IO) { cliente.sincronizar(p.dispositivo, ::alEstado) }
            alTerminar(r)
        }
    }

    /** Al volver a la app: en silencio, si hay PC emparejada, no más de una vez por minuto. */
    fun sincronizarSiCorresponde() {
        if (sincronizando || !pcEmparejada) return
        val ahora = System.currentTimeMillis()
        if (ultimoIntentoAuto != 0L && ahora - ultimoIntentoAuto < 60_000) return
        ultimoIntentoAuto = ahora
        sincEnSilencio = true
        sincronizar()
    }

    /** Un rato después de cada cambio, si hay PC emparejada. */
    private fun programarSincronizacion() {
        if (!pcEmparejada) return
        temporizadorSinc?.cancel()
        temporizadorSinc = alcance.launch {
            delay(4000)
            while (sincronizando) delay(4000)
            if (!pcEmparejada) return@launch
            sincEnSilencio = true
            sincronizar()
        }
    }

    /** Busca PCs en el Wi-Fi: [alEncontrar] con cada una, [alTerminar] al final. */
    fun buscarPcs(alEncontrar: (ClienteSinc.Encontrado) -> Unit, alTerminar: () -> Unit) {
        alcance.launch {
            withContext(Dispatchers.IO) { cliente.buscar(2500) { e -> alcance.launch { alEncontrar(e) } } }
            alTerminar()
        }
    }

    fun olvidarPc() {
        for (p in s { pares() }) s { eliminarPar(p.dispositivo) }
        pares = s { pares() }
        estadoSinc = ""
    }

    fun fijarNombreDispositivo(n: String) {
        if (n.isBlank()) return
        s { setNombreDispositivo(n) }
        nombreDispositivo = s { nombreDispositivo }
    }
}
