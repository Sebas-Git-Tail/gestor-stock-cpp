// Venta (baja el stock y suma el importe) o compra (suma stock) de varios productos.
package ar.gestorstock.app.ui

import android.app.Activity
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.QrCodeScanner
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.Escaner
import ar.gestorstock.app.LineaPantalla
import ar.gestorstock.app.nucleo.MEDIOS_DE_PAGO
import ar.gestorstock.app.nucleo.Precio
import ar.gestorstock.app.nucleo.Producto
import ar.gestorstock.app.nucleo.normalizarBusqueda
import ar.gestorstock.app.nucleo.numeroG15
import ar.gestorstock.app.nucleo.redondearComoC
import com.sebastian.comun.ui.colores

/** Una línea mientras se arma: la cantidad y el precio como los escribe la persona. */
data class LineaArmada(val id: Long, val nombre: String, val stock: Int, val cantidad: Int, val presentacion: String,
                       val precio: String, val presets: List<Precio>)

/** Lo que se va armando: queda acá si se apila el editor (producto nuevo desde un código escaneado). */
class EstadoOperacion(val venta: Boolean) {
    val lineas = mutableStateListOf<LineaArmada>()
    var busqueda by mutableStateOf("")
    var resultados by mutableStateOf<List<Producto>>(emptyList())
    var codigoPendiente = ""                         // código escaneado sin producto: se está creando
    // Solo en la venta, opcionales: descuento (se resta) y recargo (se suma), en pesos o en % del subtotal
    var medioPago by mutableStateOf("")
    var cliente by mutableStateOf("")
    var pendiente by mutableStateOf(false)           // se lleva los productos y paga después (hace falta el cliente)
    var descuento by mutableStateOf("")
    var descuentoPorcentaje by mutableStateOf(false)
    var recargo by mutableStateOf("")
    var recargoPorcentaje by mutableStateOf(false)
    var error by mutableStateOf("")
}

/** «1.234,5» o «1234.5» -> número (lo mismo que numero() de PaginaOperacion.qml; lo que no se entiende es 0). */
fun numeroDeTexto(t: String): Double {
    val s = t.replace(Regex("""\s|\$|%"""), "")
    val normal = when {
        s.contains(',') -> s.replace(".", "").replaceFirst(",", ".")
        Regex("""^[0-9]{1,3}(\.[0-9]{3})+$""").matches(s) -> s.replace(".", "")
        else -> s
    }
    return Regex("""^[+-]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?""").find(normal)?.value?.toDoubleOrNull() ?: 0.0
}

private fun centavos(x: Double) = redondearComoC(x * 100) / 100

/** El precio para el campo: 1500.5 -> "1500,5". */
private fun precioParaCampo(v: Double) = numeroG15(v).replace('.', ',')

@Composable
fun PantallaOperacion(c: Controlador, e: EstadoOperacion, alVolver: () -> Unit, alCrear: (String) -> Unit) {
    val venta = e.venta
    val actividad = LocalContext.current as Activity
    var codigoNuevo by remember { mutableStateOf("") }
    val clientes = remember { if (venta) c.clientes() else emptyList() }
    val faltaCliente = venta && e.pendiente && e.cliente.isBlank()

    val subtotal = centavos(e.lineas.sumOf { it.cantidad * numeroDeTexto(it.precio) })
    fun enPesos(t: String, porcentaje: Boolean) = centavos(if (porcentaje) subtotal * numeroDeTexto(t) / 100 else numeroDeTexto(t))
    val montoDescuento = if (venta) enPesos(e.descuento, e.descuentoPorcentaje) else 0.0
    val montoRecargo = if (venta) enPesos(e.recargo, e.recargoPorcentaje) else 0.0
    val total = centavos(subtotal - montoDescuento + montoRecargo)
    // Lo que el núcleo rechazaría: se avisa antes y no se deja confirmar
    val problemaAjustes = when {
        !venta -> ""
        e.descuentoPorcentaje && numeroDeTexto(e.descuento) > 100 -> "El descuento no puede ser de más del 100 %"
        total < 0 -> "El descuento es mayor que el total"
        else -> ""
    }

    fun agregar(p: Producto) {
        val i = e.lineas.indexOfFirst { it.id == p.id }
        if (i >= 0) { e.lineas[i] = e.lineas[i].let { it.copy(cantidad = it.cantidad + 1) }; return }
        val pre = p.precios.firstOrNull() ?: Precio()
        // Compra: el precio es el costo de cada uno (opcional), arranca vacío
        e.lineas += LineaArmada(p.id, p.nombre, p.cantidad, 1, pre.presentacion,
            if (venta && pre.precio != 0.0) precioParaCampo(pre.precio) else "", p.precios)
        e.busqueda = ""
        e.resultados = emptyList()
    }

    fun buscar(texto: String) {
        e.busqueda = texto
        e.resultados = if (texto.isBlank()) emptyList() else c.buscarProductos(texto)
    }

    // Código de barras leído: si es de un solo producto se agrega directo; si no, queda buscado
    fun escanear() = Escaner.escanear(actividad, { codigo ->
        val r = c.buscarProductos(codigo)
        when (r.size) {
            1 -> agregar(r[0])
            0 -> codigoNuevo = codigo
            else -> buscar(codigo)
        }
    }, c::avisar)

    fun confirmar() {
        val r = c.registrarOperacion(venta, e.lineas.map { LineaPantalla(it.id, it.cantidad, it.presentacion, it.precio) },
            e.medioPago, e.cliente, e.descuento, e.descuentoPorcentaje, e.recargo, e.recargoPorcentaje, e.pendiente)
        if (r.ok) {
            c.avisar(if (e.pendiente) "Pendiente de cobro: ${e.cliente.trim()} debe ${r.total}"
                else if (venta) "Venta registrada: ${r.total}" else "Compra registrada: el stock ya está actualizado")
            alVolver()
        } else e.error = r.error
    }

    // Al volver de crear el producto del código escaneado, entra directo en la operación
    LaunchedEffect(Unit) {
        if (e.codigoPendiente.isNotEmpty()) {
            val r = c.buscarProductos(e.codigoPendiente)
            e.codigoPendiente = ""
            if (r.size == 1) agregar(r[0])
        }
    }

    Pagina(if (venta) "Venta" else "Compra", alVolver) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                CampoTexto(e.busqueda, ::buscar, Modifier.weight(1f), ayuda = "Buscar un producto para agregar…", mayusculas = false)
                IconButton(::escanear) { Icon(Icons.Filled.QrCodeScanner, "Escanear", tint = colores.azul) }
            }
            if (e.resultados.isNotEmpty()) {
                Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).border(1.dp, colores.borde, RoundedCornerShape(10.dp))
                    .background(colores.superficie).heightIn(max = 220.dp).verticalScroll(rememberScrollState())) {
                    for (p in e.resultados) {
                        val precios = if (p.precios.isEmpty()) "" else " — " + p.precios.joinToString(" · ") {
                            (if (it.presentacion.isNotEmpty()) it.presentacion + ": " else "") + c.precioTexto(it.precio)
                        }
                        Text(p.nombre + precios + "   (hay ${p.cantidad})",
                            Modifier.fillMaxWidth().clickable { agregar(p) }.padding(horizontal = 14.dp, vertical = 12.dp), color = colores.tinta)
                    }
                }
            }

            if (e.lineas.isEmpty())
                TextoVacio("Buscá los productos arriba para agregarlos.")
            e.lineas.forEachIndexed { i, l -> TarjetaLinea(c, e, i, l) }

            // Venta: medio de pago, cliente, descuento y recargo (todo opcional)
            if (venta) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (!e.pendiente) MedioDePago(e.medioPago, { e.medioPago = it }, Modifier.weight(1f))
                    CampoTexto(e.cliente, { e.cliente = it }, Modifier.weight(1f),
                        ayuda = if (e.pendiente) "¿Quién se lo lleva?" else "Cliente (opcional)")
                }
                // Los clientes ya usados que coinciden con lo escrito: así no queda la misma persona escrita de dos formas
                if (e.cliente.isNotBlank()) {
                    val escrito = normalizarBusqueda(e.cliente.trim())
                    val parecidos = clientes.filter { escrito in normalizarBusqueda(it) && it != e.cliente }.take(3)
                    if (parecidos.isNotEmpty()) Row(Modifier.horizontalScroll(rememberScrollState())) {
                        for (n in parecidos)
                            TextButton({ e.cliente = n }, colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text(n, maxLines = 1) }
                    }
                }
                Row(Modifier.fillMaxWidth().clickable { e.pendiente = !e.pendiente }, verticalAlignment = Alignment.CenterVertically) {
                    Checkbox(e.pendiente, { e.pendiente = it }, colors = CheckboxDefaults.colors(checkedColor = colores.acento))
                    Text("Queda pendiente de cobro", color = colores.tinta)
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Ajuste("Descuento", e.descuento, e.descuentoPorcentaje, Modifier.weight(1f),
                        { t -> e.descuento = t; if (t.contains('%')) e.descuentoPorcentaje = true }, { e.descuentoPorcentaje = it })
                    Ajuste("Recargo", e.recargo, e.recargoPorcentaje, Modifier.weight(1f),
                        { t -> e.recargo = t; if (t.contains('%')) e.recargoPorcentaje = true }, { e.recargoPorcentaje = it })
                }
            }
            if (e.error.isNotEmpty()) Text(e.error, color = ROJO_ERROR)
        }

        // La cuenta (si hay descuento o recargo) en chico, y el total grande en un solo renglón
        Column(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 12.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp)) {
            if (venta && (montoDescuento > 0 || montoRecargo > 0))
                Text("Subtotal " + c.precioTexto(subtotal) +
                    (if (montoDescuento > 0) " − descuento " + c.precioTexto(montoDescuento) else "") +
                    (if (montoRecargo > 0) " + recargo " + c.precioTexto(montoRecargo) else ""), color = colores.tintaApagada)
            if (venta || total > 0)
                Text(when {
                    !venta -> "Total de la compra: " + c.precioTexto(total)
                    problemaAjustes.isNotEmpty() -> problemaAjustes
                    else -> "Total: " + c.precioTexto(total)
                }, fontSize = 22.sp, fontWeight = FontWeight.Bold, color = if (problemaAjustes.isNotEmpty()) ROJO_ERROR else colores.tinta)
            if (!venta) Text("El costo es opcional: con él, Reportes calcula la ganancia.", fontSize = 12.sp, color = colores.tintaApagada)
            Button(::confirmar, Modifier.fillMaxWidth().height(48.dp), enabled = e.lineas.isNotEmpty() && problemaAjustes.isEmpty() && !faltaCliente,
                colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) {
                Text(when {
                    faltaCliente -> "Falta el cliente"
                    venta && e.pendiente -> "Confirmar y cobrar después"
                    venta -> "Confirmar venta"
                    else -> "Confirmar compra"
                })
            }
        }
    }

    if (codigoNuevo.isNotEmpty()) {
        DialogoCodigoNuevo(codigoNuevo, alCrear = {
            val codigo = codigoNuevo
            codigoNuevo = ""
            e.codigoPendiente = codigo
            alCrear(codigo)
        }, alCancelar = { codigoNuevo = "" })
    }
}

@Composable
private fun TarjetaLinea(c: Controlador, e: EstadoOperacion, i: Int, l: LineaArmada) {
    fun cambiar(nueva: LineaArmada) { if (i < e.lineas.size) e.lineas[i] = nueva }
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(colores.superficie)
        .border(1.dp, colores.borde, RoundedCornerShape(8.dp)).padding(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(l.nombre, Modifier.weight(1f), fontWeight = FontWeight.Bold, color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text("hay ${l.stock}", fontSize = 12.sp, color = colores.tintaApagada)
            IconButton({ e.lineas.removeAt(i) }) { Icon(Icons.Filled.Close, "Quitar", tint = colores.tintaSecundaria) }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            BotonClaro("−", Modifier.width(56.dp), habilitado = l.cantidad > 1, tamano = 22) { cambiar(l.copy(cantidad = l.cantidad - 1)) }
            Text(l.cantidad.toString(), Modifier.widthIn(min = 48.dp), textAlign = TextAlign.Center, fontSize = 20.sp,
                fontWeight = FontWeight.Bold, color = colores.tinta)
            BotonClaro("+", Modifier.width(56.dp), tamano = 22) { cambiar(l.copy(cantidad = l.cantidad + 1)) }
            Spacer(Modifier.weight(1f))
            CampoTexto(l.precio, { cambiar(l.copy(precio = it)) }, Modifier.width(130.dp),
                ayuda = if (e.venta) "Precio" else "Costo c/u", teclado = KeyboardType.Decimal)
        }
        if (e.venta && l.presets.size > 1) {
            @OptIn(ExperimentalLayoutApi::class)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                for (p in l.presets) {
                    TextButton({ cambiar(l.copy(presentacion = p.presentacion, precio = precioParaCampo(p.precio))) },
                        colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) {
                        Text(p.presentacion + " " + c.precioTexto(p.precio))
                    }
                }
            }
        }
    }
}

/** Medio de pago: se elige de la lista o se escribe otro. */
@Composable
internal fun MedioDePago(valor: String, alCambiar: (String) -> Unit, modifier: Modifier) {
    var abierto by remember { mutableStateOf(false) }
    Box(modifier) {
        OutlinedTextField(valor, alCambiar, Modifier.fillMaxWidth(), singleLine = true,
            placeholder = { Text("Medio de pago", color = colores.tintaApagada, maxLines = 1) },
            trailingIcon = { IconButton({ abierto = true }) { Icon(Icons.Filled.ArrowDropDown, "Elegir el medio de pago") } },
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences),
            shape = RoundedCornerShape(10.dp))
        DropdownMenu(abierto, { abierto = false }, containerColor = colores.superficie) {
            for (m in listOf("") + MEDIOS_DE_PAGO)
                DropdownMenuItem({ Text(m.ifEmpty { "(ninguno)" }, color = if (m.isEmpty()) colores.tintaApagada else colores.tinta) },
                    { abierto = false; alCambiar(m) })
        }
    }
}

/** Descuento o recargo: el número y si va en pesos o en %. */
@Composable
internal fun Ajuste(nombre: String, valor: String, porcentaje: Boolean, modifier: Modifier,
                   alCambiar: (String) -> Unit, alElegir: (Boolean) -> Unit) {
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        CampoTexto(valor, alCambiar, Modifier.weight(1f), ayuda = nombre, teclado = KeyboardType.Decimal)
        for ((i, s) in listOf("$", "%").withIndex()) {
            val elegido = porcentaje == (i == 1)
            Box(Modifier.size(34.dp, 48.dp).clip(RoundedCornerShape(8.dp)).clickable { alElegir(i == 1) },
                contentAlignment = Alignment.Center) {
                Text(s, fontWeight = if (elegido) FontWeight.Bold else FontWeight.Normal,
                    color = if (elegido) colores.azul else colores.tintaApagada, fontSize = 17.sp)
            }
        }
    }
}
