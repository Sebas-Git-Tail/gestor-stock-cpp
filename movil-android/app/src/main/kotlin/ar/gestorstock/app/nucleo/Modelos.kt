// Los datos del gestor (lo mismo que nucleo/modelos.h de la PC).
package ar.gestorstock.app.nucleo

import java.time.LocalDate

data class Precio(val presentacion: String = "", val precio: Double = 0.0)

/** Qué clase de dato guarda una columna. Las propias: Texto, Numero o Fecha; Entero y Precios son del programa. */
enum class TipoColumna(val texto: String, val nombre: String) {
    Texto("texto", "Texto"), Numero("numero", "Número"), Fecha("fecha", "Fecha"),
    Entero("entero", "Número entero"), Precios("precios", "Precios");

    companion object {
        /** Como se guarda en la base y viaja al sincronizar; lo desconocido es Texto. */
        fun deTexto(s: String) = entries.firstOrNull { it.texto == s } ?: Texto
    }
}

// Claves de las columnas que trae el programa
const val CLAVE_CODIGO = "codigo"
const val CLAVE_NOMBRE = "nombre"
const val CLAVE_PRECIOS = "precios"
const val CLAVE_CATEGORIA = "categoria"
const val CLAVE_PROVEEDOR = "proveedor"
const val CLAVE_CANTIDAD = "cantidad"
const val CLAVE_MEDIDA = "medida_bolsa"
const val CLAVE_VENCIMIENTO = "vencimiento"
const val CLAVE_STOCK_MIN = "stock_minimo"
const val CLAVE_NOTAS = "notas"

/** «Ganancia %»: columna propia (Número) con este uuid fijo, el mismo en todos los dispositivos. */
const val UUID_COLUMNA_GANANCIA = "col-ganancia"

data class Columna(
    val id: Long = 0,
    val uuid: String = "",
    val clave: String = "",            // las del programa: "nombre", "codigo"...; vacío = propia
    val nombre: String = "",
    val tipo: TipoColumna = TipoColumna.Texto,
    val orden: Int = 0,
    val visible: Boolean = true,
) {
    val propia get() = clave.isEmpty()
    /** Sin estas tres no se puede vender, comprar ni buscar: no se pueden eliminar. */
    val esencial get() = clave == CLAVE_NOMBRE || clave == CLAVE_CANTIDAD || clave == CLAVE_PRECIOS
}

data class Producto(
    val id: Long = 0,
    val uuid: String = "",
    val codigo: String = "",
    val nombre: String = "",
    val categoria: String = "",
    val cantidad: Int = 0,
    val stockMinimo: Int = 0,
    val proveedor: String = "",
    val vencimiento: String = "",      // "AAAA-MM-DD" o vacío
    val medidaBolsa: String = "",
    val notas: String = "",
    val precios: List<Precio> = emptyList(),
    val extra: Map<String, String> = emptyMap(),   // uuid de la columna propia -> valor como se guarda
)

enum class TipoOperacion { Venta, Compra }

data class LineaOperacion(val productoId: Long, val cantidad: Int, val presentacion: String = "", val precioUnitario: Double = 0.0)

data class ItemOperacion(val productoId: Long, val nombre: String, val presentacion: String, val cantidad: Int,
                         val precioUnitario: Double, val productoUuid: String)

/** Lo opcional de una venta: medio de pago, cliente, descuento y recargo (en pesos o en % del subtotal). */
data class DatosVenta(
    val medioPago: String = "",
    val cliente: String = "",
    val descuento: Double = 0.0,
    val descuentoEnPorcentaje: Boolean = false,
    val recargo: Double = 0.0,
    val recargoEnPorcentaje: Boolean = false,
    val pendiente: Boolean = false,          // 2.14.0: se lleva los productos y paga después (hace falta el cliente)
)

/** Un descuento o recargo en pesos (a centavos). En porcentaje, sobre el subtotal. */
fun montoEnPesos(valor: Double, enPorcentaje: Boolean, subtotal: Double) =
    redondearComoC((if (enPorcentaje) subtotal * valor / 100.0 else valor) * 100.0) / 100.0

val MEDIOS_DE_PAGO = listOf("Efectivo", "Transferencia", "Débito", "Crédito", "Mercado Pago")

data class Operacion(
    val id: Long,
    val uuid: String,
    val tipo: TipoOperacion,
    val fecha: String,
    val total: Double,
    val anulada: String,
    val medioPago: String,
    val cliente: String,
    val descuento: Double,
    val recargo: Double,
    val items: List<ItemOperacion>,
    // 2.14.0: venta que se cobra después. Hasta cobrarla no suma en los reportes; después suma el día del cobro
    val pendiente: Boolean = false,
    val cobrada: String = "",
    // 2.15.0: anulada porque al cobrarla se reemplazó por otras (ver Stock.cobrar): «dividida» si quedó una parte sin
    // cobrar; si no, se cobró entera pero con recargo
    val reemplazada: Boolean = false,
    val dividida: Boolean = false,
) {
    val estaAnulada get() = anulada.isNotEmpty()
    val faltaCobrar get() = pendiente && cobrada.isEmpty() && !estaAnulada
}

/** Qué se cobra de una venta pendiente: los renglones elegidos (posición en Operacion.items; vacío = todos). */
data class CobroVenta(val id: Long, val renglones: Set<Int> = emptySet())

data class ParteVenta(val total: Double, val descuento: Double, val recargo: Double)

/** Lo que corresponde a unos renglones de una venta: el descuento y el recargo que tenía se reparten en proporción. */
fun parteDeVenta(o: Operacion, renglones: Set<Int>): ParteVenta {
    if (renglones.isEmpty() || renglones.size >= o.items.size) return ParteVenta(o.total, o.descuento, o.recargo)
    var subtotal = 0.0
    var elegido = 0.0
    o.items.forEachIndexed { i, it ->
        val importe = it.cantidad * it.precioUnitario
        subtotal += importe
        if (i in renglones) elegido += importe
    }
    val descuento = if (subtotal > 0) aCentavos(o.descuento * elegido / subtotal) else 0.0
    val recargo = if (subtotal > 0) aCentavos(o.recargo * elegido / subtotal) else 0.0
    return ParteVenta(aCentavos(elegido - descuento + recargo), descuento, recargo)
}

data class FiltroOperaciones(
    val tipo: TipoOperacion? = null,
    val desde: LocalDate? = null,
    val hasta: LocalDate? = null,
    val conAnuladas: Boolean = true,
    val limite: Int = 500,
    val soloSinCobrar: Boolean = false,      // las ventas pendientes de cobro
)

data class ProductoVendido(val nombre: String, val cantidad: Int, val importe: Double)

data class Reporte(
    val desde: LocalDate,
    val hasta: LocalDate,
    var ventas: Double = 0.0,
    var compras: Double = 0.0,
    var cantidadVentas: Int = 0,
    var unidadesVendidas: Int = 0,
    var ventasConCosto: Double = 0.0,
    var costoDeLoVendido: Double = 0.0,
    var ganancia: Double = 0.0,
    var unidadesSinCosto: Int = 0,
    val ventasPorDia: MutableList<Pair<LocalDate, Double>> = mutableListOf(),
    val ventasPorMes: MutableList<Pair<String, Double>> = mutableListOf(),
    var masVendidos: List<ProductoVendido> = emptyList(),
)

/**
 * Un producto vencido o por vencer, con la oferta que conviene hacer (ver Stock.porVencer; los campos están explicados en
 * modelos.h de la PC). [dias] negativo = ya venció; [precio], [costo] y [oferta] en 0 = no hay.
 */
data class ProductoPorVencer(val productoId: Long, val nombre: String, val presentacion: String, val vence: String, val dias: Int,
                             val quedan: Int, val sobran: Int, val precio: Double, val costo: Double, val costoEstimado: Boolean, val oferta: Double) {
    val enJuego get() = aCentavos(sobran * precio)
}

/** Un precio de un producto, para cambiar varios a la vez (ver Stock.preciosActuales). [orden]: cuál de los del producto. */
data class CambioPrecio(val productoId: Long, val orden: Int, val producto: String, val presentacion: String, val proveedor: String,
                        val otroProveedor: String, val categoria: String, val antes: Double, val despues: Double = antes)

/** El último cambio de precios hecho en este equipo, que se puede deshacer. [fecha] vacía = no hay ninguno. */
data class CambioAnterior(val fecha: String = "", val detalle: String = "", val precios: Int = 0)

/** [distintos]: se cambiaron o se borraron después; quedan como están. */
data class PreciosDeshechos(val ok: Boolean = false, val error: String = "", val vueltos: Int = 0, val distintos: Int = 0)

/** Lo cobrado en efectivo en un período (ver Stock.movimientoCaja; los campos están explicados en modelos.h de la PC). */
data class MovimientoCaja(val ventas: Int = 0, val cobrado: Double = 0.0, val devoluciones: Int = 0, val devuelto: Double = 0.0,
                          val ventasSinMedio: Int = 0, val sinMedio: Double = 0.0) {
    val efectivo get() = aCentavos(cobrado - devuelto) + 0.0
}

/**
 * Un cierre de caja: cuenta lo cobrado después de [desde] y hasta [fecha]. No cambia más; se puede borrar.
 * [efectivoAhora]: la misma cuenta hecha ahora; cambia si después llegaron ventas del otro equipo.
 */
data class CierreCaja(val id: Long = 0, val uuid: String = "", val desde: String = "", val fecha: String = "", val inicial: Double = 0.0,
                      val efectivo: Double = 0.0, val salidas: Double = 0.0, val contado: Double = 0.0, val queda: Double = 0.0,
                      val nota: String = "", val efectivoAhora: Double = 0.0) {
    val esperado get() = aCentavos(inicial + efectivo - salidas) + 0.0
    val diferencia get() = aCentavos(contado - esperado) + 0.0          // + sobra, − falta
}

/**
 * Un producto que conviene pedir (ver Stock.queComprar). [dias]: en cuántos se vendieron, contando solo los que tuvo stock.
 * [otroProveedor]: «SOL/LUNA» va con SOL y acá queda LUNA.
 */
data class ProductoAPedir(val productoId: Long, val nombre: String, val proveedor: String, val vendidas: Int, val dias: Int,
                          val quedan: Int, val minimo: Int, val pedir: Int, val otroProveedor: String = "")

data class Alerta(val tipo: Tipo, val productoId: Long, val nombre: String, val detalle: String) {
    enum class Tipo { StockBajo, Vencido, PorVencer }
}

class Resultado(val ok: Boolean, val error: String = "", val id: Long = 0)

class ResultadoOperacion(val ok: Boolean, val error: String = "", val id: Long = 0, val total: Double = 0.0)
