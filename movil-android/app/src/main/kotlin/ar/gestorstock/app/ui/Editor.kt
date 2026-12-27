// Alta y edición de un producto: un campo por cada columna que esté puesta (más los precios).
package ar.gestorstock.app.ui

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.Formulario
import ar.gestorstock.app.FotoNueva
import ar.gestorstock.app.nucleo.*
import com.sebastian.comun.ui.Dialogo
import com.sebastian.comun.ui.colores

/** El texto del campo de una columna del programa (las propias van en extra). */
private fun Formulario.valor(clave: String): String = when (clave) {
    CLAVE_CODIGO -> codigo
    CLAVE_NOMBRE -> nombre
    CLAVE_CATEGORIA -> categoria
    CLAVE_PROVEEDOR -> proveedor
    CLAVE_CANTIDAD -> cantidad
    CLAVE_MEDIDA -> medidaBolsa
    CLAVE_VENCIMIENTO -> vencimiento
    CLAVE_STOCK_MIN -> stockMinimo
    CLAVE_NOTAS -> notas
    else -> ""
}

private fun Formulario.con(clave: String, v: String): Formulario = when (clave) {
    CLAVE_CODIGO -> copy(codigo = v)
    CLAVE_NOMBRE -> copy(nombre = v)
    CLAVE_CATEGORIA -> copy(categoria = v)
    CLAVE_PROVEEDOR -> copy(proveedor = v)
    CLAVE_CANTIDAD -> copy(cantidad = v)
    CLAVE_MEDIDA -> copy(medidaBolsa = v)
    CLAVE_VENCIMIENTO -> copy(vencimiento = v)
    CLAVE_STOCK_MIN -> copy(stockMinimo = v)
    CLAVE_NOTAS -> copy(notas = v)
    else -> this
}

@Composable
fun PantallaEditor(c: Controlador, id: Long, codigoInicial: String, alVolver: () -> Unit) {
    val nuevo = id == 0L
    val inicial = remember(id) { c.formulario(id) }
    if (inicial == null) {                     // se borró mientras tanto (p. ej. desde la PC)
        LaunchedEffect(Unit) { alVolver() }
        return
    }
    // Producto nuevo desde un código escaneado que no existía: el código ya puesto
    var f by remember(id) { mutableStateOf(if (nuevo && codigoInicial.isNotEmpty()) inicial.copy(codigo = codigoInicial) else inicial) }
    var error by remember { mutableStateOf("") }
    var confirmar by remember { mutableStateOf(false) }
    var fotoNueva by remember(id) { mutableStateOf<FotoNueva?>(null) }          // null = no se tocó
    var achicando by remember { mutableStateOf(false) }
    val fotoGuardada = remember(id, c.revision) { if (nuevo) null else c.foto(id) }

    fun guardar() {
        val e = c.guardarProducto(f, fotoNueva)
        if (e.isEmpty()) alVolver() else error = e
    }

    Pagina(if (nuevo) "Producto nuevo" else "Editar producto", alVolver, acciones = {
        if (!nuevo) BotonBarra("Eliminar") { confirmar = true }
    }) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).navigationBarsPadding().padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)) {
            val nueva = fotoNueva
            FotoEditor(c, if (nueva != null) nueva.jpg else fotoGuardada, achicando, { achicando = it }) { fotoNueva = FotoNueva(it) }
            for (col in c.columnas) {
                if (col.clave == CLAVE_PRECIOS) continue
                val sufijo = when {
                    col.propia && col.tipo == TipoColumna.Numero -> " (número)"
                    col.propia && col.tipo == TipoColumna.Fecha -> " (fecha)"
                    col.clave == CLAVE_VENCIMIENTO -> " (dd/mm/aaaa)"
                    else -> ""
                }
                val teclado = when {
                    col.propia && col.tipo == TipoColumna.Numero -> KeyboardType.Decimal
                    col.clave == CLAVE_CANTIDAD || col.clave == CLAVE_STOCK_MIN -> KeyboardType.Number
                    col.clave == CLAVE_CODIGO -> KeyboardType.Ascii
                    else -> KeyboardType.Text
                }
                Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(col.nombre + sufijo, color = colores.tintaSecundaria)
                    val valor = if (col.propia) f.extra[col.uuid] ?: "" else f.valor(col.clave)
                    CampoTexto(valor, { v ->
                        f = if (col.propia) f.copy(extra = f.extra + (col.uuid to v)) else f.con(col.clave, v)
                    }, Modifier.fillMaxWidth(), teclado = teclado, lineas = if (col.clave == CLAVE_NOTAS) 2 else 1)
                }
            }

            // Precios: una fila por presentación
            Text("Precios", color = colores.tintaSecundaria)
            f.precios.forEachIndexed { i, (presentacion, precio) ->
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    CampoTexto(presentacion, { v -> f = f.copy(precios = f.precios.toMutableList().also { it[i] = v to it[i].second }) },
                        Modifier.weight(1f), ayuda = "Presentación (500 g)")
                    CampoTexto(precio, { v -> f = f.copy(precios = f.precios.toMutableList().also { it[i] = it[i].first to v }) },
                        Modifier.width(120.dp), ayuda = "Precio", teclado = KeyboardType.Decimal)
                    IconButton({ f = f.copy(precios = f.precios.toMutableList().also { it.removeAt(i) }) }) {
                        Icon(Icons.Filled.Close, "Quitar precio", tint = colores.tintaSecundaria)
                    }
                }
            }
            TextButton({ f = f.copy(precios = f.precios + ("" to "")) },
                colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text("+ Agregar precio") }

            if (error.isNotEmpty()) Text(error, color = ROJO_ERROR)
            Button(::guardar, Modifier.fillMaxWidth().height(48.dp), enabled = !achicando,
                colors = ButtonDefaults.buttonColors(containerColor = colores.acento, contentColor = Color.White)) { Text("Guardar") }
        }
    }

    if (confirmar) {
        Dialogo("¿Eliminar este producto?", alAceptar = {
            confirmar = false
            val e = c.eliminarProducto(id)
            if (e.isEmpty()) { c.avisarEliminado(inicial.nombre); alVolver() } else error = e
        }, alCancelar = { confirmar = false }, colorAceptar = colores.rojo)
    }
}
