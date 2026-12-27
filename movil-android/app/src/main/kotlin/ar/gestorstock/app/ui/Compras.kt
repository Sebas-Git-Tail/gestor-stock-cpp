// Qué comprar: qué conviene pedirle a cada proveedor según lo que se vende y lo que queda. Las cantidades se pueden
// corregir, y el pedido se manda por WhatsApp (o lo que se elija) o se copia. No anota nada: cuando llega la mercadería
// se carga la compra como siempre. Lo mismo que el botón «Qué comprar» de la PC.
package ar.gestorstock.app.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.os.Build
import androidx.compose.foundation.background
import androidx.compose.foundation.border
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.nucleo.ProductoAPedir
import ar.gestorstock.app.nucleo.textoPedido
import ar.gestorstock.app.nucleo.textoRitmo
import com.sebastian.comun.ui.colores

class EstadoCompras(semanas: Int) {
    var semanas by mutableIntStateOf(semanas)
    var proveedor by mutableStateOf<String?>(null)                    // null = todavía no se eligió: el primero
    val corregidas = mutableStateMapOf<Long, Int>()                   // producto -> cantidad escrita a mano
}

private val PLAZOS = listOf(1 to "1 semana", 2 to "2 semanas", 4 to "1 mes", 8 to "2 meses")
private const val MAXIMO = 99999

@Composable
fun PantallaCompras(c: Controlador, e: EstadoCompras, alVolver: () -> Unit) {
    val contexto = LocalContext.current
    val productos = remember(e.semanas, c.revision) { c.queComprar(e.semanas) }
    val porProveedor = remember(productos) { productos.groupBy { it.proveedor } }      // ya vienen ordenados
    val proveedores = porProveedor.keys.toList()
    val elegido = e.proveedor.takeIf { it in porProveedor } ?: proveedores.firstOrNull()
    val lista = porProveedor[elegido] ?: emptyList()
    fun cantidad(p: ProductoAPedir) = e.corregidas[p.productoId] ?: p.pedir
    val pedido = textoPedido(lista.map { it.nombre to cantidad(it) })

    Pagina("Qué comprar", alVolver) {
        Column(Modifier.fillMaxWidth().padding(start = 12.dp, end = 12.dp, top = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Combo(PLAZOS.map { "Que alcance para " + it.second }, PLAZOS.indexOfFirst { it.first == e.semanas }, { i ->
                e.semanas = PLAZOS[i].first
                c.semanasPedido = e.semanas
            }, Modifier.fillMaxWidth())
            if (lista.isNotEmpty()) {
                Combo(proveedores.map { p -> p.ifEmpty { "Sin proveedor" } + " (${porProveedor.getValue(p).count { cantidad(it) > 0 }})" },
                    proveedores.indexOf(elegido), { e.proveedor = proveedores[it] }, Modifier.fillMaxWidth())
                Text("Sale de lo que se vendió en las últimas 8 semanas y de lo que queda.", fontSize = 12.sp, color = colores.tintaApagada)
            }
        }
        if (lista.isEmpty()) {
            TextoVacio("Por ahora no hace falta pedir nada: con lo que hay alcanza para " +
                "${PLAZOS.first { it.first == e.semanas }.second}, según lo que se vendió en las últimas 8 semanas.")
            return@Pagina
        }
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), contentPadding = PaddingValues(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            items(lista, key = { it.productoId }) { p ->
                TarjetaPedir(p, cantidad(p)) { e.corregidas[p.productoId] = it.coerceIn(0, MAXIMO) }
            }
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 12.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            BotonClaro("Copiar", Modifier.weight(1f), habilitado = pedido.isNotEmpty()) {
                contexto.getSystemService(ClipboardManager::class.java)?.setPrimaryClip(ClipData.newPlainText("Pedido", pedido))
                if (Build.VERSION.SDK_INT < 33) c.avisar("Pedido copiado")        // desde Android 13 lo muestra el sistema
            }
            Button({
                val mandar = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, pedido)
                contexto.startActivity(Intent.createChooser(mandar, "Mandar el pedido"))
            }, Modifier.weight(2f).height(48.dp), enabled = pedido.isNotEmpty(), shape = RoundedCornerShape(10.dp),
                colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) { Text("Mandar el pedido") }
        }
    }
}

@Composable
private fun TarjetaPedir(p: ProductoAPedir, cantidad: Int, alCambiar: (Int) -> Unit) {
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(colores.superficie)
        .border(1.dp, colores.borde, RoundedCornerShape(8.dp)).padding(10.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(p.nombre + (if (p.otroProveedor.isNotEmpty()) "  (o ${p.otroProveedor})" else ""), fontWeight = FontWeight.Bold, color = if (cantidad > 0) colores.tinta else colores.tintaApagada,
            maxLines = 2, overflow = TextOverflow.Ellipsis)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(if (p.vendidas > 0) "Se vende ${textoRitmo(p.vendidas, p.dias)}" else "Sin ventas", fontSize = 13.sp, color = colores.tintaSecundaria)
                Text((if (p.quedan == 0) "No queda" else if (p.quedan == 1) "Queda 1" else "Quedan ${p.quedan}") +
                    (if (p.minimo > 0) " (mínimo ${p.minimo})" else ""), fontSize = 13.sp, color = if (p.quedan == 0) ROJO_ERROR else colores.tintaSecundaria)
            }
            BotonClaro("−", Modifier.width(48.dp), habilitado = cantidad > 0, tamano = 20) { alCambiar(cantidad - 1) }
            CampoTexto(if (cantidad == 0) "" else cantidad.toString(), { t -> alCambiar(t.filter { it in '0'..'9' }.take(5).toIntOrNull() ?: 0) },
                Modifier.width(84.dp).padding(horizontal = 6.dp), ayuda = "0", teclado = KeyboardType.Number, centrado = true)
            BotonClaro("+", Modifier.width(48.dp), habilitado = cantidad < MAXIMO, tamano = 20) { alCambiar(cantidad + 1) }
        }
    }
}
