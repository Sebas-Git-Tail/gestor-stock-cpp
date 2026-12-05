// Lector de códigos de barras: el de Google Play Services (GmsBarcodeScanning), que pone su propia pantalla y
// no necesita permiso de cámara. La primera vez Play Services baja el módulo (hace falta internet): si todavía
// no está, se le pide que lo baje ya y se avisa que se pruebe en un ratito.
package ar.gestorstock.app

import android.app.Activity
import com.google.android.gms.common.moduleinstall.ModuleInstall
import com.google.android.gms.common.moduleinstall.ModuleInstallRequest
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.codescanner.GmsBarcodeScanner
import com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning

object Escaner {
    /** [alLeer] recibe lo leído (no se llama si se canceló); [alAvisar], el texto para mostrar si no se pudo. */
    fun escanear(actividad: Activity, alLeer: (String) -> Unit, alAvisar: (String) -> Unit) {
        try {
            val opciones = GmsBarcodeScannerOptions.Builder()
                .setBarcodeFormats(Barcode.FORMAT_ALL_FORMATS)
                .enableAutoZoom()
                .build()
            val lector = GmsBarcodeScanning.getClient(actividad, opciones)
            val modulos = ModuleInstall.getClient(actividad)
            modulos.areModulesAvailable(lector)
                .addOnSuccessListener { r ->
                    if (r.areModulesAvailable()) leer(lector, alLeer, alAvisar)
                    else {
                        modulos.installModules(ModuleInstallRequest.newBuilder().addApi(lector).build())
                        alAvisar("Se está bajando el lector de códigos de Google (hace falta internet). Probá de nuevo en un ratito.")
                    }
                }
                .addOnFailureListener { leer(lector, alLeer, alAvisar) }   // sin saber: que lo intente igual
        } catch (e: Exception) {
            alAvisar("No se pudo leer el código: " + (e.message ?: "error desconocido"))
        }
    }

    private fun leer(lector: GmsBarcodeScanner, alLeer: (String) -> Unit, alAvisar: (String) -> Unit) {
        lector.startScan()
            .addOnSuccessListener { codigo -> codigo.rawValue?.takeIf { it.isNotEmpty() }?.let(alLeer) }
            .addOnFailureListener { e -> alAvisar("No se pudo leer el código: " + (e.message ?: "error desconocido")) }
    }
}
