// Lector de códigos de barras: el de Google Play Services (GmsBarcodeScanning), que pone su propia pantalla y
// no necesita permiso de cámara. La primera vez Play Services baja el módulo (hace falta internet).
package ar.gestorstock.app

import android.app.Activity
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning

object Escaner {
    /** [alLeer] recibe lo leído (no se llama si se canceló); [alFallar], el motivo si no se pudo. */
    fun escanear(actividad: Activity, alLeer: (String) -> Unit, alFallar: (String) -> Unit) {
        try {
            val opciones = GmsBarcodeScannerOptions.Builder()
                .setBarcodeFormats(Barcode.FORMAT_ALL_FORMATS)
                .enableAutoZoom()
                .build()
            GmsBarcodeScanning.getClient(actividad, opciones).startScan()
                .addOnSuccessListener { codigo -> codigo.rawValue?.takeIf { it.isNotEmpty() }?.let(alLeer) }
                .addOnFailureListener { e -> alFallar(e.message ?: "error desconocido") }
        } catch (e: Exception) {
            alFallar(e.message ?: "error desconocido")
        }
    }
}
