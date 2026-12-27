// La foto de un producto: recibir la que saca la cámara, achicarla y las miniaturas de la lista.
package ar.gestorstock.app

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ImageDecoder
import android.net.Uri
import android.util.LruCache
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.core.content.FileProvider
import ar.gestorstock.app.nucleo.Stock
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer

/** Le da a la app de la cámara un archivo donde dejar la foto (res/xml/rutas_fotos.xml). */
class ProveedorFotos : FileProvider()

object Fotos {
    private const val LADO = 800                   // alcanza para verla en grande y para la web; pesa unos 80 KB
    private const val LADO_MINIATURA = 160

    private fun archivo(contexto: Context) = File(contexto.cacheDir, "fotos/nueva.jpg")

    /** Dónde tiene que dejar la cámara la foto. */
    fun paraLaCamara(contexto: Context): Uri {
        val f = archivo(contexto)
        f.parentFile?.mkdirs()
        f.delete()
        return FileProvider.getUriForFile(contexto, contexto.packageName + ".fotos", f)
    }

    /** Ya se usó (o se canceló): la original no queda guardada. */
    fun olvidarOriginal(contexto: Context) { archivo(contexto).delete() }

    /** La foto lista para guardar: derecha, de [LADO] como mucho y sin los datos de la cámara (ni la ubicación). null si no se pudo leer. */
    fun achicar(contexto: Context, uri: Uri): ByteArray? = try {
        val original = leer(ImageDecoder.createSource(contexto.contentResolver, uri), LADO)
        val b = Bitmap.createBitmap(original.width, original.height, Bitmap.Config.ARGB_8888)
        Canvas(b).apply { drawColor(Color.WHITE); drawBitmap(original, 0f, 0f, null) }       // lo transparente, en blanco
        var jpg = ByteArray(0)
        for (calidad in listOf(80, 65, 45, 25)) {
            jpg = ByteArrayOutputStream().also { b.compress(Bitmap.CompressFormat.JPEG, calidad, it) }.toByteArray()
            if (jpg.size <= Stock.MAX_FOTO / 2) break
        }
        jpg.takeIf { Stock.fotoValida(it) }
    } catch (_: Exception) { null } catch (_: OutOfMemoryError) { null }

    /** Para mostrarla. null si no se entiende. */
    fun abrir(jpg: ByteArray, lado: Int = LADO): ImageBitmap? = try {
        leer(ImageDecoder.createSource(ByteBuffer.wrap(jpg)), lado).asImageBitmap()
    } catch (_: Exception) { null }

    private fun leer(origen: ImageDecoder.Source, lado: Int): Bitmap = ImageDecoder.decodeBitmap(origen) { d, info, _ ->
        d.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
        val mayor = maxOf(info.size.width, info.size.height)
        if (mayor > lado) d.setTargetSize(maxOf(1, info.size.width * lado / mayor), maxOf(1, info.size.height * lado / mayor))
    }

    // Miniaturas de la lista, por producto y versión de la foto: las últimas 150 (unos 100 KB cada una)
    private val miniaturas = LruCache<Pair<Long, Long>, ImageBitmap>(150)
    fun miniaturaLista(id: Long, version: Long): ImageBitmap? = miniaturas.get(id to version)
    fun miniatura(id: Long, version: Long, leer: () -> ByteArray?): ImageBitmap? =
        miniaturas.get(id to version) ?: leer()?.let { abrir(it, LADO_MINIATURA) }?.also { miniaturas.put(id to version, it) }
}
