// Ventas pendientes de cobro: los productos ya salieron del stock y falta que los paguen. Por cliente, con lo que
// debe cada uno; se cobra todo junto o una sola venta. Al cobrar empiezan a sumar en los reportes.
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
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

/** Lo que se está por cobrar: de quién, cuánto y qué ventas. */
private class Cobro(val cliente: String, val total: String, val ids: List<Long>)

@Composable
fun PantallaPendientes(c: Controlador, alVolver: () -> Unit) {
    val clientes = remember(c.revision) { c.pendientes() }
    val total = remember(c.revision) { c.totalPendiente() }
    var abierta by remember { mutableLongStateOf(-1L) }        // la venta que muestra el detalle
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
                        Column(Modifier.fillMaxWidth().clickable { abierta = if (abierta == v.id) -1 else v.id }.padding(vertical = 4.dp)) {
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                Text(v.fecha, Modifier.weight(1f), fontSize = 13.sp, color = colores.tintaApagada)
                                Text(v.total, fontSize = 13.sp, color = colores.tinta)
                            }
                            if (abierta != v.id) Text(v.resumen, color = colores.tintaSecundaria, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            else {
                                for (i in v.items) Row(Modifier.padding(start = 12.dp)) {
                                    Text(i.texto, Modifier.weight(1f), fontSize = 13.sp, color = colores.tinta)
                                    Text(i.subtotal, fontSize = 13.sp, color = colores.tinta)
                                }
                                Row {
                                    if (cl.ventas.size > 1)
                                        TextButton({ cobro = Cobro(cl.nombre, v.total, listOf(v.id)) },
                                            colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text("Cobrar solo esta") }
                                    TextButton({ aAnular = v }, colors = ButtonDefaults.textButtonColors(contentColor = ROJO_ERROR)) {
                                        Text("Anular (devolvió)")
                                    }
                                }
                            }
                        }
                    }
                    Button({ cobro = Cobro(cl.nombre, cl.debe, cl.ventas.map { it.id }) }, Modifier.fillMaxWidth(),
                        colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) {
                        Text(if (cl.ventas.size == 1) "Cobrar" else "Cobrar las ${cl.ventas.size} ventas")
                    }
                }
            }
        }
    }

    cobro?.let { x ->
        var medio by remember(x) { mutableStateOf("") }
        AlertDialog({ cobro = null }, containerColor = colores.superficie,
            title = { Text("Cobrar", color = colores.tinta) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Text("${x.cliente} paga ${x.total}" + (if (x.ids.size > 1) " (${x.ids.size} ventas)." else "."), color = colores.tinta)
                    MedioDePago(medio, { medio = it }, Modifier.fillMaxWidth())
                }
            },
            confirmButton = {
                TextButton({
                    cobro = null
                    val err = c.cobrar(x.ids, medio)
                    c.avisar(err.ifEmpty { "Cobrado: ${x.cliente} pagó ${x.total}" })
                }, enabled = medio.isNotBlank()) { Text("Cobrar", color = if (medio.isNotBlank()) colores.azul else colores.tintaApagada) }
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
