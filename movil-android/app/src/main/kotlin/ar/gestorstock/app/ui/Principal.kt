// La pantalla de entrada: buscador arriba, avisos, la lista de productos y los botones Compra / Venta / + Producto.
package ar.gestorstock.app.ui

import android.app.Activity
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Inventory2
import androidx.compose.material.icons.filled.Menu
import androidx.compose.material.icons.filled.QrCodeScanner
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Sync
import androidx.compose.material.icons.filled.WarningAmber
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.Escaner
import ar.gestorstock.app.FilaProducto
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

/** Fondo de un renglón según su estado (3 vencido, 2 por vencer, 1 stock bajo), como en QML. */
@Composable
fun fondoEstado(estado: Int): Color {
    val o = colores.oscuro
    return when (estado) {
        3 -> if (o) Color(0xFF6B2A2A) else Color(0xFFF08080)
        2 -> if (o) Color(0xFF5A4D10) else Color(0xFFFFF1AA)
        1 -> if (o) Color(0xFF4A2A2A) else Color(0xFFFFD6D6)
        else -> Color.Transparent
    }
}

@Composable
fun PantallaPrincipal(c: Controlador, puntoMenu: Boolean, alAbrirMenu: () -> Unit, alAbrir: (String) -> Unit,
                      alEditar: (Long, String) -> Unit) {
    val actividad = LocalContext.current as Activity
    var codigoNuevo by remember { mutableStateOf("") }

    // Código de barras leído: se busca; si ningún producto lo tiene, se ofrece crearlo con el código ya puesto
    fun escanear() = Escaner.escanear(actividad, { codigo ->
        if (c.idPorCodigo(codigo) == 0L && c.buscarProductos(codigo).isEmpty()) codigoNuevo = codigo
        else c.fijarBusqueda(codigo)
    }, c::avisar)

    Column(Modifier.fillMaxSize().imePadding()) {
        // ---- barra con el buscador
        Row(
            Modifier.fillMaxWidth().background(colores.barra).statusBarsPadding().height(60.dp).padding(horizontal = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box {
                IconoBarra(Icons.Filled.Menu, "Menú", alTocar = alAbrirMenu)
                if (puntoMenu)
                    Box(Modifier.align(Alignment.TopEnd).padding(top = 10.dp, end = 10.dp).size(9.dp).clip(CircleShape)
                        .background(Color(0xFFFF9800)))
            }
            CampoBusqueda(c.busqueda, c::fijarBusqueda, Modifier.weight(1f))
            IconoBarra(Icons.Filled.QrCodeScanner, "Buscar con el código de barras") { escanear() }
            if (c.pcEmparejada) {
                if (c.sincronizando)
                    Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                        CircularProgressIndicator(Modifier.size(22.dp), color = Color.White, strokeWidth = 2.dp)
                    }
                else IconoBarra(Icons.Filled.Sync, "Sincronizar con la PC") { c.sincronizar() }
            }
        }

        Text(c.resumen, Modifier.padding(10.dp), color = colores.tintaSecundaria, fontSize = 13.sp)
        // Avisos: poco stock, vencidos o por vencer (tocar abre la lista)
        if (c.resumenAlertas.isNotEmpty()) {
            Row(
                Modifier.fillMaxWidth().background(fondoEstado(2)).clickable { alAbrir("avisos") }.padding(horizontal = 16.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Icon(Icons.Filled.WarningAmber, null, tint = colores.tinta)
                Text(c.resumenAlertas + " · Ver", color = colores.tinta)
            }
        }

        Box(Modifier.weight(1f).fillMaxWidth()) {
            if (c.productos.isEmpty()) {
                val buscando = c.busqueda.isNotEmpty()
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    EstadoVacio(
                        if (buscando) Icons.Filled.Search else Icons.Filled.Inventory2,
                        if (buscando) "No hay productos que coincidan" else "Todavía no hay productos",
                        if (buscando) "Probá con otra palabra, un código o un precio."
                        else "Agregá el primero o sincronizá con la PC para traer la lista.",
                        if (buscando) "Limpiar la búsqueda" else "Agregar un producto",
                    ) { if (buscando) c.fijarBusqueda("") else alEditar(0, "") }
                }
            } else {
                LazyColumn(Modifier.fillMaxSize()) {
                    items(c.productos, key = { it.id }) { p -> RenglonProducto(c, p) { alEditar(p.id, "") } }
                }
            }
        }

        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            BotonClaro("Compra", Modifier.weight(1f)) { alAbrir("compra") }
            BotonClaro("Venta", Modifier.weight(1f)) { alAbrir("venta") }
            Button({ alEditar(0, "") }, Modifier.weight(1f).height(48.dp), shape = RoundedCornerShape(10.dp),
                colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) { Text("+ Producto") }
        }
    }

    if (codigoNuevo.isNotEmpty()) {
        DialogoCodigoNuevo(codigoNuevo, alCrear = {
            val codigo = codigoNuevo
            codigoNuevo = ""
            c.fijarBusqueda("")
            alEditar(0, codigo)
        }, alCancelar = { codigoNuevo = "" })
    }
}

/** «Ningún producto tiene el código …»: crear uno con ese código. */
@Composable
fun DialogoCodigoNuevo(codigo: String, alCrear: () -> Unit, alCancelar: () -> Unit) {
    Dialogo("Código nuevo", "Ningún producto tiene el código $codigo.", aceptar = "Crear producto con este código",
        cancelar = "Cancelar", colorAceptar = colores.azul, alAceptar = alCrear, alCancelar = alCancelar)
}

/** Botón común (no destacado). */
@Composable
fun BotonClaro(texto: String, modifier: Modifier = Modifier, habilitado: Boolean = true, tamano: Int = 14, alTocar: () -> Unit) {
    FilledTonalButton(alTocar, modifier.height(48.dp), enabled = habilitado, shape = RoundedCornerShape(10.dp),
        colors = ButtonDefaults.filledTonalButtonColors(containerColor = colores.acentoSuave, contentColor = colores.azul),
        contentPadding = PaddingValues(horizontal = 12.dp)) {
        Text(texto, fontSize = tamano.sp)
    }
}

@Composable
private fun CampoBusqueda(valor: String, alCambiar: (String) -> Unit, modifier: Modifier) {
    TextField(
        valor, alCambiar, modifier,
        placeholder = { Text("Buscar nombre, código o precio…", color = Color(0xFFC8E6C9), maxLines = 1, overflow = TextOverflow.Ellipsis) },
        singleLine = true,
        trailingIcon = if (valor.isNotEmpty()) ({
            IconButton({ alCambiar("") }) { Icon(Icons.Filled.Close, "Limpiar la búsqueda", tint = Color.White) }
        }) else null,
        keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.None, autoCorrectEnabled = false,
            imeAction = ImeAction.Search),
        colors = TextFieldDefaults.colors(
            focusedContainerColor = Color.Transparent, unfocusedContainerColor = Color.Transparent,
            focusedTextColor = Color.White, unfocusedTextColor = Color.White, cursorColor = Color.White,
            focusedIndicatorColor = Color.White, unfocusedIndicatorColor = Color.White.copy(alpha = 0.6f),
        ),
    )
}

@Composable
private fun RenglonProducto(c: Controlador, p: FilaProducto, alTocar: () -> Unit) {
    Column(Modifier.fillMaxWidth().background(fondoEstado(p.estado)).clickable(onClick = alTocar)) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(p.nombre, fontSize = 16.sp, fontWeight = FontWeight.Bold, color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (p.precios.isNotEmpty())
                    Text(p.precios, fontSize = 13.sp, color = colores.tintaSecundaria, maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (p.detalle.isNotEmpty())
                    Text(p.detalle, fontSize = 12.sp, color = colores.tintaApagada)
            }
            // De este lado, para que los nombres queden parejos aunque algunos no tengan foto
            if (p.foto != 0L) MiniaturaProducto(c, p)
            Text(p.cantidad.toString(), Modifier.widthIn(min = 42.dp), fontSize = 24.sp, fontWeight = FontWeight.Bold,
                color = colores.tinta, textAlign = TextAlign.End)
        }
        Box(Modifier.fillMaxWidth().height(1.dp).background(colores.borde))
    }
}
