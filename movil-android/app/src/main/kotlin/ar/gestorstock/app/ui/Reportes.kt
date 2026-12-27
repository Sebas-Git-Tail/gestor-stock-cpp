// Reportes y avisos: ventas, compras y ganancia del período elegido, lo más vendido, ventas por mes y los avisos
// de poco stock y vencimientos. Lo mismo que ☰ → Reportes y avisos en la PC.
package ar.gestorstock.app.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.fechaCorta
import ar.gestorstock.app.nucleo.Alerta
import com.sebastian.comun.ui.colores
import java.time.LocalDate

class EstadoReportes(verAvisos: Boolean) {
    var pestana by mutableIntStateOf(if (verAvisos) 1 else 0)
    var periodo by mutableIntStateOf(2)                       // este mes; 5 = fechas elegidas
    var desdeIso by mutableStateOf(LocalDate.now().withDayOfMonth(1).toString())
    var hastaIso by mutableStateOf(LocalDate.now().toString())
}

private val PERIODOS = listOf("Hoy", "Últimos 7 días", "Este mes", "Mes anterior", "Este año", "Elegir fechas")

@Composable
fun PantallaReportes(c: Controlador, e: EstadoReportes, alVolver: () -> Unit, alEditar: (Long) -> Unit, alRescatar: () -> Unit) {
    var eligiendo by remember { mutableStateOf("") }

    Pagina("Reportes y avisos", alVolver) {
        TabRow(e.pestana, containerColor = colores.superficie, contentColor = colores.azul) {
            Tab(e.pestana == 0, { e.pestana = 0 }, text = { Text("Ventas") })
            Tab(e.pestana == 1, { e.pestana = 1 }, text = { Text(if (c.alertas.isNotEmpty()) "Avisos (${c.alertas.size})" else "Avisos") })
        }
        if (e.pestana == 0) Ventas(c, e) { eligiendo = it } else Avisos(c.alertas, alEditar, alRescatar)
    }

    if (eligiendo.isNotEmpty()) {
        // Desde / Hasta: como en la PC, elegir una fecha pasa a «Elegir fechas»
        SelectorFecha(if (eligiendo == "desde") e.desdeIso else e.hastaIso, { iso ->
            e.periodo = 5
            if (eligiendo == "desde") e.desdeIso = iso else e.hastaIso = iso
            eligiendo = ""
        }, { eligiendo = "" })
    }
}

@Composable
private fun ColumnScope.Ventas(c: Controlador, e: EstadoReportes, alElegirFecha: (String) -> Unit) {
    val datos = remember(e.desdeIso, e.hastaIso, c.revision) { c.reporte(e.desdeIso, e.hastaIso) }
    Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).navigationBarsPadding().padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Combo(PERIODOS, e.periodo, { i ->
            e.periodo = i
            if (i != 5) {                                         // «Elegir fechas»: quedan las que están
                val (desde, hasta) = c.rangoPeriodo(i)
                e.desdeIso = desde.toString()
                e.hastaIso = hasta.toString()
            }
        }, Modifier.fillMaxWidth())
        Row {
            TextButton({ alElegirFecha("desde") }, Modifier.weight(1f), colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) {
                Text("Desde " + fechaCorta(e.desdeIso))
            }
            TextButton({ alElegirFecha("hasta") }, Modifier.weight(1f), colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) {
                Text("Hasta " + fechaCorta(e.hastaIso))
            }
        }
        Text(datos.periodo, fontSize = 12.sp, color = colores.tintaApagada)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for ((titulo, valor) in listOf("Ventas" to datos.ventas, "Compras" to datos.compras, "Ganancia" to datos.ganancia)) {
                Column(Modifier.weight(1f)) {
                    Text(titulo, color = colores.tintaSecundaria)
                    Text(valor, fontSize = 20.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
                }
            }
        }
        Text(datos.detalleVentas, fontSize = 12.sp, color = colores.tintaApagada)
        if (datos.nota.isNotEmpty()) Text(datos.nota, fontSize = 12.sp, color = colores.tintaApagada)

        Text("Más vendidos", Modifier.padding(top = 8.dp), fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
        if (datos.masVendidos.isEmpty()) Text("No hubo ventas en este período.", color = colores.tintaApagada)
        for (p in datos.masVendidos) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(p.nombre, Modifier.weight(1f), color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text("${p.cantidad} u.", color = colores.tintaSecundaria)
                Text(p.importe, Modifier.widthIn(min = 90.dp), fontWeight = FontWeight.Bold, color = colores.tinta, textAlign = TextAlign.End)
            }
        }

        if (datos.meses.size > 1) {
            Text("Por mes", Modifier.padding(top = 8.dp), fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
            for ((mes, importe) in datos.meses) {
                Row {
                    Text(mes, Modifier.weight(1f), color = colores.tinta)
                    Text(importe, fontWeight = FontWeight.Bold, color = colores.tinta)
                }
            }
        }
    }
}

@Composable
private fun ColumnScope.Avisos(alertas: List<Alerta>, alEditar: (Long) -> Unit, alRescatar: () -> Unit) {
    if (alertas.isEmpty()) {
        TextoVacio("No hay avisos: ningún producto está por debajo de su stock mínimo ni vence en los próximos 30 días.")
        return
    }
    LazyColumn(Modifier.weight(1f).fillMaxWidth(), contentPadding = WindowInsets.navigationBars.asPaddingValues()) {
        if (alertas.any { it.tipo != Alerta.Tipo.StockBajo }) item {
            BotonClaro("Rescatar lo que vence", Modifier.fillMaxWidth().padding(start = 12.dp, end = 12.dp, top = 12.dp), alTocar = alRescatar)
        }
        items(alertas) { a ->
            Column(Modifier.fillMaxWidth().clickable { alEditar(a.productoId) }.padding(horizontal = 16.dp, vertical = 10.dp),
                verticalArrangement = Arrangement.spacedBy(2.dp)) {
                // Los nombres largos terminan en «…» en vez de cortarse en el borde
                Text(a.nombre, fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(a.detalle, color = if (a.tipo != Alerta.Tipo.PorVencer) ROJO_ERROR else Color(0xFFB07800),
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}
