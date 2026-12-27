// Cierre de caja: cuánto efectivo tendría que haber según lo cobrado, cuánto hay y la diferencia. Abajo, los cierres
// anteriores. Lo que queda en la caja es con lo que empieza el siguiente. Lo mismo que el botón «Cierre de caja» de la PC.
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
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.LifecycleResumeEffect
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.fechaHoraCorta
import ar.gestorstock.app.nucleo.*
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

/** [ahora]: hasta cuándo se cuenta. Se corre al volver a la app, al llegar algo de la PC y al cerrar la caja. */
class EstadoCaja(ahora: String) {
    var hasta by mutableStateOf(ahora)
    var desde by mutableStateOf<String?>(null)                // null = desde donde conviene (inicioDeCaja)
    var inicial by mutableStateOf<String?>(null)              // null = no se tocó: lo que quedó en el último cierre
    var salidas by mutableStateOf("")
    var contado by mutableStateOf("")
    var queda by mutableStateOf<String?>(null)                // null = no se tocó: se deja lo mismo que había al empezar
    var nota by mutableStateOf("")
    var abierto by mutableLongStateOf(-1L)                    // id del que muestra el detalle

    fun empezarOtro(ahora: String) {
        hasta = ahora
        desde = null
        inicial = null
        salidas = ""
        contado = ""
        queda = null
        nota = ""
    }
}

/** Lo escrito en un campo de plata: vacío es 0; null si no es un número. */
private fun plata(texto: String): Double? {
    val t = texto.replace("$", "").trim()
    return if (t.isEmpty()) 0.0 else parsearPrecio(t)?.takeIf { it <= 1e9 }
}

/** Para poner un importe en un campo: sin puntos de miles, así se puede corregir. */
private fun paraEscribir(valor: Double): String = when {
    valor <= 0 -> ""
    valor == Math.floor(valor) -> valor.toLong().toString()
    else -> String.format(java.util.Locale.ROOT, "%.2f", valor).replace('.', ',')
}

@Composable
private fun colorDiferencia(diferencia: Double) =
    if (diferencia == 0.0) colores.verde else if (diferencia < 0) ROJO_ERROR else colores.naranja

@Composable
fun PantallaCaja(c: Controlador, e: EstadoCaja, alVolver: () -> Unit) {
    LifecycleResumeEffect(c.revision) {
        e.hasta = c.ahora()
        onPauseOrDispose {}
    }
    val cierres = remember(c.revision) { c.cierresDeCaja() }
    val ultimo = cierres.firstOrNull() ?: CierreCaja()
    // Desde cuándo contar: el último cierre, o solo lo de hoy si el último no fue hoy
    val hoy = e.hasta.take(10)
    val opciones = buildList {
        if (ultimo.id != 0L) add(ultimo.fecha to "Desde el último cierre (${fechaHoraCorta(ultimo.fecha)})")
        if (ultimo.fecha.take(10) != hoy) add(hoy + "T00:00:00" to "Desde hoy a la mañana")
    }
    val desde = e.desde.takeIf { d -> opciones.any { it.first == d } } ?: inicioDeCaja(ultimo.fecha, e.hasta)
    val m = remember(desde, e.hasta, c.revision) { c.movimientoCaja(desde, e.hasta) }

    val textoInicial = e.inicial ?: paraEscribir(ultimo.queda)
    val inicial = plata(textoInicial)
    val salidas = plata(e.salidas)
    val contado = plata(e.contado)
    val conto = e.contado.isNotBlank()                        // 0 también es una respuesta
    val textoQueda = e.queda ?: if (conto && contado != null && inicial != null) paraEscribir(minOf(inicial, contado)) else ""
    val queda = plata(textoQueda)
    val cuenta = CierreCaja(desde = desde, fecha = e.hasta, inicial = inicial ?: 0.0, efectivo = m.efectivo, salidas = salidas ?: 0.0,
        contado = contado ?: 0.0, queda = queda ?: 0.0, nota = e.nota)
    val error = when {
        inicial == null || salidas == null || contado == null || queda == null -> "Hay un importe mal escrito."
        conto && queda > contado -> "No puede quedar más de lo que hay."
        else -> ""
    }
    var aBorrar by remember { mutableStateOf<CierreCaja?>(null) }

    Pagina("Cierre de caja", alVolver) {
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), contentPadding = WindowInsets.navigationBars.asPaddingValues()) {
            item(key = "cuenta") {
                Column(Modifier.fillMaxWidth().padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Combo(opciones.map { it.second }, opciones.indexOfFirst { it.first == desde }, { e.desde = opciones[it].first }, Modifier.fillMaxWidth())
                    RenglonPlata("Había al empezar", textoInicial) { e.inicial = it }
                    Renglon("Se cobró en efectivo (" + (if (m.ventas == 1) "1 venta" else "${m.ventas} ventas") + ")", "+ " + formatearPrecio(m.cobrado))
                    if (m.devoluciones > 0)
                        Renglon("Se devolvió (" + (if (m.devoluciones == 1) "1 venta anulada" else "${m.devoluciones} ventas anuladas") + ")",
                            "− " + formatearPrecio(m.devuelto))
                    RenglonPlata("Salió de la caja", e.salidas, "Pagos a proveedores, retiros…") { e.salidas = it }
                    Renglon("Tendría que haber", if (inicial != null && salidas != null) formatearPrecio(cuenta.esperado) else "—", fuerte = true)
                    Box(Modifier.fillMaxWidth().height(1.dp).background(colores.borde))
                    RenglonPlata("¿Cuánto hay?", e.contado, "Con el cambio incluido", fuerte = true) { e.contado = it }
                    if (error.isNotEmpty() || conto)
                        Text(error.ifEmpty { textoDiferencia(cuenta.diferencia) }, Modifier.fillMaxWidth(), textAlign = TextAlign.End,
                            fontSize = 18.sp, fontWeight = FontWeight.Bold,
                            color = if (error.isNotEmpty()) ROJO_ERROR else colorDiferencia(cuenta.diferencia))
                    RenglonPlata("Queda en la caja", textoQueda, "Para empezar la próxima vez") { e.queda = it }
                    CampoTexto(e.nota, { e.nota = it }, Modifier.fillMaxWidth(), ayuda = "Nota (opcional)")
                    if (m.ventasSinMedio > 0)
                        Text(if (m.ventasSinMedio == 1) "Hay 1 venta sin medio de pago, por ${formatearPrecio(m.sinMedio)}: no está contada."
                            else "Hay ${m.ventasSinMedio} ventas sin medio de pago, por ${formatearPrecio(m.sinMedio)}: no están contadas.",
                            fontSize = 13.sp, color = colores.naranja)
                    Button({
                        val ahora = c.ahora()
                        val cambio = c.movimientoCaja(desde, ahora).efectivo != m.efectivo
                        val err = if (cambio) "Cambiaron las ventas: mirá de nuevo la diferencia" else c.cerrarCaja(cuenta.copy(fecha = ahora))
                        if (cambio) e.hasta = ahora
                        if (err.isEmpty()) {
                            c.avisar("Caja cerrada. ${textoDiferencia(cuenta.diferencia)}.")
                            e.empezarOtro(c.ahora())
                        } else c.avisar(err)
                    }, Modifier.fillMaxWidth().height(48.dp), enabled = conto && error.isEmpty(), shape = RoundedCornerShape(10.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) { Text("Cerrar la caja") }
                    Text(if (cierres.isEmpty()) "Todavía no hay cierres: el primero va a aparecer acá." else "Cierres anteriores",
                        Modifier.padding(top = 12.dp), fontWeight = if (cierres.isEmpty()) FontWeight.Normal else FontWeight.Bold,
                        color = if (cierres.isEmpty()) colores.tintaApagada else colores.tinta)
                }
            }
            items(cierres, key = { it.id }) { x ->
                CierreAnterior(x, e.abierto == x.id, { e.abierto = if (e.abierto == x.id) -1 else x.id }) { aBorrar = x }
            }
        }
    }

    aBorrar?.let { x ->
        Dialogo("¿Borrar el cierre?", "El del ${fechaHoraCorta(x.fecha)}. Las ventas no cambian. Si era el último, se vuelve a contar " +
            "desde el anterior. No se puede deshacer.", colorAceptar = colores.rojo,
            alAceptar = {
                aBorrar = null
                c.avisar(c.borrarCierre(x.id).ifEmpty { "Cierre borrado" })
            }, alCancelar = { aBorrar = null })
    }
}

@Composable
private fun Renglon(texto: String, valor: String, fuerte: Boolean = false) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(texto, Modifier.weight(1f), fontWeight = if (fuerte) FontWeight.Bold else FontWeight.Normal, color = colores.tinta)
        Text(valor, Modifier.padding(start = 8.dp), fontSize = if (fuerte) 18.sp else 16.sp,
            fontWeight = if (fuerte) FontWeight.Bold else FontWeight.Normal, color = colores.tinta)
    }
}

@Composable
private fun RenglonPlata(texto: String, valor: String, aclaracion: String = "", fuerte: Boolean = false, alCambiar: (String) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(texto, fontWeight = if (fuerte) FontWeight.Bold else FontWeight.Normal, color = colores.tinta)
            if (aclaracion.isNotEmpty()) Text(aclaracion, fontSize = 12.sp, color = colores.tintaApagada)
        }
        CampoTexto(valor, alCambiar, Modifier.padding(start = 8.dp).width(150.dp), ayuda = "$ 0", teclado = KeyboardType.Decimal)
    }
}

@Composable
private fun CierreAnterior(x: CierreCaja, abierto: Boolean, alTocar: () -> Unit, alBorrar: () -> Unit) {
    Column(Modifier.fillMaxWidth().clickable(onClick = alTocar)) {
        Column(Modifier.padding(horizontal = 16.dp, vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(fechaHoraCorta(x.fecha), Modifier.weight(1f), color = colores.tinta)
                Text(textoDiferencia(x.diferencia), Modifier.padding(start = 8.dp), fontWeight = FontWeight.Bold, color = colorDiferencia(x.diferencia))
            }
            Text("Tenía que haber ${formatearPrecio(x.esperado)} · Había ${formatearPrecio(x.contado)}", fontSize = 13.sp, color = colores.tintaSecundaria)
            if (x.nota.isNotEmpty()) Text(x.nota, fontSize = 13.sp, color = colores.tintaSecundaria)
            if (x.efectivoAhora != x.efectivo)                // el otro equipo tenía ventas sin sincronizar
                Text("Después cambiaron las ventas de ese día. Ahora da: " + textoDiferencia(x.copy(efectivo = x.efectivoAhora).diferencia).lowercase().replace("$ ", "$\u00A0"),
                    fontSize = 13.sp, color = colores.naranja)
            if (abierto) {
                for ((que, cuanto) in listOf("Había al empezar" to x.inicial, "Se cobró en efectivo" to x.efectivo,
                        "Salió de la caja" to x.salidas, "Quedó en la caja" to x.queda))
                    Row(Modifier.padding(start = 12.dp)) {
                        Text(que, Modifier.weight(1f), fontSize = 13.sp, color = colores.tinta)
                        Text(formatearPrecio(cuanto), fontSize = 13.sp, color = colores.tinta)
                    }
            }
        }
        if (abierto) TextButton(alBorrar, Modifier.padding(start = 6.dp), colors = ButtonDefaults.textButtonColors(contentColor = ROJO_ERROR)) {
            Text("Borrar el cierre")
        }
        Box(Modifier.fillMaxWidth().height(1.dp).background(colores.borde))
    }
}
