// La foto del producto: la miniatura de la lista y la parte de arriba del editor (sacarla, elegirla, quitarla, verla grande).
package ar.gestorstock.app.ui

import android.content.ActivityNotFoundException
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.PhotoCamera
import androidx.compose.material.icons.filled.PhotoLibrary
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import ar.gestorstock.app.Controlador
import ar.gestorstock.app.FilaProducto
import ar.gestorstock.app.Fotos
import com.sebastian.comun.ui.colores
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** La foto en el renglón de la lista. Se lee aparte, para que la lista no se trabe al deslizar. */
@Composable
fun MiniaturaProducto(c: Controlador, p: FilaProducto) {
    val imagen by produceState(Fotos.miniaturaLista(p.id, p.foto), p.id, p.foto) {
        value = Fotos.miniaturaLista(p.id, p.foto) ?: withContext(Dispatchers.IO) { Fotos.miniatura(p.id, p.foto) { c.foto(p.id) } }
    }
    Box(Modifier.size(48.dp).clip(RoundedCornerShape(8.dp)).background(colores.borde)) {
        imagen?.let { Image(it, "Foto", Modifier.fillMaxSize(), contentScale = ContentScale.Crop) }
    }
}

/** Arriba del editor. [alCambiar] recibe la foto nueva, ya achicada, o null si se quitó; se guarda con el producto. */
@Composable
fun FotoEditor(c: Controlador, jpg: ByteArray?, trabajando: Boolean, alTrabajar: (Boolean) -> Unit, alCambiar: (ByteArray?) -> Unit) {
    val contexto = LocalContext.current
    val alcance = rememberCoroutineScope()
    val imagen = remember(jpg) { jpg?.let { Fotos.abrir(it) } }
    var grande by remember { mutableStateOf(false) }

    fun recibir(uri: Uri) {
        alTrabajar(true)
        alcance.launch {
            try {
                val lista = withContext(Dispatchers.IO) { Fotos.achicar(contexto, uri).also { Fotos.olvidarOriginal(contexto) } }
                if (lista != null) alCambiar(lista) else c.avisar("No se pudo leer esa foto")
            } finally { alTrabajar(false) }
        }
    }
    var destino by remember { mutableStateOf<Uri?>(null) }
    val camara = rememberLauncherForActivityResult(ActivityResultContracts.TakePicture()) { ok ->
        val uri = destino
        if (ok && uri != null) recibir(uri) else Fotos.olvidarOriginal(contexto)
    }
    val galeria = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri -> if (uri != null) recibir(uri) }
    fun sacar() {
        try {
            val uri = Fotos.paraLaCamara(contexto)
            destino = uri
            camara.launch(uri)
        } catch (_: ActivityNotFoundException) { c.avisar("No encontré una app de cámara en este celular") }
    }
    fun elegir() {
        try { galeria.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)) }
        catch (_: ActivityNotFoundException) { c.avisar("No encontré la galería en este celular") }
    }

    if (imagen == null && !trabajando) {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            BotonFoto("Sacar foto", Icons.Filled.PhotoCamera, Modifier.weight(1f), ::sacar)
            BotonFoto("De la galería", Icons.Filled.PhotoLibrary, Modifier.weight(1f), ::elegir)
        }
        return
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Box(Modifier.size(132.dp).clip(RoundedCornerShape(12.dp)).background(colores.borde), contentAlignment = Alignment.Center) {
            if (trabajando) CircularProgressIndicator(Modifier.size(28.dp), color = colores.acento, strokeWidth = 3.dp)
            else if (imagen != null)
                Image(imagen, "Ver la foto en grande", Modifier.fillMaxSize().clickable { grande = true }, contentScale = ContentScale.Crop)
        }
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            BotonPlanoFoto("Sacar otra", !trabajando, ::sacar)
            BotonPlanoFoto("De la galería", !trabajando, ::elegir)
            BotonPlanoFoto("Quitar", !trabajando) { alCambiar(null) }
        }
    }
    if (grande && imagen != null) FotoGrande(imagen) { grande = false }
}

@Composable
private fun BotonFoto(texto: String, icono: ImageVector, modifier: Modifier, alTocar: () -> Unit) {
    FilledTonalButton(alTocar, modifier.height(48.dp), shape = RoundedCornerShape(10.dp),
        colors = ButtonDefaults.filledTonalButtonColors(containerColor = colores.acentoSuave, contentColor = colores.azul),
        contentPadding = PaddingValues(horizontal = 10.dp)) {
        Icon(icono, null, Modifier.size(20.dp))
        Spacer(Modifier.width(8.dp))
        Text(texto, fontSize = 14.sp, maxLines = 1)
    }
}

@Composable
private fun BotonPlanoFoto(texto: String, habilitado: Boolean, alTocar: () -> Unit) {
    TextButton(alTocar, enabled = habilitado, colors = ButtonDefaults.textButtonColors(contentColor = colores.azul)) { Text(texto) }
}

/** La foto a lo ancho de la pantalla. Se cierra tocando en cualquier lado. */
@Composable
private fun FotoGrande(imagen: ImageBitmap, alCerrar: () -> Unit) {
    Dialog(alCerrar, DialogProperties(usePlatformDefaultWidth = false)) {
        Box(Modifier.fillMaxSize().clickable(onClickLabel = "Cerrar", onClick = alCerrar).padding(12.dp), contentAlignment = Alignment.Center) {
            Image(imagen, "Foto del producto", Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)), contentScale = ContentScale.FillWidth)
        }
    }
}
