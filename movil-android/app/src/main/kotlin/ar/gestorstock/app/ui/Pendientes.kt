// Ventas pendientes de cobro: los productos ya salieron del stock y falta que los paguen. Por cliente, con lo que
// debe cada uno y cada producto que llevó; se cobra todo junto o lo que se marque. Al cobrar empiezan a sumar en los
// reportes.
package ar.gestorstock.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.FilaPendiente
import ar.gestorstock.app.nucleo.CobroVenta
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

/** Lo que se está por cobrar: de quién, cuánto y qué. */
private class Cobro(val cliente: String, val importe: Double, val cobros: List<CobroVenta>, val parcial: Boolean)

@Composable
fun PantallaPendientes(c: Controlador, alVolver: () -> Unit) {
    val clientes = remember(c.revision) { c.pendientes() }
    val total = remember(c.revision) { c.totalPendiente() }
    // Lo marcado para cobrar: venta -> renglones. Se vacía si cambia algo (al cobrar o al sincronizar)
    var marcados by remember(c.revision) { mutableStateOf<Map<Long, Set<Int>>>(emptyMap()) }
    var cobro by remember { mutableStateOf<Cobro?>(null) }
    var aAnular by remember { mutableStateOf<FilaPendiente?>(null) }

    Pagina("Pendientes de cobro", alVolver) {
        if (clientes.isEmpty())
            TextoVacio("No hay ventas pendientes de cobro. Para dejar una, marcá «Queda pendiente de cobro» al hacer la venta.")
        else
            Text("Falta cobrar $total en total", Modifier.padding(horizontal = 16.dp, vertical = 10.dp), color = colores.tintaSecundaria)
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(10.dp),
            contentPadding = WindowInsets.navigationBars.add(WindowInsets(left = 12.dp, right = 12.dp, bottom = 12.dp)).asPaddingValues()) {
            items(clientes, key = { it.clave }) { cl ->
                Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(colores.superficie)
                    .border(1.dp, colores.borde, RoundedCornerShape(10.dp)).padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(cl.nombre, Modifier.weight(1f), fontSize = 17.sp, fontWeight = FontWeight.Bold, color = colores.tinta,
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(cl.debe, fontSize = 17.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
                    }
                    for (v in cl.ventas) {
                        val suyos = marcados[v.id].orEmpty()
                        fun marcar(renglones: Set<Int>) { marcados = if (renglones.isEmpty()) marcados - v.id else marcados + (v.id to renglones) }
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(v.fecha, Modifier.weight(1f), fontSize = 13.sp, color = colores.tintaApagada)
                            Text(v.total, fontSize = 13.sp, color = colores.tintaSecundaria)
                            TextButton({ aAnular = v }, colors = ButtonDefaults.textButtonColors(contentColor = ROJO_ERROR)) { Text("Devolvió") }
                        }
                        v.items.forEachIndexed { i, item ->
                            val producto = i < v.productos
                            Row(if (producto) Modifier.fillMaxWidth().clickable { marcar(if (i in suyos) suyos - i else suyos + i) } else Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically) {
                                if (producto) Checkbox(i in suyos, { marcar(if (it) suyos + i else suyos - i) },
                                    colors = CheckboxDefaults.colors(checkedColor = colores.acento))
                                else Spacer(Modifier.width(48.dp))
                                Text(item.texto, Modifier.weight(1f), fontSize = 14.sp, color = if (producto) colores.tinta else colores.tintaApagada)
                                Text(item.subtotal, fontSize = 14.sp, color = if (producto) colores.tinta else colores.tintaApagada)
                            }
                        }
                    }
                    // Sin nada marcado (o con todo) se cobra todo lo del cliente
                    val elegidas = cl.ventas.filter { it.id in marcados }.map { CobroVenta(it.id, marcados.getValue(it.id)) }
                    val parcial = elegidas.isNotEmpty() &&
                        !(elegidas.size == cl.ventas.size && cl.ventas.all { marcados.getValue(it.id).size == it.productos })
                    val cobros = if (parcial) elegidas else cl.ventas.map { CobroVenta(it.id) }
                    val importe = remember(c.revision, cobros) { c.importeDe(cobros) }
                    Button({ cobro = Cobro(cl.nombre, importe, cobros, parcial) }, Modifier.fillMaxWidth(),
                        colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) {
                        Text((if (parcial) "Cobrar lo marcado: " else "Cobrar todo: ") + c.precioTexto(importe))
                    }
                }
            }
        }
    }

    cobro?.let { x ->
        var medio by remember(x) { mutableStateOf("") }
        var recargo by remember(x) { mutableStateOf("") }
        var porcentaje by remember(x) { mutableStateOf(true) }
        val monto = c.recargoDe(recargo, porcentaje, x.importe)
        val listo = medio.isNotBlank() && monto != null
        AlertDialog({ cobro = null }, containerColor = colores.superficie,
            title = { Text("Cobrar", color = colores.tinta) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Text("${x.cliente} paga ${c.precioTexto(x.importe)}." + (if (x.parcial) " El resto queda pendiente." else ""), color = colores.tinta)
                    MedioDePago(medio, { medio = it }, Modifier.fillMaxWidth())
                    Ajuste("Recargo (opcional)", recargo, porcentaje, Modifier.fillMaxWidth(),
                        { recargo = it; if (it.contains('%')) porcentaje = true }, { if (porcentaje != it) { porcentaje = it; recargo = "" } })
                    Text(if (monto == null) "El recargo no es un número válido." else "Total a cobrar: " + c.precioTexto(x.importe + monto),
                        fontWeight = FontWeight.Bold, color = if (monto == null) ROJO_ERROR else colores.tinta)
                }
            },
            confirmButton = {
                TextButton({
                    cobro = null
                    val err = c.cobrar(x.cobros, medio, monto ?: 0.0)
                    c.avisar(err.ifEmpty { "Cobrado: ${x.cliente} pagó ${c.precioTexto(x.importe + (monto ?: 0.0))}" })
                }, enabled = listo) { Text("Cobrar", color = if (listo) colores.azul else colores.tintaApagada) }
            },
            dismissButton = { TextButton({ cobro = null }) { Text("Cancelar", color = colores.tintaSecundaria) } })
    }
    aAnular?.let { v ->
        Dialogo("¿Anular la venta?",
            "Los productos vuelven al stock y ya no figura como deuda. Queda en el historial como anulada. No se puede deshacer.",
            colorAceptar = colores.rojo,
            alAceptar = {
                aAnular = null
                val err = c.anularOperacion(v.id)
                c.avisar(err.ifEmpty { "Venta anulada: el stock ya volvió" })
            }, alCancelar = { aAnular = null })
    }
}
