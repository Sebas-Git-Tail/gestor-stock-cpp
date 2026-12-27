// La ventana del gestor: lista de productos con el buscador; las 3 rayitas abren lo demás (con un puntito si hay
// una versión nueva; «Apps y actualizaciones» se ve destacada en el menú). Lo mismo que movil/qml/Main.qml.
package ar.gestorstock.app

import android.graphics.Color as ColorAndroid
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ReceiptLong
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import ar.gestorstock.app.ui.*
import com.sebastian.comun.apps.ModeloApps
import com.sebastian.comun.soporte.Novedades
import com.sebastian.comun.ui.*
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch

/** Las pantallas que se apilan. Las que tienen estado propio lo guardan acá, así sobrevive si se apila otra encima. */
sealed class Pantalla {
    data object Principal : Pantalla()
    class Editor(val id: Long, val codigoInicial: String = "") : Pantalla()
    data object Columnas : Pantalla()
    class Operacion(venta: Boolean) : Pantalla() { val estado = EstadoOperacion(venta) }
    data object Sincronizacion : Pantalla()
    class Historial : Pantalla() { val estado = EstadoHistorial() }
    object Pendientes : Pantalla()
    class Caja(ahora: String) : Pantalla() { val estado = EstadoCaja(ahora) }
    class Precios(redondeo: Int) : Pantalla() { val estado = EstadoPrecios(redondeo) }
    class Rescate(ganancia: Double) : Pantalla() { val estado = EstadoRescate(ganancia) }
    class Compras(semanas: Int) : Pantalla() { val estado = EstadoCompras(semanas) }
    class Reportes(verAvisos: Boolean) : Pantalla() { val estado = EstadoReportes(verAvisos) }
    data object Apps : Pantalla()
}

class MainActivity : ComponentActivity() {
    private val app get() = application as Aplicacion

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // La barra verde llega hasta arriba: íconos del sistema blancos
        enableEdgeToEdge(statusBarStyle = SystemBarStyle.dark(ColorAndroid.TRANSPARENT))
        setContent {
            val oscuro = when (ModoTema.modo) { "oscuro" -> true; "claro" -> false; else -> isSystemInDarkTheme() }
            TemaApp(oscuro, Color(0xFF2E7D32)) {
                val c = app.controlador
                if (c == null) BaseSinAbrir(app.errorBase) else Gestor(c, oscuro)
            }
        }
    }

    override fun onResume() {
        super.onResume()
        // Al volver a la app (o abrirla), sincroniza sola si hay PC emparejada
        app.controlador?.sincronizarSiCorresponde()
    }
}

@Composable
private fun BaseSinAbrir(error: String) {
    Box(Modifier.fillMaxSize().background(colores.fondo).systemBarsPadding().padding(20.dp)) {
        Text("No se pudo abrir la base de datos: $error", color = colores.tinta)
    }
}

@Composable
private fun Gestor(c: Controlador, oscuro: Boolean) {
    val contexto = androidx.compose.ui.platform.LocalContext.current
    val apps = remember { ModeloApps(contexto.applicationContext, "gestor-stock", c.version) }
    val novedades = remember { Novedades(contexto.applicationContext, c.version) }
    val pila = remember { mutableStateListOf<Pantalla>(Pantalla.Principal) }
    val cajon = rememberDrawerState(DrawerValue.Closed)
    val alcance = rememberCoroutineScope()
    var aviso by remember { mutableStateOf<Aviso?>(null) }
    var verNovedades by remember { mutableStateOf(if (novedades.hayNuevas) 1 else 0) }   // 1 solo las nuevas, 2 todas
    var versionParaAvisar by remember { mutableStateOf("") }
    var verAcerca by remember { mutableStateOf(false) }

    fun apilar(p: Pantalla) { pila.add(p) }
    fun volver() { if (pila.size > 1) pila.removeAt(pila.lastIndex) }

    LaunchedEffect(Unit) {
        c.avisos.collectLatest { a ->
            aviso = a
            delay(a.milisegundos)
            aviso = null
        }
    }
    // Versión nueva de la app (se busca cada vez que se abre: marca el menú; pregunta como mucho una vez por día)
    LaunchedEffect(Unit) {
        delay(4000)
        apps.buscarActualizacion(false) { v -> if (pila.size == 1) versionParaAvisar = v }
    }

    // Archivos: el selector de Android elige dónde guardar
    val elegirExportar = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("text/csv")) { uri ->
        if (uri != null) c.exportar(uri).takeIf { it.isNotEmpty() }?.let { c.avisar("No se pudo guardar: $it") }
    }
    val elegirBackup = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        if (uri != null) c.backup(uri).takeIf { it.isNotEmpty() }?.let { c.avisar("No se pudo guardar: $it") }
    }

    fun abrir(accion: String) {
        when (accion) {
            "columnas" -> apilar(Pantalla.Columnas)
            "venta" -> apilar(Pantalla.Operacion(true))
            "compra" -> apilar(Pantalla.Operacion(false))
            "historial" -> apilar(Pantalla.Historial())
            "pendientes" -> apilar(Pantalla.Pendientes)
            "caja" -> apilar(Pantalla.Caja(c.ahora()))
            "precios" -> apilar(Pantalla.Precios(c.redondeoPrecios))
            "rescate" -> apilar(Pantalla.Rescate(c.gananciaHabitual()))
            "quecomprar" -> apilar(Pantalla.Compras(c.semanasPedido))
            "reportes" -> apilar(Pantalla.Reportes(false))
            "avisos" -> apilar(Pantalla.Reportes(true))
            "exportar" -> elegirExportar.launch(c.nombreExportacion())
            "backup" -> elegirBackup.launch(c.nombreBackup())
            "sinc" -> apilar(Pantalla.Sincronizacion)
            "apps" -> apilar(Pantalla.Apps)
            "acerca" -> verAcerca = true
        }
    }

    // Botón «atrás» de Android: cierra el menú o vuelve a la pantalla anterior antes de salir
    BackHandler(cajon.isOpen || pila.size > 1) {
        if (cajon.isOpen) alcance.launch { cajon.close() } else volver()
    }

    val ancho = LocalConfiguration.current.screenWidthDp.dp
    ModalNavigationDrawer(
        drawerState = cajon,
        gesturesEnabled = pila.size == 1,
        drawerContent = {
            ModalDrawerSheet(Modifier.width(minOf(ancho * 0.8f, 320.dp)), drawerContainerColor = colores.superficie) {
                Column(Modifier.fillMaxHeight().verticalScroll(rememberScrollState()).statusBarsPadding()) {
                    Text("Gestor de Stock", Modifier.padding(20.dp), fontSize = 20.sp, fontWeight = FontWeight.Bold, color = colores.tinta)
                    val items = listOf(
                        Triple("Columnas de la tabla", "columnas", Icons.Filled.ViewColumn),
                        Triple("Registrar una venta", "venta", Icons.Filled.PointOfSale),
                        Triple("Registrar una compra", "compra", Icons.Filled.AddShoppingCart),
                        Triple("Qué comprar", "quecomprar", Icons.Filled.ShoppingCart),
                        Triple("Pendientes de cobro", "pendientes", Icons.Filled.Payments),
                        Triple("Cierre de caja", "caja", Icons.Filled.AccountBalanceWallet),
                        Triple("Cambiar precios", "precios", Icons.Filled.Sell),
                        Triple("Rescatar lo que vence", "rescate", Icons.Filled.EventBusy),
                        Triple("Historial de ventas y compras", "historial", Icons.AutoMirrored.Filled.ReceiptLong),
                        Triple("Reportes y avisos", "reportes", Icons.Filled.BarChart),
                        Triple("Exportar CSV", "exportar", Icons.Filled.TableView),
                        Triple("Copia de seguridad", "backup", Icons.Filled.Backup),
                        Triple("Sincronizar con la PC", "sinc", Icons.Filled.Sync),
                        Triple("Apps y actualizaciones", "apps", Icons.Filled.SystemUpdate),
                        Triple("Acerca de", "acerca", Icons.Filled.Info),
                    )
                    for ((texto, accion, icono) in items) {
                        ItemMenuGestor(texto, icono, destacado = accion == "apps" && apps.versionNueva.isNotEmpty()) {
                            alcance.launch { cajon.close() }
                            abrir(accion)
                        }
                    }
                    // Qué cambió e informe de fallas; dejarlo apretado prende el modo Sebastián (escondido)
                    ItemMenuGestor("Novedades", Icons.Filled.NewReleases, alMantener = { novedades.alternarDesarrollador() }) {
                        alcance.launch { cajon.close() }
                        verNovedades = 2
                    }
                    Linea(Modifier.padding(vertical = 8.dp))
                    // El menú queda abierto: se ve el cambio enseguida
                    ItemMenuGestor(if (oscuro) "Modo claro" else "Modo oscuro",
                        if (oscuro) Icons.Filled.LightMode else Icons.Filled.DarkMode) {
                        ModoTema.alternar(contexto, oscuro)
                    }
                }
            }
        },
    ) {
        Box(Modifier.fillMaxSize().background(colores.fondo)) {
            when (val p = pila.last()) {
                Pantalla.Principal -> PantallaPrincipal(c, puntoMenu = apps.versionNueva.isNotEmpty(),
                    alAbrirMenu = { alcance.launch { cajon.open() } }, alAbrir = ::abrir,
                    alEditar = { id, codigo -> apilar(Pantalla.Editor(id, codigo)) })
                is Pantalla.Editor -> PantallaEditor(c, p.id, p.codigoInicial, alVolver = ::volver)
                Pantalla.Columnas -> PantallaColumnas(c, alVolver = ::volver)
                is Pantalla.Operacion -> PantallaOperacion(c, p.estado, alVolver = ::volver,
                    alCrear = { codigo -> apilar(Pantalla.Editor(0, codigo)) })
                Pantalla.Sincronizacion -> PantallaSincronizacion(c, alVolver = ::volver)
                is Pantalla.Historial -> PantallaHistorial(c, p.estado, alVolver = ::volver)
                Pantalla.Pendientes -> PantallaPendientes(c, alVolver = ::volver)
                is Pantalla.Caja -> PantallaCaja(c, p.estado, alVolver = ::volver)
                is Pantalla.Precios -> PantallaPrecios(c, p.estado, alVolver = ::volver)
                is Pantalla.Rescate -> PantallaRescate(c, p.estado, alVolver = ::volver, alEditar = { id -> apilar(Pantalla.Editor(id)) })
                is Pantalla.Compras -> PantallaCompras(c, p.estado, alVolver = ::volver)
                is Pantalla.Reportes -> PantallaReportes(c, p.estado, alVolver = ::volver,
                    alEditar = { id -> apilar(Pantalla.Editor(id)) }, alRescatar = { apilar(Pantalla.Rescate(c.gananciaHabitual())) })
                Pantalla.Apps -> Pagina("Apps y actualizaciones", ::volver) {
                    Box(Modifier.weight(1f)) { PaginaApps(apps, "Gestor de Stock") }
                }
            }
            AvisoFlotante(aviso, if (pila.size == 1) 90.dp else 24.dp) { aviso = null }
        }
    }

    // Lo nuevo de esta versión: se abre solo la primera vez
    if (verNovedades != 0) {
        DialogoNovedades(novedades, soloNuevas = verNovedades == 1) {
            if (verNovedades == 1) novedades.marcarVistas()
            verNovedades = 0
        }
    }
    if (versionParaAvisar.isNotEmpty()) {
        Dialogo("Versión nueva",
            "Hay una versión nueva del Gestor de Stock: la $versionParaAvisar (tenés la ${apps.versionPropia}).\n\n¿La instalo ahora?",
            alAceptar = { versionParaAvisar = ""; apps.actualizarEstaApp(); apilar(Pantalla.Apps) },
            alCancelar = { versionParaAvisar = "" })
    }
    if (verAcerca) {
        Dialogo("Gestor de Stock ${c.version}",
            "Productos, columnas, ventas y compras.\n\nSe sincroniza con Gestor de Stock de la PC (Linux).\n\nHecho en Kotlin.",
            aceptar = "Cerrar", cancelar = null, alAceptar = { verAcerca = false }, alCancelar = { verAcerca = false })
    }
}

/** Una fila del menú lateral, con un ícono de Material (ItemMenu.qml). */
@Composable
private fun ItemMenuGestor(texto: String, icono: androidx.compose.ui.graphics.vector.ImageVector, destacado: Boolean = false,
                           alMantener: (() -> Unit)? = null, alTocar: () -> Unit) {
    val c = colores
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 8.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(if (destacado) c.naranjaSuave else Color.Transparent)
            .combinedClickableCompat(true, alTocar, alMantener)
            .padding(start = 12.dp, end = 8.dp, top = 13.dp, bottom = 13.dp),
        horizontalArrangement = Arrangement.spacedBy(16.dp),
        verticalAlignment = androidx.compose.ui.Alignment.CenterVertically,
    ) {
        Icon(icono, null, Modifier.size(22.dp), tint = if (destacado) c.naranja else c.tintaSecundaria)
        Text(texto, Modifier.weight(1f), color = if (destacado) c.naranja else c.tinta,
            fontWeight = if (destacado) FontWeight.SemiBold else FontWeight.Normal, maxLines = 1,
            overflow = androidx.compose.ui.text.style.TextOverflow.Ellipsis)
        if (destacado) Insignia("Nueva versión", c.naranja)
    }
}
