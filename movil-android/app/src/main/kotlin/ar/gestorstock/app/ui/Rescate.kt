// Rescatar lo que vence: lo que está por vencer, cuánta plata hay en juego y a cuánto ofrecerlo sin bajar del costo. No
// cambia ningún precio: la oferta se hace corrigiendo el precio al cargar la venta. Tocar un producto abre su editor.
// Lo mismo que «Rescatar lo que vence» del menú de la PC.
package ar.gestorstock.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.nucleo.*
import com.sebastian.comun.ui.colores

class EstadoRescate(ganancia: Double) {
    var plazo by mutableIntStateOf(30)                                // lo mismo que los avisos
    var ganancia by mutableStateOf(if (ganancia > 0) formatearNumero(ganancia) else "")
}

private val PLAZOS = listOf(15 to "15 días", 30 to "30 días", 60 to "2 meses", 90 to "3 meses")
private const val GANANCIA_MAXIMA = 1000.0

/** 0 = no se escribió; null = mal escrita. */
private fun leerGanancia(texto: String): Double? {
    val t = texto.replace("%", "").trim()
    return if (t.isEmpty()) 0.0 else parsearPrecio(t)?.takeIf { it <= GANANCIA_MAXIMA }
}

@Composable
fun PantallaRescate(c: Controlador, e: EstadoRescate, alVolver: () -> Unit, alEditar: (Long) -> Unit) {
    val ganancia = leerGanancia(e.ganancia)
    val lista = remember(e.plazo, ganancia, c.revision) {
        if (ganancia != null) c.fijarGananciaHabitual(ganancia)
        c.porVencer(e.plazo)
    }
    val sinCosto = lista.count { it.dias >= 0 && it.sobran > 0 && it.precio > 0 && !(it.costo > 0) }

    Pagina("Rescatar lo que vence", alVolver) {
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp),
            contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp,
                bottom = 12.dp + WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding())) {
            item(key = "arriba") {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Combo(PLAZOS.map { "Lo que vence en " + it.second }, PLAZOS.indexOfFirst { it.first == e.plazo }, { e.plazo = PLAZOS[it].first },
                        Modifier.fillMaxWidth())
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text("Cuánto le sumás al costo en general", Modifier.weight(1f), color = colores.tinta)
                        CampoTexto(e.ganancia, { e.ganancia = it }, Modifier.width(110.dp), ayuda = "Cuánto", teclado = KeyboardType.Decimal)
                        Text("%", fontSize = 18.sp, color = colores.tinta)
                    }
                    if (ganancia == null) Nota("Ese porcentaje no se puede: escribí un número, por ejemplo 30.", ROJO_ERROR)
                    else {
                        if (sinCosto > 0) Nota((if (sinCosto == 1) "De 1 producto no se sabe el costo." else "De $sinCosto productos no se sabe el costo.") +
                            " Escribí arriba cuánto le sumás en general a lo que te cuesta (por ejemplo, 30) y aparece la oferta.")
                        if (lista.any { it.costoEstimado }) Nota("Los costos «aprox.» salen de ese porcentaje, porque esos productos no tienen cargado el suyo.")
                        if (lista.any { it.oferta > 0 }) Nota("Para hacer la oferta, corregí el precio al cargar la venta: así el del producto queda como está.")
                    }
                    if (lista.isEmpty()) TextoVacio("Nada de lo que tiene cargado el vencimiento vence en ese tiempo.")
                    else Text(textoRescate(lista), Modifier.padding(vertical = 4.dp), fontWeight = FontWeight.Bold, color = colores.tinta)
                }
            }
            items(lista, key = { it.productoId }) { TarjetaVence(it) { alEditar(it.productoId) } }
        }
    }
}

@Composable
private fun Nota(texto: String, color: Color = colores.tintaSecundaria) = Text(texto, fontSize = 13.sp, color = color)

@Composable
private fun TarjetaVence(p: ProductoPorVencer, alTocar: () -> Unit) {
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(colores.superficie)
        .border(1.dp, colores.borde, RoundedCornerShape(8.dp)).clickable(onClick = alTocar).padding(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Text(p.nombre + (if (p.presentacion.isNotEmpty()) " · ${p.presentacion}" else ""), fontWeight = FontWeight.Bold, color = colores.tinta,
            maxLines = 2, overflow = TextOverflow.Ellipsis)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(textoVence(p), Modifier.weight(1f), fontSize = 13.sp,
                color = if (p.dias < 0) ROJO_ERROR else if (p.dias <= 7) Color(0xFFB07800) else colores.tintaSecundaria)
            Text((if (p.quedan == 1) "Queda 1" else "Quedan ${p.quedan}") +
                (if (p.dias < 0 || p.sobran == 0) "" else if (p.sobran == 1) ", sobraría 1" else ", sobrarían ${p.sobran}"),
                fontSize = 13.sp, color = colores.tintaSecundaria, textAlign = TextAlign.End)
        }
        if (p.precio > 0) Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Precio " + formatearPrecio(p.precio) +
                (if (p.costo > 0) " · costo " + textoCosto(p).replace("$ ", "$\u00A0") else ""),
                Modifier.weight(1f), fontSize = 13.sp, color = colores.tintaSecundaria)
            if (p.enJuego > 0) Text((if (p.dias < 0) "Valían " else "En juego ") + formatearPrecio(p.enJuego), fontSize = 13.sp, color = colores.tintaSecundaria,
                textAlign = TextAlign.End)
        }
        if (p.dias >= 0) Text((if (p.oferta > 0) "Ofrecelo a " else "") + textoOferta(p), fontSize = if (p.oferta > 0) 16.sp else 13.sp,
            fontWeight = if (p.oferta > 0) FontWeight.Bold else FontWeight.Normal, color = if (p.oferta > 0) colores.tinta else colores.tintaApagada)
    }
}
