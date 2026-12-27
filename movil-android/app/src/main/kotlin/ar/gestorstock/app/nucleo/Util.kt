// Precios, números, fechas, búsqueda y CSV: lo mismo que nucleo/util.cpp de la PC (las pruebas lo comparan).
package ar.gestorstock.app.nucleo

import java.math.BigDecimal
import java.math.MathContext
import java.text.Normalizer
import java.time.LocalDate
import java.time.format.DateTimeFormatter
import java.time.format.DateTimeParseException
import java.time.temporal.ChronoUnit
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.round

const val DIAS_AVISO_VENCIMIENTO = 30

enum class EstadoVencimiento { Ninguno, Ok, PorVencer, Vencido }

/** QString::simplified: sin espacios a los costados y los de adentro, de a uno. */
fun String.simplificado() = trim().replace(Regex("""\s+"""), " ")

/** std::round de C++: los empates se alejan del cero (kotlin.math.round los lleva al par: 12,5 -> 12). */
fun redondearComoC(x: Double): Double {
    if (x.isNaN() || x.isInfinite()) return x
    val a = kotlin.math.abs(x)
    val piso = floor(a)
    val r = if (a - piso >= 0.5) piso + 1.0 else piso
    return if (x < 0) -r else r
}

fun aCentavos(x: Double) = redondearComoC(x * 100.0) / 100.0

// ------------------------------------------------------------------ números

/** '1.500,50' | '1500,5' | '1.500' | '1500.5' (con o sin "$" y espacios). El signo solo si se pide. */
private fun parsearDecimal(texto: String, permitirNegativo: Boolean): Double? {
    var t = texto.replace("$", "").replace(" ", "").replace(" ", "").trim()
    if (t.isEmpty()) return null
    var signo = ""
    if (t.startsWith("-") || t.startsWith("+")) { signo = t.substring(0, 1); t = t.substring(1) }
    if (',' in t && '.' in t) t = t.replace(".", "").replace(',', '.')
    else if (',' in t) t = t.replace(',', '.')
    else if (Regex("""^[0-9]{1,3}(\.[0-9]{3})+$""").matches(t)) t = t.replace(".", "")
    if (!Regex("""^([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?$""").matches(t)) return null
    val v = (signo + t).toDoubleOrNull() ?: return null
    if (!v.isFinite() || (v < 0 && !permitirNegativo)) return null
    return v
}

fun parsearPrecio(texto: String): Double? = parsearDecimal(texto, false)
fun parsearNumero(texto: String): Double? = parsearDecimal(texto, true)

/** Separa los miles con punto y los decimales con coma: "1234567.5" -> "1.234.567,5". */
private fun agruparMiles(numeroPlano: String): String {
    var entera = numeroPlano
    var decimales = ""
    val punto = numeroPlano.indexOf('.')
    if (punto >= 0) { entera = numeroPlano.substring(0, punto); decimales = numeroPlano.substring(punto + 1) }
    val negativo = entera.startsWith("-")
    if (negativo) entera = entera.substring(1)
    val agrupada = StringBuilder()
    for (i in entera.indices) {
        if (i > 0 && (entera.length - i) % 3 == 0) agrupada.append('.')
        agrupada.append(entera[i])
    }
    return (if (negativo) "-" else "") + agrupada + (if (decimales.isEmpty()) "" else ",$decimales")
}

/** QString::number(v, 'f', decimales): redondeo correcto del valor binario exacto (no del texto corto de Java). */
private fun fijo(v: Double, decimales: Int): String =
    BigDecimal(v).setScale(decimales, java.math.RoundingMode.HALF_UP).toPlainString()
        .let { if (v < 0 && !it.startsWith("-")) "-$it" else it }

/** 4000 -> "$ 4.000" | 1500.5 -> "$ 1.500,50" */
fun formatearPrecio(valor: Double): String {
    val entero = floor(valor) == valor
    return "$ " + agruparMiles(fijo(valor, if (entero) 0 else 2))
}

/** 12 -> "12" | 1234.5 -> "1.234,5" */
fun formatearNumero(valor: Double): String {
    var s = fijo(valor, 6)
    if ('.' in s) { s = s.trimEnd('0'); if (s.endsWith(".")) s = s.dropLast(1) }
    if (s == "-0") s = "0"
    return agruparMiles(s)
}

/** QString::number(v, 'g', 15): 15 cifras significativas, sin ceros de más (1234.5, 0.1, 1e+20). */
fun numeroG15(v: Double) = numeroG(v, 15)

/** QString::number(v, 'g', cifras), como printf("%g"). */
fun numeroG(v: Double, cifras: Int): String {
    if (v == 0.0) return "0"
    if (!v.isFinite()) return v.toString()
    val bd = BigDecimal(v).round(MathContext(cifras)).stripTrailingZeros()
    val exponente = bd.precision() - bd.scale() - 1
    if (exponente < -4 || exponente >= cifras) {
        val mantisa = bd.movePointLeft(exponente).stripTrailingZeros().toPlainString()
        val e = abs(exponente)
        return mantisa + "e" + (if (exponente < 0) "-" else "+") + (if (e < 10) "0$e" else "$e")
    }
    return bd.toPlainString()
}

private val FORMATOS_FECHA = listOf("yyyy-MM-dd", "dd/MM/yyyy", "d/M/yyyy", "dd-MM-yyyy", "d-M-yyyy", "dd/MM/yy", "d/M/yy")

/** Fechas como las escribe una persona (o las guarda la base); null si no se entiende. */
fun fechaDesdeTexto(texto: String): LocalDate? {
    val t = texto.trim()
    for (formato in FORMATOS_FECHA) {
        val f = try {
            val fmt = DateTimeFormatter.ofPattern(formato.replace("yyyy", "uuuu").replace("yy", "uu"))
                .withResolverStyle(java.time.format.ResolverStyle.STRICT)
            LocalDate.parse(t, fmt)
        } catch (_: DateTimeParseException) { null } ?: continue
        // Qt toma "26" como 1926 y después se le suman 100 años; java toma 2026 (base 2000): es lo mismo
        if (f.year < 1000) continue
        return f
    }
    return null
}

/** De lo que escribió la persona a como se guarda ("1234.5", "AAAA-MM-DD"); null si no se entiende. "" = sin valor. */
fun normalizarValorColumna(tipo: TipoColumna, texto: String): String? {
    val t = texto.trim()
    if (t.isEmpty()) return ""
    return when (tipo) {
        TipoColumna.Numero -> parsearNumero(t)?.let { numeroG15(it) }
        TipoColumna.Entero -> parsearNumero(t)?.takeIf { floor(it) == it }?.toLong()?.toString()
        TipoColumna.Fecha -> fechaDesdeTexto(t)?.toString()
        TipoColumna.Texto, TipoColumna.Precios -> t
    }
}

/** Cómo se muestra lo guardado ("1.234,5", "01/11/2026"); si no encaja con el tipo, tal cual. */
fun textoValorColumna(tipo: TipoColumna, guardado: String): String {
    if (guardado.isEmpty()) return ""
    return when (tipo) {
        TipoColumna.Numero, TipoColumna.Entero -> guardado.toDoubleOrNull()?.let { formatearNumero(it) } ?: guardado
        TipoColumna.Fecha -> fechaIso(guardado)?.format(DateTimeFormatter.ofPattern("dd/MM/yyyy")) ?: guardado
        else -> guardado
    }
}

fun fechaIso(s: String): LocalDate? = try { LocalDate.parse(s) } catch (_: DateTimeParseException) { null }

fun textoPrecios(precios: List<Precio>) = precios.joinToString(" · ") {
    if (it.presentacion.isEmpty()) formatearPrecio(it.precio) else "${it.presentacion}: ${formatearPrecio(it.precio)}"
}

// ------------------------------------------------------------------ vencimientos

fun diasParaVencer(vencimiento: String, hoy: LocalDate = LocalDate.now()): Int? {
    if (vencimiento.isEmpty()) return null
    val f = fechaIso(vencimiento) ?: return null
    return ChronoUnit.DAYS.between(hoy, f).toInt()
}

fun estadoVencimiento(vencimiento: String, hoy: LocalDate = LocalDate.now()): EstadoVencimiento {
    val dias = diasParaVencer(vencimiento, hoy) ?: return EstadoVencimiento.Ninguno
    return when {
        dias < 0 -> EstadoVencimiento.Vencido
        dias <= DIAS_AVISO_VENCIMIENTO -> EstadoVencimiento.PorVencer
        else -> EstadoVencimiento.Ok
    }
}

// ------------------------------------------------------------------ búsqueda

/** Sin mayúsculas ni tildes: "AZÚCAR" -> "azucar". */
fun normalizarBusqueda(texto: String): String =
    Normalizer.normalize(texto, Normalizer.Form.NFD).filter { Character.getType(it) != Character.NON_SPACING_MARK.toInt() }
        .lowercase(java.util.Locale.ROOT)

class FiltroPrecio(
    var minimo: Double = 0.0, var maximo: Double = 0.0,
    var minimoInclusivo: Boolean = true, var maximoInclusivo: Boolean = true,
    var soloPrecio: Boolean = false,
) {
    fun coincide(precio: Double): Boolean {
        val okMin = if (minimoInclusivo) precio >= minimo else precio > minimo
        val okMax = if (maximoInclusivo) precio <= maximo else precio < maximo
        return okMin && okMax
    }
}

/** '4000' | '2000-5000' | '<3000' | '>=2000' -> filtro; si no es una expresión de precio, null. */
fun interpretarFiltroPrecio(token: String): FiltroPrecio? {
    val inf = Double.POSITIVE_INFINITY
    Regex("""^(<=|>=|<|>)(.+)$""").matchEntire(token)?.let { c ->
        val a = parsearPrecio(c.groupValues[2]) ?: return null
        val f = FiltroPrecio(minimo = -inf, maximo = inf, soloPrecio = true)
        when (c.groupValues[1]) {
            "<" -> { f.maximo = a; f.maximoInclusivo = false }
            "<=" -> f.maximo = a
            ">" -> { f.minimo = a; f.minimoInclusivo = false }
            ">=" -> f.minimo = a
        }
        return f
    }
    Regex("""^([^-]+)-([^-]+)$""").matchEntire(token)?.let { r ->
        val a = parsearPrecio(r.groupValues[1])
        val b = parsearPrecio(r.groupValues[2])
        if (a != null && b != null) return FiltroPrecio(minimo = minOf(a, b), maximo = maxOf(a, b), soloPrecio = true)
    }
    parsearPrecio(token)?.let { a -> return FiltroPrecio(minimo = a - 0.005, maximo = a + 0.005) }
    return null
}

/** Cada palabra tiene que coincidir con el nombre, código, categoría, proveedor, columnas propias o algún precio. */
fun productoCoincide(p: Producto, consulta: String): Boolean {
    var q = consulta.replace(Regex("""([0-9])\s*-\s*([0-9])"""), "$1-$2").replace(Regex("""(<=|>=|<|>)\s+"""), "$1").replace("$ ", "$")
    val palabras = q.split(Regex("""\s+""")).filter { it.isNotEmpty() && it != "$" }
    if (palabras.isEmpty()) return true
    val textoPropias = normalizarBusqueda(p.extra.values.joinToString("") { " $it" })
    val texto = normalizarBusqueda("${p.nombre} ${p.codigo} ${p.categoria} ${p.proveedor}") + textoPropias
    for (palabra in palabras) {
        val filtro = interpretarFiltroPrecio(palabra)
        var coincide = false
        if (filtro == null || !filtro.soloPrecio) {
            coincide = texto.contains(normalizarBusqueda(palabra))
            if (!coincide) parsearPrecio(palabra)?.let { coincide = textoPropias.contains(numeroG15(it)) }
        }
        if (!coincide && filtro != null) coincide = p.precios.any { filtro.coincide(it.precio) }
        if (!coincide) return false
    }
    return true
}

fun filtrarProductos(todos: List<Producto>, consulta: String) =
    if (consulta.isBlank()) todos else todos.filter { productoCoincide(it, consulta) }

// ------------------------------------------------------------------ qué comprar

/** "3 por semana", "1 cada 4 semanas" o "sin ventas" (como textoRitmo de la PC). */
fun textoRitmo(vendidas: Int, dias: Int): String {
    if (vendidas <= 0 || dias <= 0) return "sin ventas"
    val porSemana = vendidas * 7L                          // sobre «dias»; se redondea al más cercano
    if (porSemana >= dias) return "${(2 * porSemana + dias) / (2 * dias)} por semana"
    val semanas = (2 * dias + porSemana) / (2 * porSemana)
    return if (semanas <= 1) "1 por semana" else "1 cada $semanas semanas"
}

/** El pedido para mandar por WhatsApp; los que tienen 0 no van. Vacío si no queda ninguno. */
fun textoPedido(productos: List<Pair<String, Int>>): String {
    val renglones = productos.filter { it.second > 0 }.map { (nombre, cantidad) -> "• $cantidad × ${nombre.simplificado()}" }
    return if (renglones.isEmpty()) "" else "Hola, te paso el pedido:\n" + renglones.joinToString("\n")
}

// ------------------------------------------------------------------ rescatar lo que vence

/**
 * A cuánto ofrecerlo para que se venda antes de vencer: cuanto menos falta, más cerca del costo (la última semana, al costo).
 * Va redondeado y siempre queda por debajo del precio y nunca por debajo del costo; 0 si no hay forma.
 */
fun ofertaSugerida(precio: Double, costo: Double, dias: Int): Double {
    if (!(costo > 0) || !(precio > costo) || dias < 0) return 0.0
    val parte = if (dias <= 7) 1.0 else if (dias <= 15) 2.0 / 3.0 else if (dias <= 30) 0.5 else 1.0 / 3.0     // de la ganancia
    val justo = aCentavos(precio - (precio - costo) * parte)
    for (paso in listOf(100.0, 50.0, 10.0)) {
        var oferta = ceil(justo / paso) * paso                // para arriba: así no baja del costo
        if (oferta >= precio) oferta = (ceil(precio / paso) - 1) * paso
        if (oferta >= costo) return oferta
    }
    return 0.0
}

/** "Venció el 20/12", "Hoy", "Mañana" o "En 9 días (05/01)". */
fun textoVence(p: ProductoPorVencer): String {
    val fecha = p.vence.drop(8).take(2) + "/" + p.vence.drop(5).take(2)
    return if (p.dias < 0) "Venció el $fecha" else if (p.dias == 0) "Hoy" else if (p.dias == 1) "Mañana" else "En ${p.dias} días ($fecha)"
}

/** "$ 1.250,50", "$ 1.539 aprox." (para arriba) o vacío. */
fun textoCosto(p: ProductoPorVencer): String =
    if (!(p.costo > 0)) "" else if (p.costoEstimado) formatearPrecio(ceil(p.costo)) + " aprox." else formatearPrecio(p.costo)

/** "$ 1.600 (20 % menos)" o por qué no hay oferta. */
fun textoOferta(p: ProductoPorVencer): String = when {
    p.dias < 0 -> "Ya venció"
    p.sobran == 0 -> "Se vende a tiempo"
    p.oferta > 0 -> "${formatearPrecio(p.oferta)} (${maxOf(1, redondearComoC((p.precio - p.oferta) / p.precio * 100.0).toInt())} % menos)"
    !(p.precio > 0) -> "No tiene precio"
    !(p.costo > 0) -> "Falta saber el costo"
    else -> "No se puede bajar sin perder"
}

/** Cuánta plata está en juego y cuánta se puede rescatar. */
fun textoRescate(lista: List<ProductoPorVencer>): String {
    val (vencidos, porVencer) = lista.partition { it.dias < 0 }
    val sobran = porVencer.sumOf { it.sobran.toLong() }
    val enJuego = formatearPrecio(porVencer.sumOf { it.enJuego })
    val rescate = porVencer.sumOf { it.sobran * it.oferta }
    val vencidas = vencidos.sumOf { it.quedan.toLong() }
    val perdido = formatearPrecio(vencidos.sumOf { it.enJuego })
    val partes = mutableListOf<String>()
    if (sobran > 0) partes += if (sobran == 1L) "Al ritmo de ahora quedaría 1 sin vender: hay $enJuego en juego."
        else "Al ritmo de ahora quedarían $sobran sin vender: hay $enJuego en juego."
    else if (porVencer.isNotEmpty()) partes += "Al ritmo de ahora se vende todo antes de que venza."
    if (rescate > 0) partes += "Con las ofertas se pueden rescatar ${formatearPrecio(rescate)}."
    if (vencidas > 0) partes += if (vencidas == 1L) "Ya venció 1, que valía $perdido." else "Ya vencieron $vencidas, que valían $perdido."
    return partes.joinToString(" ").replace("$ ", "$\u00A0")                       // «$» y el número, en el mismo renglón
}

// ------------------------------------------------------------------ cambiar precios

/** A cuánto se pueden redondear los precios (0 = sin redondear). */
val REDONDEOS = listOf(10, 50, 100, 500, 1000, 0)

/**
 * El precio con el porcentaje (negativo = baja), redondeado al múltiplo más cercano de [redondeo] (0 = a centavos).
 * El redondeo nunca da vuelta el cambio (un aumento no baja el precio) ni deja un precio en 0.
 */
fun precioNuevo(precio: Double, porcentaje: Double, redondeo: Double): Double {
    val exacto = aCentavos(precio * (100.0 + porcentaje) / 100.0)
    var nuevo = if (redondeo > 0) aCentavos(redondearComoC(exacto / redondeo) * redondeo) else exacto
    if (nuevo <= 0) nuevo = exacto
    if (nuevo <= 0 || (if (porcentaje >= 0) nuevo < precio else nuevo > precio)) nuevo = precio
    return nuevo
}

/** "10 % más · Sol · Harinas" */
fun textoCambioPrecios(porcentaje: Double, proveedor: String, categoria: String): String =
    listOf(formatearNumero(abs(porcentaje)) + (if (porcentaje < 0) " % menos" else " % más"), proveedor, categoria)
        .filter { it.isNotEmpty() }.joinToString(" · ")

fun textoDeshecho(r: PreciosDeshechos): String =
    when (r.vueltos) {
        0 -> "No volvió ningún precio."
        1 -> "Volvió 1 precio al de antes."
        else -> "Volvieron ${r.vueltos} precios a los de antes."
    } + when (r.distintos) {
        0 -> ""
        1 -> " 1 quedó como está porque se cambió después."
        else -> " ${r.distintos} quedaron como están porque se cambiaron después."
    }

// ------------------------------------------------------------------ cierre de caja

/** "Sobran $ 500", "Faltan $ 1.200" o "Justo". */
fun textoDiferencia(diferencia: Double): String =
    if (diferencia == 0.0) "Justo" else (if (diferencia > 0) "Sobran " else "Faltan ") + formatearPrecio(abs(diferencia))

/** Desde cuándo contar: el último cierre o, si no hay o pasó más de una semana, hoy desde las 0 (fechas ISO con hora). */
fun inicioDeCaja(ultimoCierre: String, ahora: String): String {
    val cierre = fechaIso(ultimoCierre.take(10))
    val hoy = fechaIso(ahora.take(10))
    if (cierre != null && hoy != null && java.time.temporal.ChronoUnit.DAYS.between(cierre, hoy) <= 7) return ultimoCierre
    return ahora.take(10) + "T00:00:00"
}

// ------------------------------------------------------------------ exportar

fun campoCsv(s: String): String {
    if (';' !in s && '"' !in s && '\n' !in s) return s
    return "\"" + s.replace("\"", "\"\"") + "\""
}

/** La lista en CSV para Excel (el mismo que la PC): con «;», UTF-8 con BOM, las columnas del programa y las propias. */
fun csvDeProductos(productos: List<Producto>, propias: List<Columna>): ByteArray {
    fun renglon(campos: List<String>) = campos.joinToString(";") { campoCsv(it) } + "\n"
    val titulos = listOf("Código", "Nombre", "Categoría", "Proveedor", "Cantidad", "Precios", "Medida bolsa", "Vencimiento",
        "Stock mínimo", "Notas") + propias.map { it.nombre }
    val texto = StringBuilder(renglon(titulos))
    for (p in productos) {
        val precios = p.precios.joinToString(" | ") {
            if (it.presentacion.isEmpty()) numeroG15(it.precio) else "${it.presentacion}: ${numeroG15(it.precio)}"
        }
        val campos = listOf(p.codigo, p.nombre, p.categoria, p.proveedor, p.cantidad.toString(), precios, p.medidaBolsa,
            p.vencimiento, p.stockMinimo.toString(), p.notas) + propias.map { textoValorColumna(it.tipo, p.extra[it.uuid] ?: "") }
        texto.append(renglon(campos))
    }
    return byteArrayOf(0xEF.toByte(), 0xBB.toByte(), 0xBF.toByte()) + texto.toString().toByteArray()
}
