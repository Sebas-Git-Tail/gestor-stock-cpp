// El proceso de la app: informe de fallas, tema y el controlador (vive mientras viva el proceso, como en la
// versión Qt, así una sincronización en curso no se corta si Android rehace la pantalla).
package ar.gestorstock.app

import android.app.Application
import com.sebastian.comun.red.Http
import com.sebastian.comun.soporte.Fallas
import com.sebastian.comun.ui.ModoTema
import ar.gestorstock.app.nucleo.BdAndroid
import ar.gestorstock.app.nucleo.Stock
import java.io.File

class Aplicacion : Application() {
    /** null si la base no se pudo abrir (la pantalla muestra [errorBase]). */
    var controlador: Controlador? = null
        private set
    var errorBase = ""
        private set

    override fun onCreate() {
        super.onCreate()
        // Con el mismo nombre que la versión Qt: el servidor junta los informes de antes y de ahora
        Http.agente = "gestor-stock-movil"
        Fallas.iniciar(this, "gestor-stock-movil", BuildConfig.VERSION_NAME)
        ModoTema.cargar(this)

        // La misma base que la versión Qt (QStandardPaths::AppDataLocation = files/)
        val stock = Stock(File(filesDir, "stock.db").path) { BdAndroid(it) }
        if (stock.abierta) {
            controlador = Controlador(this, stock)
        } else {
            errorBase = stock.errorApertura
            Fallas.informar("base", stock.errorApertura)
        }
    }
}
