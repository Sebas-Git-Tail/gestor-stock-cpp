// Columnas: agregar, renombrar, cambiar el tipo, mostrar u ocultar, ordenar y eliminar.
package ar.gestorstock.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.nucleo.Columna
import ar.gestorstock.app.nucleo.TipoColumna
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

private val TIPOS = listOf("Texto", "Número", "Fecha")

private fun indiceTipo(t: TipoColumna) = when (t) { TipoColumna.Numero -> 1; TipoColumna.Fecha -> 2; else -> 0 }

@Composable
fun PantallaColumnas(c: Controlador, alVolver: () -> Unit) {
    var elegida by remember { mutableStateOf<Columna?>(null) }    // la que se tocó (abre el menú)
    var menu by remember { mutableStateOf(false) }
    var dialogo by remember { mutableStateOf("") }                // "agregar", "renombrar", "tipo", "eliminar", "restaurar"
    var nombre by remember { mutableStateOf("") }
    var tipo by remember { mutableIntStateOf(0) }

    fun mostrar(error: String) { if (error.isNotEmpty()) c.avisar(error) }

    Pagina("Columnas de la tabla", alVolver) {
        Text("El tilde es «se ve en la lista». Tocá una columna para renombrarla, cambiarle el tipo o eliminarla. " +
            "Nombre, Precios y Cantidad no se pueden eliminar.", Modifier.padding(12.dp), fontSize = 12.sp, color = colores.tintaApagada)
        val cols = c.columnas
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            itemsIndexed(cols, key = { _, col -> col.id }) { i, col ->
                Box {
                    Row(
                        Modifier.fillMaxWidth().clickable { elegida = col; menu = true }.padding(horizontal = 6.dp, vertical = 2.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Checkbox(col.visible, { v -> mostrar(c.mostrarColumna(col.id, v)) },
                            colors = CheckboxDefaults.colors(checkedColor = colores.acento))
                        Column(Modifier.weight(1f)) {
                            Text(col.nombre, fontSize = 15.sp, color = colores.tinta, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(if (col.propia) col.tipo.nombre else "del programa", fontSize = 12.sp, color = colores.tintaApagada)
                        }
                        TextButton({ mostrar(c.moverColumna(col.id, -1)) }, enabled = i > 0,
                            colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text("Subir") }
                        TextButton({ mostrar(c.moverColumna(col.id, 1)) }, enabled = i < cols.size - 1,
                            colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text("Bajar") }
                    }
                    DropdownMenu(menu && elegida?.id == col.id, { menu = false }, containerColor = colores.superficie) {
                        DropdownMenuItem({ Text("Renombrar") }, {
                            menu = false; nombre = col.nombre; dialogo = "renombrar"
                        })
                        DropdownMenuItem({ Text("Cambiar tipo") }, {
                            menu = false; tipo = indiceTipo(col.tipo); dialogo = "tipo"
                        }, enabled = col.propia)
                        DropdownMenuItem({ Text(if (col.propia) "Eliminar" else "Quitar") }, {
                            menu = false; dialogo = "eliminar"
                        }, enabled = !col.esencial)
                    }
                }
            }
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (c.columnasQuitadas.isNotEmpty()) BotonClaro("Volver a poner…", Modifier.weight(1f)) { dialogo = "restaurar" }
            Button({ nombre = ""; tipo = 0; dialogo = "agregar" }, Modifier.weight(1f).height(48.dp),
                colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) { Text("+ Agregar columna") }
        }
    }

    val col = elegida
    when (dialogo) {
        "agregar", "renombrar" -> {
            val agregando = dialogo == "agregar"
            Dialogo(if (agregando) "Columna nueva" else "Renombrar «${col?.nombre}»", aceptar = "Aceptar", cancelar = "Cancelar",
                alAceptar = {
                    dialogo = ""
                    mostrar(if (agregando) c.agregarColumna(nombre, tipo) else c.renombrarColumna(col?.id ?: 0, nombre))
                }, alCancelar = { dialogo = "" }) {
                val foco = remember { FocusRequester() }
                CampoTexto(nombre, { nombre = it }, Modifier.fillMaxWidth(), ayuda = "Nombre", foco = foco)
                LaunchedEffect(Unit) { foco.requestFocus() }
                if (agregando) Combo(TIPOS, tipo, { tipo = it }, Modifier.fillMaxWidth())
            }
        }
        "tipo" -> Dialogo("Tipo de «${col?.nombre}»", aceptar = "Aceptar", cancelar = "Cancelar",
            alAceptar = { dialogo = ""; mostrar(c.cambiarTipoColumna(col?.id ?: 0, tipo)) }, alCancelar = { dialogo = "" }) {
            Combo(TIPOS, tipo, { tipo = it }, Modifier.fillMaxWidth())
        }
        "eliminar" -> if (col != null) Dialogo(
            if (col.propia) "¿Eliminar «${col.nombre}»?" else "¿Quitar «${col.nombre}»?",
            if (col.propia) "Se borra también lo que cargaste en ella en todos los productos. No se puede deshacer."
            else "No se pierde nada: lo cargado queda guardado y se recupera con «Volver a poner».",
            colorAceptar = colores.rojo,
            alAceptar = { dialogo = ""; mostrar(c.eliminarColumna(col.id)) }, alCancelar = { dialogo = "" })
        "restaurar" -> Dialogo("Volver a poner", aceptar = "Cancelar", cancelar = null,
            alAceptar = { dialogo = "" }, alCancelar = { dialogo = "" }) {
            for (q in c.columnasQuitadas) {
                BotonClaro(q.nombre, Modifier.fillMaxWidth()) { dialogo = ""; mostrar(c.restaurarColumna(q.id)) }
            }
        }
    }
}
