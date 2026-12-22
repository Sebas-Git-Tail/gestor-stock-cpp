// Historial de ventas y compras: lo hecho, por fecha, con el detalle de cada una (tocándola). «Anular»
// devuelve el stock y la deja marcada como anulada (sirve para una devolución); los reportes ya no la cuentan.
package ar.gestorstock.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.FilaHistorial
import ar.gestorstock.app.fechaCorta
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores
import java.time.LocalDate

class EstadoHistorial {
    var tipo by mutableIntStateOf(0)                          // 0 todas, 1 ventas, 2 compras
    var desdeIso by mutableStateOf(LocalDate.now().minusDays(30).toString())
    var hastaIso by mutableStateOf(LocalDate.now().toString())
    var conAnuladas by mutableStateOf(true)
    var abierta by mutableLongStateOf(-1L)                    // id de la que muestra el detalle
}

@Composable
fun PantallaHistorial(c: Controlador, e: EstadoHistorial, alVolver: () -> Unit) {
    val lista = remember(e.tipo, e.desdeIso, e.hastaIso, e.conAnuladas, c.revision) {
        c.historial(e.tipo, e.desdeIso, e.hastaIso, e.conAnuladas)
    }
    var eligiendo by remember { mutableStateOf("") }          // "desde" o "hasta"
    var aAnular by remember { mutableStateOf<FilaHistorial?>(null) }

    Pagina("Historial", alVolver) {
        Column(Modifier.padding(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Combo(listOf("Ventas y compras", "Solo ventas", "Solo compras"), e.tipo, { e.tipo = it }, Modifier.fillMaxWidth())
            Row {
                TextButton({ eligiendo = "desde" }, Modifier.weight(1f), colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) {
                    Text("Desde " + fechaCorta(e.desdeIso))
                }
                TextButton({ eligiendo = "hasta" }, Modifier.weight(1f), colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) {
                    Text("Hasta " + fechaCorta(e.hastaIso))
                }
            }
            Row(Modifier.clickable { e.conAnuladas = !e.conAnuladas }, verticalAlignment = Alignment.CenterVertically) {
                Checkbox(e.conAnuladas, { e.conAnuladas = it }, colors = CheckboxDefaults.colors(checkedColor = colores.acento))
                Text("Mostrar las anuladas", color = colores.tinta)
            }
        }
        if (lista.isEmpty()) TextoVacio("No hay ventas ni compras en estas fechas.")
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), contentPadding = WindowInsets.navigationBars.asPaddingValues()) {
            items(lista, key = { it.id }) { o ->
                val abierta = e.abierta == o.id
                val tachado = if (o.anulada) TextDecoration.LineThrough else null
                Column(Modifier.fillMaxWidth().clickable { e.abierta = if (abierta) -1 else o.id }) {
                    Column(Modifier.padding(horizontal = 16.dp, vertical = 10.dp).alpha(if (o.anulada) 0.55f else 1f),
                        verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(o.tipo, fontWeight = FontWeight.Bold, color = if (o.venta) colores.verde else colores.tintaSecundaria)
                            Text(o.fecha, Modifier.weight(1f), fontSize = 13.sp, color = colores.tintaApagada)
                            Text(o.total, fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta, textDecoration = tachado)
                        }
                        Text(o.resumen, color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis, textDecoration = tachado)
                        if (o.datos.isNotEmpty())
                            Text(o.datos, fontSize = 12.sp, color = colores.tintaSecundaria, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        if (o.estado.isNotEmpty()) Text(o.estado, fontSize = 12.sp,
                            color = if (o.anulada) ROJO_ERROR else if (o.faltaCobrar) colores.acento else colores.tintaSecundaria)
                        // El detalle, al tocarla
                        if (abierta) {
                            for (i in o.items) {
                                Row(Modifier.padding(start = 12.dp)) {
                                    Text(i.texto, Modifier.weight(1f), fontSize = 13.sp, color = colores.tinta)
                                    Text(i.subtotal, fontSize = 13.sp, color = colores.tinta)
                                }
                            }
                        }
                    }
                    if (abierta && !o.anulada) {
                        TextButton({ aAnular = o }, Modifier.padding(start = 6.dp),
                            colors = ButtonDefaults.textButtonColors(contentColor = ROJO_ERROR)) {
                            Text(if (o.venta) "Anular la venta (devolución)" else "Anular la compra")
                        }
                    }
                    Box(Modifier.fillMaxWidth().height(1.dp).background(colores.borde))
                }
            }
        }
    }

    if (eligiendo.isNotEmpty()) {
        SelectorFecha(if (eligiendo == "desde") e.desdeIso else e.hastaIso, { iso ->
            if (eligiendo == "desde") e.desdeIso = iso else e.hastaIso = iso
            eligiendo = ""
        }, { eligiendo = "" })
    }
    aAnular?.let { o ->
        Dialogo(if (o.venta) "¿Anular la venta?" else "¿Anular la compra?",
            (if (o.venta) "Lo vendido vuelve al stock" else "Lo comprado se descuenta del stock") +
                " y los reportes ya no la cuentan. Queda en el historial como anulada. No se puede deshacer.",
            colorAceptar = colores.rojo,
            alAceptar = {
                aAnular = null
                val err = c.anularOperacion(o.id)
                c.avisar(if (err.isEmpty()) (if (o.venta) "Venta anulada: el stock ya volvió" else "Compra anulada") else err)
            }, alCancelar = { aAnular = null })
    }
}
