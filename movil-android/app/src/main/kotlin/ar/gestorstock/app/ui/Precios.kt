// Cambiar precios: sube o baja un porcentaje los de un proveedor, una categoría o todos. La lista muestra cómo queda cada
// uno antes de cambiar nada, y se puede sacar la tilde a los que no van. El último cambio hecho en este celular se puede
// deshacer. Lo mismo que «Cambiar precios» del menú de la PC.
package ar.gestorstock.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.fechaHoraCorta
import ar.gestorstock.app.nucleo.*
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

class EstadoPrecios(redondeo: Int) {
    var proveedor by mutableStateOf<String?>(null)                    // null = todos
    var categoria by mutableStateOf<String?>(null)                    // null = todas
    var baja by mutableStateOf(false)
    var porcentaje by mutableStateOf("")
    var redondeo by mutableIntStateOf(redondeo)
    val sacados = mutableStateMapOf<Pair<Long, Int>, Boolean>()       // sin la tilde: producto y cuál de sus precios
}

private const val PORCENTAJE_MAXIMO = 1000.0

/** Negativo si baja; 0 = no se escribió; null = mal escrito. */
private fun leerPorcentaje(texto: String, baja: Boolean): Double? {
    val t = texto.replace("%", "").trim()
    if (t.isEmpty()) return 0.0
    val valor = parsearPrecio(t) ?: return null
    return if (valor > PORCENTAJE_MAXIMO || (baja && valor >= 100)) null else if (baja) -valor else valor
}

/** Los nombres de un filtro, en orden y con el vacío al final. */
private fun ordenados(nombres: List<String>) =
    nombres.distinct().sortedWith(compareBy({ it.isEmpty() }, { normalizarBusqueda(it) }, { it }))

/** El filtro elegido, escrito como en la lista. Si ya no tiene precios sigue puesto: no pasa solo a «todos». */
private fun elegido(guardado: String?, nombres: List<String>): String? =
    guardado?.let { g -> nombres.firstOrNull { normalizarBusqueda(it) == normalizarBusqueda(g) } ?: g }

@Composable
fun PantallaPrecios(c: Controlador, e: EstadoPrecios, alVolver: () -> Unit) {
    val precios = remember(c.revision) { c.preciosActuales() }
    val anterior = remember(c.revision) { c.ultimoCambioPrecios() }
    val proveedor = elegido(e.proveedor, precios.map { it.proveedor })
    val proveedores = remember(precios, proveedor) { ordenados(precios.map { it.proveedor } + listOfNotNull(proveedor)) }
    val susCategorias = remember(precios, proveedor) { precios.filter { proveedor == null || it.proveedor == proveedor }.map { it.categoria } }
    val categoria = elegido(e.categoria, precios.map { it.categoria })
    val categorias = remember(susCategorias, categoria) { ordenados(susCategorias + listOfNotNull(categoria)) }
    val porcentaje = leerPorcentaje(e.porcentaje, e.baja)
    val hayCuenta = porcentaje != null && porcentaje != 0.0
    val lista = remember(precios, proveedor, categoria, porcentaje, e.redondeo) {
        precios.filter { (proveedor == null || it.proveedor == proveedor) && (categoria == null || it.categoria == categoria) }
            .map { if (porcentaje != null && porcentaje != 0.0) it.copy(despues = precioNuevo(it.antes, porcentaje, e.redondeo.toDouble())) else it }
    }
    val marcados = lista.filter { (it.productoId to it.orden) !in e.sacados }
    val cambios = marcados.filter { it.despues != it.antes }
    val iguales = marcados.size - cambios.size
    var preguntar by remember { mutableStateOf(false) }

    Pagina("Cambiar precios", alVolver) {
        if (precios.isEmpty()) {
            TextoVacio("Todavía no hay productos con precio.")
            return@Pagina
        }
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            item(key = "filtros") {
                Column(Modifier.fillMaxWidth().padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Combo(listOf("Todos los proveedores") + proveedores.map { it.ifEmpty { "Sin proveedor" } }, proveedores.indexOf(proveedor) + 1,
                        { i ->
                            val nuevo = proveedores.getOrNull(i - 1)
                            e.proveedor = nuevo
                            if (precios.none { (nuevo == null || it.proveedor == nuevo) && it.categoria == categoria }) e.categoria = null
                        }, Modifier.fillMaxWidth())
                    Combo(listOf("Todas las categorías") + categorias.map { it.ifEmpty { "Sin categoría" } }, categorias.indexOf(categoria) + 1,
                        { e.categoria = categorias.getOrNull(it - 1) }, Modifier.fillMaxWidth())
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Combo(listOf("Aumentar", "Bajar"), if (e.baja) 1 else 0, { e.baja = it == 1 }, Modifier.weight(1f))
                        CampoTexto(e.porcentaje, { e.porcentaje = it }, Modifier.width(110.dp), ayuda = "Cuánto", teclado = KeyboardType.Decimal)
                        Text("%", fontSize = 18.sp, color = colores.tinta)
                    }
                    Combo(REDONDEOS.map { if (it == 0) "Sin redondear" else "Redondear a " + formatearPrecio(it.toDouble()) },
                        REDONDEOS.indexOf(e.redondeo), {
                            e.redondeo = REDONDEOS[it]
                            c.redondeoPrecios = e.redondeo
                        }, Modifier.fillMaxWidth())
                    Text(when {
                        porcentaje == null && e.baja -> "Ese porcentaje no se puede: para bajar tiene que ser menos de 100."
                        porcentaje == null -> "Ese porcentaje no se puede: escribí un número, por ejemplo 10 o 12,5."
                        !hayCuenta -> "Escribí el porcentaje para ver cómo queda cada precio. Hasta que no toques «Cambiar» no cambia nada."
                        marcados.isEmpty() -> "No hay ningún precio marcado."
                        cambios.isEmpty() -> "Con ese redondeo no cambia ninguno: probá redondear a menos."
                        else -> (if (cambios.size == 1) "Va a cambiar 1 precio." else "Van a cambiar ${cambios.size} precios.") + when (iguales) {
                            0 -> ""
                            1 -> " Hay 1 que queda igual por el redondeo."
                            else -> " Hay $iguales que quedan iguales por el redondeo."
                        }
                    }, fontSize = 13.sp, color = if (porcentaje == null) ROJO_ERROR else colores.tintaSecundaria)
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        BotonTexto(if (marcados.isEmpty()) "Marcar todos" else "Desmarcar todos") {
                            val claves = lista.map { it.productoId to it.orden }
                            if (marcados.isEmpty()) claves.forEach { e.sacados.remove(it) } else claves.forEach { e.sacados[it] = true }
                        }
                        if (anterior.precios > 0) BotonTexto("Deshacer el último") { preguntar = true }
                    }
                }
            }
            items(lista, key = { "${it.productoId}/${it.orden}" }) { p ->
                val clave = p.productoId to p.orden
                RenglonPrecio(p, clave !in e.sacados, hayCuenta) { if (it) e.sacados.remove(clave) else e.sacados[clave] = true }
            }
        }
        Button({
            val detalle = textoCambioPrecios(porcentaje ?: 0.0, proveedor?.ifEmpty { "Sin proveedor" } ?: "", categoria?.ifEmpty { "Sin categoría" } ?: "")
            val error = c.cambiarPrecios(cambios, detalle)
            if (error.isEmpty()) {
                e.porcentaje = ""                             // tocar de nuevo el botón no los cambia dos veces
                e.sacados.clear()
                c.avisar(if (cambios.size == 1) "Se cambió 1 precio" else "Se cambiaron ${cambios.size} precios")
            } else c.avisar(error)
        }, Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 12.dp, vertical = 8.dp).height(48.dp), enabled = cambios.isNotEmpty(),
            shape = RoundedCornerShape(10.dp), colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) {
            Text(when (cambios.size) { 0 -> "Cambiar precios"; 1 -> "Cambiar 1 precio"; else -> "Cambiar ${cambios.size} precios" })
        }
    }

    if (preguntar) Dialogo("¿Volver a los precios de antes?", "${fechaHoraCorta(anterior.fecha)}, ${anterior.detalle}: " +
        (if (anterior.precios == 1) "1 precio" else "${anterior.precios} precios") + ". Los que se hayan cambiado después quedan como están.",
        alAceptar = {
            preguntar = false
            val r = c.deshacerCambioPrecios()
            c.avisar(if (r.ok) textoDeshecho(r) else r.error)
        }, alCancelar = { preguntar = false })
}

@Composable
private fun BotonTexto(texto: String, alTocar: () -> Unit) {
    TextButton(alTocar, contentPadding = PaddingValues(horizontal = 4.dp), colors = ButtonDefaults.textButtonColors(contentColor = colores.acento)) { Text(texto) }
}

@Composable
private fun RenglonPrecio(p: CambioPrecio, marcado: Boolean, hayCuenta: Boolean, alMarcar: (Boolean) -> Unit) {
    val cambia = marcado && p.despues != p.antes
    Column(Modifier.fillMaxWidth().clickable { alMarcar(!marcado) }) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 4.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Checkbox(marcado, alMarcar, colors = CheckboxDefaults.colors(checkedColor = colores.acento))
            Column(Modifier.weight(1f)) {
                Text(p.producto + (if (p.otroProveedor.isNotEmpty()) "  (o ${p.otroProveedor})" else ""), color = if (marcado) colores.tinta else colores.tintaApagada, maxLines = 2, overflow = TextOverflow.Ellipsis)
                if (p.presentacion.isNotEmpty()) Text(p.presentacion, fontSize = 13.sp, color = colores.tintaSecundaria)
            }
            Column(Modifier.padding(start = 8.dp), horizontalAlignment = Alignment.End) {
                Text(formatearPrecio(p.antes), fontSize = if (cambia) 13.sp else 16.sp, color = if (cambia) colores.tintaSecundaria else colores.tinta)
                if (cambia) Text(formatearPrecio(p.despues), fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
                else if (hayCuenta && marcado) Text("Queda igual", fontSize = 13.sp, color = colores.tintaApagada, textAlign = TextAlign.End)
            }
        }
        Box(Modifier.fillMaxWidth().height(1.dp).background(colores.borde))
    }
}
