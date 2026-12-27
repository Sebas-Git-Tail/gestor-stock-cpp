#include "ventanaprincipal.h"
#include "ui_main.h"
#include "dialogocolumnas.h"
#include "dialogooperacion.h"
#include "dialogoproducto.h"
#include "dialogoreportes.h"
#include "dialogohistorial.h"
#include "dialogocaja.h"
#include "dialogocompras.h"
#include "dialogopendientes.h"
#include "dialogoprecios.h"
#include "dialogorescate.h"
#include "fotos.h"
#include "dialogosincronizacion.h"
#include "importarexcel.h"
#include "portapapeles.h"
#include "PanelApps.h"
#include "VentanaNovedades.h"
#include "Piezas.h"
#include "Tema.h"
#include "sincronizacion.h"
#include "util.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolButton>
#include <QToolTip>
#include <QSettings>
#include <QStandardItemModel>
#include <QTextStream>
#include <QTimer>
#include <QRegularExpression>

namespace {

// Ancho con el que arranca cada columna (después se recuerda el que le puso la persona)
int anchoPorDefecto(const Columna& c)
{
    const QString k = c.clave;
    if (k == QLatin1String(CLAVE_CODIGO)) return 60;
    if (k == QLatin1String(CLAVE_NOMBRE)) return 300;
    if (k == QLatin1String(CLAVE_PRECIOS)) return 170;
    if (k == QLatin1String(CLAVE_CATEGORIA)) return 120;
    if (k == QLatin1String(CLAVE_PROVEEDOR)) return 110;
    if (k == QLatin1String(CLAVE_CANTIDAD)) return 80;
    if (k == QLatin1String(CLAVE_MEDIDA)) return 100;
    if (k == QLatin1String(CLAVE_VENCIMIENTO)) return 100;
    if (k == QLatin1String(CLAVE_STOCK_MIN)) return 60;
    if (k == QLatin1String(CLAVE_NOTAS)) return 200;
    return 120;                                   // las propias
}

constexpr int ROL_ID = Qt::UserRole + 1;      // el id del producto va en cada celda de la fila

// (fondo, texto) para resaltar filas: el color del aviso mezclado con el fondo de la tabla (claro u oscuro)
QColor mezclar(const QColor& a, const QColor& b, double t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}
struct ColoresFila { QColor fondo, texto; };
ColoresFila colorFila(tema::Estado estado, double fuerza)
{
    const QColor base = tema::colores().superficie, c = tema::color(estado);
    return {mezclar(base, c, fuerza), mezclar(c, tema::oscuro() ? QColor(Qt::white) : QColor(Qt::black), 0.35)};
}

// ¿Lo que se escribió en el buscador parece un código de barras? (lo que manda un lector USB: sin espacios y con números)
bool pareceCodigo(const QString& texto)
{
    static const QRegularExpression patron(QStringLiteral(R"(^[0-9A-Za-z._\-]{4,}$)"));
    return patron.match(texto).hasMatch() && texto.contains(QRegularExpression(QStringLiteral("[0-9]")));
}

} // namespace

VentanaPrincipal::VentanaPrincipal(Stock* stock, QSettings* ajustes, QWidget* parent)
    : QMainWindow(parent), ui(new Ui::MainWindow), stock_(stock), ajustes_(ajustes)
{
    ui->setupUi(this);
    uuidOrden_ = ajustes_->value("tabla/ordenColumna").toString();
    sentidoOrden_ = ajustes_->value("tabla/ordenSentido", int(Qt::AscendingOrder)).toInt() == int(Qt::DescendingOrder)
                        ? Qt::DescendingOrder : Qt::AscendingOrder;
    armarTabla();
    armarMenu();
    armarEstilo();
    conectar();

    restoreGeometry(ajustes_->value("ventana/geometria").toByteArray());
    refrescar();
    QTimer::singleShot(0, this, &VentanaPrincipal::restaurarPosicion);   // cuando la ventana ya tiene su tamaño final

    // Copia automática de la base: una por día (quedan las últimas 7). Se revisa al rato de abrir y cada hora,
    // por si la ventana queda abierta varios días
    auto* copias = new QTimer(this);
    connect(copias, &QTimer::timeout, this, [this] { stock_->copiaDiaria(); });
    copias->start(60 * 60 * 1000);
    QTimer::singleShot(5000, this, [this] { stock_->copiaDiaria(); });
}

VentanaPrincipal::~VentanaPrincipal() { armando_ = true; }   // al cerrar, los cambios de ancho de la tabla ya no se guardan

// ====================================================================== armado

void VentanaPrincipal::armarTabla()
{
    modelo_ = new QStandardItemModel(0, 0, this);
    modelo_->setSortRole(Qt::UserRole);           // ordena por el valor real, no por el texto

    auto* tabla = ui->tablaProductos;
    tabla->setModel(modelo_);
    auto* cabecera = tabla->horizontalHeader();
    cabecera->setStretchLastSection(true);
    cabecera->setSectionsMovable(true);           // arrastrar un título cambia el orden de las columnas
    cabecera->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(cabecera, &QHeaderView::customContextMenuRequested, this, &VentanaPrincipal::menuEncabezado);
    connect(cabecera, &QHeaderView::sectionMoved, this, &VentanaPrincipal::columnaMovida);
    connect(cabecera, &QHeaderView::sectionResized, this, [this](int seccion, int, int ancho) {
        if (!armando_ && seccion >= 0 && seccion < cols_.size())
            ajustes_->setValue(QStringLiteral("tabla/ancho/") + cols_[seccion].uuid, ancho);
    });
    connect(cabecera, &QHeaderView::sortIndicatorChanged, this, [this](int seccion, Qt::SortOrder sentido) {
        if (armando_ || seccion < 0 || seccion >= cols_.size()) return;
        uuidOrden_ = cols_[seccion].uuid;
        sentidoOrden_ = sentido;
    });
    actualizarColumnas();                         // arma las columnas que dice la base
}

void VentanaPrincipal::armarMenu()
{
    // Menú hamburguesa: un QToolButton con un QMenu
    const QIcon icono = QIcon::fromTheme(QStringLiteral("open-menu-symbolic"), QIcon::fromTheme(QStringLiteral("application-menu")));
    if (!icono.isNull()) {
        ui->btnMenu->setIcon(icono);
        ui->btnMenu->setText(QString());
    }
    // Reportes, sincronizar y columnas están a la vista (armarEstilo); en el menú queda lo menos usado
    auto* menu = new QMenu(this);
    menu->addAction(ui->actionPrecios);
    menu->addAction(ui->actionRescate);
    menu->addSeparator();
    menu->addAction(ui->actionImportar);
    menu->addAction(ui->actionExportar);
    menu->addAction(ui->actionBackup);
    menu->addSeparator();
    // Actualizar esta app e instalar las otras (comun/apps)
    menu->addAction(tr("Apps y actualizaciones…"), this, [this] { (new apps::DialogoApps(QStringLiteral("gestor-stock"), this))->show(); });
    // Qué cambió en cada versión y «Enviar informe de fallas» (comun/soporte)
    menu->addAction(tema::icono(QStringLiteral("regalo")), tr("Novedades…"), this, [this] { soporte::mostrarNovedades(this); });
    menu->addAction(ui->actionAcerca);
    ui->btnMenu->setMenu(menu);
}

void VentanaPrincipal::conectar()
{
    connect(ui->inputBuscar, &QLineEdit::textChanged, this, &VentanaPrincipal::refrescar);
    connect(ui->inputBuscar, &QLineEdit::returnPressed, this, [this] { codigoLeido(ui->inputBuscar->text().trimmed()); });
    connect(ui->btnAgregar, &QPushButton::clicked, this, [this] { agregar(); });
    connect(ui->btnEditar, &QPushButton::clicked, this, &VentanaPrincipal::editar);
    connect(ui->btnEliminar, &QPushButton::clicked, this, &VentanaPrincipal::eliminar);
    connect(ui->btnVenta, &QPushButton::clicked, this, &VentanaPrincipal::venta);
    connect(ui->btnCompra, &QPushButton::clicked, this, &VentanaPrincipal::compra);
    connect(ui->tablaProductos, &QTableView::doubleClicked, this, &VentanaPrincipal::editar);
    connect(ui->tablaProductos, &QWidget::customContextMenuRequested, this, &VentanaPrincipal::menuContextual);
    connect(ui->actionImportar, &QAction::triggered, this, &VentanaPrincipal::importarExcel);
    connect(ui->actionExportar, &QAction::triggered, this, &VentanaPrincipal::exportarCsv);
    connect(ui->actionBackup, &QAction::triggered, this, &VentanaPrincipal::hacerBackup);
    connect(ui->actionAcerca, &QAction::triggered, this, &VentanaPrincipal::acercaDe);
    connect(ui->actionColumnas, &QAction::triggered, this, &VentanaPrincipal::columnas);
    connect(ui->actionSincronizar, &QAction::triggered, this, &VentanaPrincipal::abrirSincronizacion);
    connect(ui->actionReportes, &QAction::triggered, this, [this] { abrirReportes(false); });
    connect(ui->actionHistorial, &QAction::triggered, this, &VentanaPrincipal::historial);
    connect(ui->actionPendientes, &QAction::triggered, this, &VentanaPrincipal::pendientes);
    connect(ui->actionQueComprar, &QAction::triggered, this, &VentanaPrincipal::queComprar);
    connect(ui->actionCaja, &QAction::triggered, this, &VentanaPrincipal::cierreDeCaja);
    connect(ui->actionPrecios, &QAction::triggered, this, &VentanaPrincipal::cambiarPrecios);
    connect(ui->actionRescate, &QAction::triggered, this, [this] { DialogoRescate(*stock_, this).exec(); });
    connect(ui->labelAvisos, &QLabel::linkActivated, this, [this] { abrirReportes(true); });
    ui->tablaProductos->installEventFilter(this);   // Ctrl+C y Ctrl+V cuando la tabla tiene el foco
    ui->tablaProductos->viewport()->installEventFilter(this);          // la foto, al dejar el mouse sobre el nombre

    // Sincronización con el celular: si se dejó activada, arranca sola
    servidor_ = new ServidorSinc(*stock_, this);
    connect(servidor_, &ServidorSinc::sincronizado, this, [this](const QString& nombre, int recibidas, int enviadas) {
        refrescar();
        statusBar()->showMessage(tr("Sincronizado con %1: recibidos %2, enviados %3").arg(nombre).arg(recibidas).arg(enviadas), 10000);
    });
    connect(servidor_, &ServidorSinc::emparejado, this, [this](const QString& nombre) {
        statusBar()->showMessage(tr("«%1» quedó emparejado").arg(nombre), 10000);
    });
    connect(servidor_, &ServidorSinc::fallo, this, [this](const QString& mensaje) {
        statusBar()->showMessage(tr("Sincronización: %1").arg(mensaje), 10000);
    });
    if (ajustes_->value(QStringLiteral("sinc/activa"), false).toBool()) {
        QString error;
        if (!DialogoSincronizacion::activar(*servidor_, true, ajustes_, &error))
            statusBar()->showMessage(tr("No se pudo activar la sincronización: %1").arg(error), 10000);
    }
}

bool VentanaPrincipal::eventFilter(QObject* objeto, QEvent* evento)
{
    if (objeto == ui->tablaProductos && evento->type() == QEvent::KeyPress) {
        auto* tecla = static_cast<QKeyEvent*>(evento);
        if (tecla->matches(QKeySequence::Copy)) { copiar(); return true; }
        if (tecla->matches(QKeySequence::Paste)) { pegar(); return true; }
    }
    // Con el mouse quieto sobre el nombre se ve la foto (si tiene), y debajo lo que ya decía el cartelito
    if (objeto == ui->tablaProductos->viewport() && evento->type() == QEvent::ToolTip) {
        const auto* ayuda = static_cast<QHelpEvent*>(evento);
        const QModelIndex celda = ui->tablaProductos->indexAt(ayuda->pos());
        if (celda.isValid() && celda.column() == columnaDe(CLAVE_NOMBRE)) {
            const QByteArray foto = stock_->foto(celda.data(ROL_ID).toLongLong());
            const QString html = foto.isEmpty() ? QString() : fotoEnHtml(foto, 260, celda.data(Qt::ToolTipRole).toString());
            if (!html.isEmpty()) {
                QToolTip::showText(ayuda->globalPos(), html, ui->tablaProductos->viewport(), ui->tablaProductos->visualRect(celda));
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(objeto, evento);
}

void VentanaPrincipal::menuContextual(const QPoint& pos)
{
    const QModelIndex idx = ui->tablaProductos->indexAt(pos);
    if (idx.isValid() && !ui->tablaProductos->selectionModel()->isRowSelected(idx.row(), QModelIndex()))
        seleccionar({modelo_->item(idx.row(), 0)->data(ROL_ID).toLongLong()}, modelo_->item(idx.row(), 0)->data(ROL_ID).toLongLong());
    QMenu menu(this);
    menu.addAction(tr("Venta…"), this, &VentanaPrincipal::venta);
    menu.addAction(tr("Compra…"), this, &VentanaPrincipal::compra);
    menu.addSeparator();
    menu.addAction(tr("Editar"), this, &VentanaPrincipal::editar);
    menu.addAction(tr("Eliminar"), this, &VentanaPrincipal::eliminar);
    menu.addSeparator();
    // El texto después de la tabulación se muestra a la derecha, como atajo
    menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("Copiar renglones\tCtrl+C"), this, &VentanaPrincipal::copiar)
        ->setEnabled(!idsSeleccionados().isEmpty());
    const QMimeData* datos = QApplication::clipboard()->mimeData();
    menu.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), tr("Pegar como productos nuevos\tCtrl+V"), this, &VentanaPrincipal::pegar)
        ->setEnabled(datos && (datos->hasFormat(QLatin1String(MIME_PRODUCTOS)) || datos->hasText()));
    menu.exec(ui->tablaProductos->viewport()->mapToGlobal(pos));
}

// ====================================================================== posición y selección

QTableView* VentanaPrincipal::tabla() const { return ui->tablaProductos; }
QLineEdit* VentanaPrincipal::buscador() const { return ui->inputBuscar; }
int VentanaPrincipal::cantidadDeFilas() const { return modelo_->rowCount(); }

QList<qint64> VentanaPrincipal::idsSeleccionados() const
{
    QList<qint64> ids;
    const auto filas = ui->tablaProductos->selectionModel()->selectedRows();
    for (const QModelIndex& i : filas) ids << modelo_->item(i.row(), 0)->data(ROL_ID).toLongLong();
    return ids;
}

QList<qint64> VentanaPrincipal::idsSeleccionadosEnOrden() const
{
    QList<int> filas;
    for (const QModelIndex& i : ui->tablaProductos->selectionModel()->selectedRows()) filas << i.row();
    std::sort(filas.begin(), filas.end());
    QList<qint64> ids;
    for (int f : filas) ids << modelo_->item(f, 0)->data(ROL_ID).toLongLong();
    return ids;
}

qint64 VentanaPrincipal::idActual() const
{
    const QModelIndex i = ui->tablaProductos->currentIndex();
    return i.isValid() ? modelo_->item(i.row(), 0)->data(ROL_ID).toLongLong() : 0;
}

qint64 VentanaPrincipal::idPrimeraFilaVisible() const
{
    const int fila = ui->tablaProductos->rowAt(0);
    return fila >= 0 ? modelo_->item(fila, 0)->data(ROL_ID).toLongLong() : 0;
}

int VentanaPrincipal::filaDe(qint64 id) const
{
    if (id == 0) return -1;
    for (int f = 0; f < modelo_->rowCount(); ++f) {
        if (modelo_->item(f, 0)->data(ROL_ID).toLongLong() == id) return f;
    }
    return -1;
}

void VentanaPrincipal::seleccionar(const QList<qint64>& ids, qint64 actual)
{
    auto* sel = ui->tablaProductos->selectionModel();
    sel->clearSelection();
    for (qint64 id : ids) {
        const int f = filaDe(id);
        if (f >= 0) sel->select(modelo_->index(f, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    const int fa = filaDe(actual);
    if (fa >= 0) sel->setCurrentIndex(modelo_->index(fa, 0), QItemSelectionModel::NoUpdate);
}

void VentanaPrincipal::irAFila(int fila, QAbstractItemView::ScrollHint donde)
{
    if (fila < 0) return;
    ui->tablaProductos->doItemsLayout();          // que el rango de la barra ya esté al día
    ui->tablaProductos->scrollTo(modelo_->index(fila, 0), donde);
}

void VentanaPrincipal::guardarPosicion()
{
    ajustes_->setValue("ventana/geometria", saveGeometry());
    ajustes_->setValue("tabla/ordenColumna", uuidOrden_);
    ajustes_->setValue("tabla/ordenSentido", int(sentidoOrden_));
    // Si se cierra en medio de una búsqueda, lo que importa es el lugar de la lista completa
    const bool enBusqueda = buscando_;
    const qint64 actual = idActual() ? idActual() : (enBusqueda ? idActualAntesDeBuscar_ : 0);
    ajustes_->setValue("posicion/idActual", actual);
    ajustes_->setValue("posicion/idPrimeraFila", enBusqueda ? idPrimeraAntesDeBuscar_ : idPrimeraFilaVisible());
    ajustes_->setValue("posicion/scroll", ui->tablaProductos->verticalScrollBar()->value());
    ajustes_->sync();
}

void VentanaPrincipal::restaurarPosicion()
{
    const qint64 primera = ajustes_->value("posicion/idPrimeraFila", 0).toLongLong();
    const qint64 actual = ajustes_->value("posicion/idActual", 0).toLongLong();
    if (actual) seleccionar({actual}, actual);
    if (filaDe(primera) >= 0) irAFila(filaDe(primera), QAbstractItemView::PositionAtTop);
    else if (filaDe(actual) >= 0) irAFila(filaDe(actual), QAbstractItemView::PositionAtCenter);
    else ui->tablaProductos->verticalScrollBar()->setValue(ajustes_->value("posicion/scroll", 0).toInt());
}

void VentanaPrincipal::closeEvent(QCloseEvent* evento)
{
    guardarPosicion();
    evento->accept();
}

// ====================================================================== tabla

void VentanaPrincipal::refrescar()
{
    const QString filtro = ui->inputBuscar->text().simplified();
    const bool buscandoAhora = !filtro.isEmpty();
    auto* barra = ui->tablaProductos->verticalScrollBar();

    // 1) dónde estaba parado
    const QList<qint64> seleccionados = idsSeleccionados();
    const qint64 actual = idActual();
    const qint64 primeraPrevia = idPrimeraFilaVisible();
    const int scrollPrevio = barra->value();
    const bool empezoBusqueda = buscandoAhora && !buscando_;
    const bool terminoBusqueda = !buscandoAhora && buscando_;
    if (empezoBusqueda) {                       // recordar el lugar de la lista completa para volver a él
        idPrimeraAntesDeBuscar_ = primeraPrevia;
        idsAntesDeBuscar_ = seleccionados;
        idActualAntesDeBuscar_ = actual;
    }

    // 2) volver a llenar la tabla
    actualizarColumnas();                         // por si cambió la estructura (se agregó, ocultó o movió una columna)
    modelo_->removeRows(0, modelo_->rowCount());
    const QList<Producto> productos = stock_->listar(filtro);
    const bool conVence = stock_->columnaActiva(CLAVE_VENCIMIENTO);     // sin esas columnas no hay avisos de vencimiento ni de stock bajo
    const bool conMinimo = stock_->columnaActiva(CLAVE_STOCK_MIN);
    const int colVence = columnaDe(CLAVE_VENCIMIENTO);
    int bajos = 0, vencidos = 0, porVencer = 0;
    int mostrados = 0;
    for (const Producto& p : productos) {
        ++mostrados;
        const auto dias = conVence ? diasParaVencer(p.vencimiento) : std::nullopt;
        const EstadoVencimiento estado = conVence ? estadoVencimiento(p.vencimiento) : EstadoVencimiento::Ninguno;

        QList<QStandardItem*> fila;
        for (const Columna& c : cols_) {
            QString textoCelda;
            QVariant orden;
            valorDeCelda(p, c, &textoCelda, &orden);
            auto* item = new QStandardItem(textoCelda);
            item->setEditable(false);
            item->setData(orden, Qt::UserRole);
            item->setData(p.id, ROL_ID);
            if (c.tipo == TipoColumna::Entero || c.tipo == TipoColumna::Numero) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            fila << item;
        }

        const bool bajo = conMinimo && p.stockMinimo > 0 && p.cantidad <= p.stockMinimo;
        const ColoresFila vencido = colorFila(tema::Estado::Error, 0.30);
        const ColoresFila porVencerColor = colorFila(tema::Estado::Aviso, 0.22);
        const ColoresFila stockBajo = colorFila(tema::Estado::Error, 0.14);
        const ColoresFila* colores = nullptr;
        if (estado == EstadoVencimiento::Vencido) {
            ++vencidos;
            colores = &vencido;
            if (colVence >= 0) fila[colVence]->setToolTip(*dias == 0 ? tr("Vence hoy") : tr("Vencido hace %1 días").arg(-*dias));
        } else if (estado == EstadoVencimiento::PorVencer) {
            ++porVencer;
            colores = &porVencerColor;
            if (colVence >= 0) fila[colVence]->setToolTip(*dias == 0 ? tr("Vence hoy") : tr("Vence en %1 días").arg(*dias));
        } else if (bajo) {
            colores = &stockBajo;
        }
        // Las notas se ven al dejar el mouse sobre cualquier parte de la fila (debajo del aviso de vencimiento, si hay)
        if (!p.notas.isEmpty()) {
            for (auto* item : fila) {
                const QString aviso = item->toolTip();
                item->setToolTip((aviso.isEmpty() ? QString() : aviso + QLatin1Char('\n')) + tr("Notas: %1").arg(p.notas));
            }
        }
        if (bajo) ++bajos;
        if (colores) {
            for (auto* item : fila) { item->setBackground(colores->fondo); item->setForeground(colores->texto); }
        }
        modelo_->appendRow(fila);
    }
    auto* cabecera = ui->tablaProductos->horizontalHeader();
    modelo_->sort(cabecera->sortIndicatorSection(), cabecera->sortIndicatorOrder());
    mostrarResumen(mostrados, conMinimo, bajos, conVence, vencidos, porVencer);
    // Sin nada para mostrar: el estado vacío (con un botón para empezar) en lugar de la tabla en blanco
    if (mostrados == 0) {
        if (buscandoAhora) {
            vacio_->setTextos(tr("No hay productos que coincidan"),
                              tr("Nada coincide con «%1». Probá con otra palabra, un código o un precio (ej.: 2000-5000).").arg(filtro));
            vacio_->setTextoBoton(tr("Limpiar la búsqueda"));
        } else {
            vacio_->setTextos(tr("Todavía no hay productos"),
                              tr("Agregá el primero o traé la lista desde un Excel: menú de arriba a la derecha, «Importar desde Excel»."));
            vacio_->setTextoBoton(tr("Agregar el primer producto"));
        }
        pilaTabla_->setCurrentWidget(vacio_);
    } else {
        pilaTabla_->setCurrentWidget(ui->tablaProductos);
    }

    // 3) volver a donde estaba
    if (terminoBusqueda) {
        // Terminó la búsqueda: si eligió algo entre los resultados, se queda ahí; si no, vuelve a donde estaba antes
        if (filaDe(actual) >= 0) {
            seleccionar(seleccionados, actual);
            irAFila(filaDe(actual), QAbstractItemView::PositionAtCenter);
        } else {
            seleccionar(idsAntesDeBuscar_, idActualAntesDeBuscar_);
            if (filaDe(idPrimeraAntesDeBuscar_) >= 0) irAFila(filaDe(idPrimeraAntesDeBuscar_), QAbstractItemView::PositionAtTop);
            else if (filaDe(idActualAntesDeBuscar_) >= 0) irAFila(filaDe(idActualAntesDeBuscar_), QAbstractItemView::PositionAtCenter);
            else barra->setValue(0);
        }
    } else if (empezoBusqueda) {
        seleccionar(seleccionados, actual);
        barra->setValue(0);                       // los resultados se miran desde arriba
    } else if (filtro == filtroAnterior_) {
        // Un refresco común (después de editar, vender...): la lista queda exactamente donde estaba
        seleccionar(seleccionados, actual);
        if (filaDe(primeraPrevia) >= 0) irAFila(filaDe(primeraPrevia), QAbstractItemView::PositionAtTop);
        else barra->setValue(scrollPrevio);
    } else {
        // Se está escribiendo la búsqueda: si lo elegido sigue en los resultados, se lo muestra
        seleccionar(seleccionados, actual);
        if (filaDe(actual) >= 0) irAFila(filaDe(actual), QAbstractItemView::PositionAtCenter);
        else barra->setValue(0);
    }
    buscando_ = buscandoAhora;
    filtroAnterior_ = filtro;
    actualizarAvisos();
    actualizarPendientes();
}

// ====================================================================== acciones

void VentanaPrincipal::agregar() { agregar(QString()); }

void VentanaPrincipal::agregar(const QString& codigo)
{
    DialogoProducto dlg(stock_->categorias(), stock_->proveedores(), nullptr, this, stock_->columnas());
    if (!codigo.isEmpty()) dlg.fijarCodigo(codigo);
    if (dlg.exec() != QDialog::Accepted) return;
    if (!codigo.isEmpty()) ui->inputBuscar->clear();     // que se vea el producto nuevo en la lista completa
    const Resultado r = stock_->crear(dlg.resultado());          // la cantidad es el stock inicial
    if (!r.ok) {
        QMessageBox::warning(this, tr("No se pudo guardar"), r.error);
        return;
    }
    guardarFoto(r.id, dlg);
    refrescar();
    seleccionar({r.id}, r.id);                    // que quede marcado el producto nuevo
    irAFila(filaDe(r.id), QAbstractItemView::EnsureVisible);
}

void VentanaPrincipal::editar()
{
    const qint64 id = idActual();
    if (id == 0) {
        QMessageBox::information(this, tr("Elegí un producto"), tr("Seleccioná una fila de la tabla primero."));
        return;
    }
    const auto producto = stock_->obtener(id);
    if (!producto) return;
    DialogoProducto dlg(stock_->categorias(), stock_->proveedores(), &*producto, this, stock_->columnas());
    dlg.ponerFoto(stock_->foto(id));
    if (dlg.exec() != QDialog::Accepted) return;
    const Producto nuevo = dlg.resultado();
    Resultado r = stock_->actualizar(nuevo);
    if (r.ok && nuevo.cantidad != producto->cantidad)
        r = stock_->fijarCantidad(id, nuevo.cantidad);   // solo si la persona la cambió: así no pisa ventas hechas mientras tanto
    if (!r.ok) {
        QMessageBox::warning(this, tr("No se pudo guardar"), r.error);
        refrescar();
        return;
    }
    guardarFoto(id, dlg);
    refrescar();
}

// El producto ya quedó guardado: si falla la foto, se avisa y nada más
void VentanaPrincipal::guardarFoto(qint64 id, const DialogoProducto& dlg)
{
    if (!dlg.fotoCambiada()) return;
    const Resultado r = stock_->fijarFoto(id, dlg.foto());
    if (!r.ok) QMessageBox::warning(this, tr("La foto no se guardó"), r.error);
}

void VentanaPrincipal::eliminar()
{
    QList<qint64> ids = idsSeleccionados();
    if (ids.isEmpty() && idActual()) ids << idActual();
    if (ids.isEmpty()) {
        QMessageBox::information(this, tr("Elegí un producto"), tr("Seleccioná una fila de la tabla primero."));
        return;
    }
    // Se borran ya (así el celular se entera aunque se cierre la ventana) y «Deshacer» los trae de vuelta
    // con los datos que tenían (Stock::restaurar), como en el celular
    QList<Producto> eliminados;
    for (qint64 id : ids) {
        const auto p = stock_->obtener(id);
        if (p && stock_->eliminar(id).ok) eliminados << *p;
    }
    refrescar();
    if (eliminados.isEmpty()) return;
    const QString texto = eliminados.size() == 1 ? tr("Se eliminó «%1».").arg(eliminados.first().nombre)
                                                 : tr("Se eliminaron %1 productos.").arg(eliminados.size());
    tema::OpcionesAviso opciones;
    opciones.milisegundos = 7000;
    opciones.textoBoton = tr("Deshacer");
    opciones.alBoton = [this, eliminados] { deshacerEliminar(eliminados); };
    tema::avisar(this, texto, opciones);
}

void VentanaPrincipal::deshacerEliminar(const QList<Producto>& eliminados)
{
    QList<qint64> recuperados;
    QStringList errores;
    for (const Producto& p : eliminados) {
        const Resultado r = stock_->restaurar(p);
        if (r.ok) recuperados << r.id;
        else errores << QStringLiteral("«%1»: %2").arg(p.nombre, r.error);
    }
    refrescar();
    if (!recuperados.isEmpty()) seleccionar(recuperados, recuperados.first());
    if (!errores.isEmpty()) QMessageBox::warning(this, tr("Deshacer"), errores.join(QLatin1Char('\n')));
}

void VentanaPrincipal::codigoLeido(const QString& codigo)
{
    // Un lector de códigos USB escribe el código y aprieta Enter. Si no es de ningún producto, se ofrece crearlo
    if (!pareceCodigo(codigo) || stock_->obtenerPorCodigo(codigo) || !stock_->listar(codigo).isEmpty()) return;
    QMessageBox caja(this);
    caja.setIcon(QMessageBox::Question);
    caja.setWindowTitle(tr("Código nuevo"));
    caja.setText(tr("Ningún producto tiene el código «%1».").arg(codigo));
    QPushButton* crear = caja.addButton(tr("Crear producto con este código"), QMessageBox::AcceptRole);
    caja.addButton(tr("No"), QMessageBox::RejectRole);
    caja.setDefaultButton(crear);
    caja.exec();
    if (caja.clickedButton() != crear) return;
    agregar(codigo);
}

QString VentanaPrincipal::textoResumen() const
{
    QStringList partes{chipTotal_->text()};
    for (const QPushButton* chip : {chipBajos_, chipVencidos_, chipPorVencer_})
        if (!chip->isHidden()) partes << chip->text();
    return partes.join(QStringLiteral(" · "));
}

void VentanaPrincipal::mostrarResumen(int total, bool conMinimo, int bajos, bool conVence, int vencidos, int porVencer)
{
    chipTotal_->setText(tr("%1 productos").arg(total));
    chipBajos_->setText(tr("%1 con stock bajo").arg(bajos));
    chipVencidos_->setText(tr("%1 vencidos").arg(vencidos));
    chipPorVencer_->setText(tr("%1 por vencer").arg(porVencer));
    chipBajos_->setVisible(conMinimo);
    chipVencidos_->setVisible(conVence);
    chipPorVencer_->setVisible(conVence);
    // En color solo si hay alguno (si no, gris)
    const auto pintar = [](QPushButton* chip, int cantidad, tema::Estado estado) {
        const tema::Estado e = cantidad > 0 ? estado : tema::Estado::Neutro;
        const QColor tinta = e == tema::Estado::Neutro ? tema::colores().texto2 : tema::color(e);
        chip->setStyleSheet(QStringLiteral("QPushButton { background: rgba(%1, %2, %3, %4); color: %5; border: 1px solid rgba(%1, %2, %3, 0.35);"
                                           " border-radius: 11px; padding: 2px 10px; min-height: 0; font-weight: 600; }"
                                           "QPushButton:hover { border-color: %5; }")
                                .arg(tinta.red()).arg(tinta.green()).arg(tinta.blue())
                                .arg(e == tema::Estado::Neutro ? 0.08 : 0.16).arg(tinta.name()));
        chip->setEnabled(cantidad > 0);
    };
    pintar(chipBajos_, bajos, tema::Estado::Error);
    pintar(chipVencidos_, vencidos, tema::Estado::Error);
    pintar(chipPorVencer_, porVencer, tema::Estado::Aviso);
}

void VentanaPrincipal::armarEstilo()
{
    // Buscador con lupa y botón para borrarlo
    ui->inputBuscar->addAction(tema::icono(QStringLiteral("buscar"), tema::colores().texto3), QLineEdit::LeadingPosition);
    ui->inputBuscar->setClearButtonEnabled(true);

    // Lo que antes estaba escondido en el menú ☰: a la vista, con ícono
    const auto botonBarra = [this](QAction* accion, const QString& icono) {
        accion->setIcon(tema::icono(icono));
        auto* boton = new QToolButton(this);
        boton->setDefaultAction(accion);
        boton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        boton->setText(accion->text().remove(QStringLiteral("…")).remove(QStringLiteral(" y avisos"))
                           .remove(QStringLiteral(" con el celular")).remove(QStringLiteral(" de la tabla"))
                           .remove(QStringLiteral(" de ventas y compras"))
                           .replace(QStringLiteral("Ventas pendientes de cobro"), QStringLiteral("Pendientes")));
        boton->setToolTip(accion->text());
        ui->layoutSuperior->insertWidget(ui->layoutSuperior->indexOf(ui->btnMenu), boton);
        return boton;
    };
    botonBarra(ui->actionReportes, QStringLiteral("grafico"));
    botonBarra(ui->actionHistorial, QStringLiteral("reloj"));
    btnPendientes_ = botonBarra(ui->actionPendientes, QStringLiteral("dinero"));
    botonBarra(ui->actionCaja, QStringLiteral("cuenta"));
    botonBarra(ui->actionQueComprar, QStringLiteral("compra"));
    botonBarra(ui->actionSincronizar, QStringLiteral("sincronizar"));
    botonBarra(ui->actionColumnas, QStringLiteral("columnas"));
    ui->actionPrecios->setIcon(tema::icono(QStringLiteral("etiqueta")));
    ui->actionRescate->setIcon(tema::icono(QStringLiteral("calendario")));
    ui->actionImportar->setIcon(tema::icono(QStringLiteral("subir")));
    ui->actionExportar->setIcon(tema::icono(QStringLiteral("descargar")));
    ui->actionBackup->setIcon(tema::icono(QStringLiteral("respaldo")));
    ui->actionAcerca->setIcon(tema::icono(QStringLiteral("info")));
    ui->layoutSuperior->insertWidget(ui->layoutSuperior->indexOf(ui->btnMenu), tema::botonModo(this));   // claro / oscuro
    ui->btnMenu->setIcon(tema::icono(QStringLiteral("menu")));
    ui->btnMenu->setText(QString());
    ui->btnMenu->setToolTip(tr("Más opciones: importar, exportar, copia de seguridad…"));
    ui->layoutSuperior->setSpacing(6);

    // Botones de abajo: Venta y Compra destacados (lo que más se usa), Eliminar en rojo
    ui->btnAgregar->setIcon(tema::icono(QStringLiteral("agregar")));
    ui->btnEditar->setIcon(tema::icono(QStringLiteral("editar")));
    ui->btnEliminar->setIcon(tema::icono(QStringLiteral("borrar"), tema::colores().error));
    ui->btnCompra->setIcon(tema::icono(QStringLiteral("compra"), tema::colores().sobreAcento));
    ui->btnVenta->setIcon(tema::icono(QStringLiteral("etiqueta"), tema::colores().sobreAcento));
    tema::marcarPrimario(ui->btnVenta);
    tema::marcarPrimario(ui->btnCompra);
    tema::marcarPeligro(ui->btnEliminar);

    // Atajos de teclado (también en los carteles de ayuda)
    const auto atajo = [this](const QKeySequence& teclas, QWidget* boton, auto funcion) {
        auto* corto = new QShortcut(teclas, this, funcion);
        corto->setContext(Qt::WindowShortcut);
        if (boton) boton->setToolTip((boton->toolTip().isEmpty() ? QString() : boton->toolTip() + QStringLiteral(" "))
                                     + QStringLiteral("(%1)").arg(teclas.toString(QKeySequence::NativeText)));
    };
    atajo(QKeySequence::Find, ui->inputBuscar, [this] { ui->inputBuscar->setFocus(); ui->inputBuscar->selectAll(); });
    atajo(QKeySequence::New, ui->btnAgregar, [this] { agregar(); });
    atajo(QKeySequence(Qt::Key_F2), ui->btnEditar, [this] { editar(); });
    atajo(QKeySequence(Qt::ALT | Qt::Key_V), ui->btnVenta, [this] { venta(); });
    atajo(QKeySequence(Qt::ALT | Qt::Key_C), ui->btnCompra, [this] { compra(); });
    auto* suprimir = new QShortcut(QKeySequence::Delete, ui->tablaProductos, [this] { eliminar(); });
    suprimir->setContext(Qt::WidgetShortcut);
    ui->btnEliminar->setToolTip(tr("Eliminar los productos seleccionados (Supr)"));
    // Esc en el buscador: lo borra y vuelve a la lista completa
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), ui->inputBuscar, [this] { ui->inputBuscar->clear(); });
    escape->setContext(Qt::WidgetShortcut);

    // Aviso de arriba (poco stock, vencidos): recuadro de color
    const auto estiloAvisos = [this] {
        const QColor a = tema::colores().aviso;
        ui->labelAvisos->setStyleSheet(QStringLiteral("QLabel { background: rgba(%1, %2, %3, 0.12); border: 1px solid rgba(%1, %2, %3, 0.4);"
                                                      " border-radius: 8px; padding: 6px 12px; color: %4; }")
                                           .arg(a.red()).arg(a.green()).arg(a.blue()).arg(tema::colores().texto.name()));
    };
    estiloAvisos();
    // Al cambiar de modo: el recuadro de avisos, los chips de abajo y los colores de las filas
    tema::alCambiarModo(this, [this, estiloAvisos] { estiloAvisos(); refrescar(); });

    // La tabla va dentro de una pila: cuando no hay nada para mostrar, se ve el estado vacío
    pilaTabla_ = new QStackedWidget(this);
    const int lugar = ui->layoutPrincipal->indexOf(ui->tablaProductos);
    ui->layoutPrincipal->insertWidget(lugar, pilaTabla_, 1);
    pilaTabla_->addWidget(ui->tablaProductos);
    vacio_ = new tema::EstadoVacio(QStringLiteral("paquete"), QString(), QString(), QString(), pilaTabla_);
    pilaTabla_->addWidget(vacio_);
    connect(vacio_, &tema::EstadoVacio::accion, this, [this] {
        if (ui->inputBuscar->text().isEmpty()) agregar();
        else ui->inputBuscar->clear();
    });
    ui->tablaProductos->verticalHeader()->setDefaultSectionSize(ui->tablaProductos->fontMetrics().height() + 12);

    // Resumen de abajo como «chips»: los de avisos abren la lista de avisos
    chipTotal_ = new QLabel(this);
    tema::marcarChip(chipTotal_, tema::Estado::Neutro);
    statusBar()->addWidget(chipTotal_);
    const auto chip = [this] {
        auto* boton = new QPushButton(this);
        boton->setCursor(Qt::PointingHandCursor);
        boton->setToolTip(tr("Ver la lista de avisos"));
        connect(boton, &QPushButton::clicked, this, [this] { abrirReportes(true); });
        statusBar()->addWidget(boton);
        return boton;
    };
    chipBajos_ = chip();
    chipVencidos_ = chip();
    chipPorVencer_ = chip();
    statusBar()->setStyleSheet(QStringLiteral("QStatusBar::item { border: none; } QStatusBar { padding: 2px 6px; }"));
}

void VentanaPrincipal::venta() { operacion(TipoOperacion::Venta); }
void VentanaPrincipal::compra() { operacion(TipoOperacion::Compra); }

void VentanaPrincipal::operacion(TipoOperacion tipo)
{
    QList<qint64> ids = idsSeleccionados();
    if (ids.isEmpty() && idActual()) ids << idActual();

    DialogoOperacion dlg(tipo, stock_->listar(), ids, this);    // dentro se pueden agregar más productos con el buscador
    dlg.ofrecerClientes(stock_->clientes());
    if (dlg.exec() != QDialog::Accepted) return;

    const ResultadoOperacion r = stock_->registrarOperacion(tipo, dlg.lineas(), dlg.datosVenta());
    if (!r.ok) {
        QMessageBox::warning(this, tipo == TipoOperacion::Venta ? tr("No se pudo registrar la venta") : tr("No se pudo registrar la compra"),
                             r.error + QStringLiteral("\n\n") + tr("No se modificó el stock de ningún producto."));
        return;
    }
    refrescar();
    if (dlg.datosVenta().pendiente) {
        const QString cliente = dlg.datosVenta().cliente, importe = formatearPrecio(r.total);
        statusBar()->showMessage(tr("Pendiente de cobro: %1 debe %2").arg(cliente, importe), 8000);
        QMessageBox::information(this, tr("Venta pendiente de cobro"),
                                 tr("%1 se lleva los productos y debe %2.\n\nCuando te pague, entrá a «Pendientes» (arriba) y tocá «Cobrar».")
                                     .arg(cliente, importe));
    } else if (tipo == TipoOperacion::Venta) {
        statusBar()->showMessage(tr("Venta registrada: %1").arg(formatearPrecio(r.total)), 8000);
        QMessageBox::information(this, tr("Venta registrada"), tr("Total de la venta: %1").arg(formatearPrecio(r.total)));
    } else {
        statusBar()->showMessage(tr("Compra registrada: el stock ya está actualizado."), 8000);
    }
}

void VentanaPrincipal::importarExcel()
{
    const QString ruta = QFileDialog::getOpenFileName(this, tr("Importar desde Excel"), QString(), tr("Planillas de Excel (*.xlsx *.xlsm)"));
    if (ruta.isEmpty()) return;
    const LecturaPlanilla lectura = leerPlanilla(ruta);
    if (!lectura.ok) {
        QMessageBox::critical(this, tr("No se pudo leer el archivo"), lectura.error);
        return;
    }
    if (lectura.productos.isEmpty()) {
        QMessageBox::information(this, tr("Importar"), tr("No encontré productos en la planilla."));
        return;
    }
    const auto [nuevos, existentes] = stock_->previsualizarImportacion(lectura.productos);
    int sinPrecio = 0;
    for (const ProductoImportado& p : lectura.productos) if (p.precios.isEmpty()) ++sinPrecio;
    QStringList detalle = lectura.avisos;
    if (sinPrecio) detalle << tr("%1 productos no tienen ningún precio en la planilla.").arg(sinPrecio);

    QMessageBox caja(this);
    caja.setIcon(QMessageBox::Question);
    caja.setWindowTitle(tr("Importar desde Excel"));
    caja.setText(tr("Se encontraron %1 productos:\n\n  • %2 nuevos (se agregan con cantidad 0)\n"
                    "  • %3 que ya existen (se actualizan precios, proveedor, vencimiento y medida; la cantidad no se toca)\n\n¿Importar?")
                     .arg(lectura.productos.size()).arg(nuevos).arg(existentes));
    if (!detalle.isEmpty()) {
        caja.setInformativeText(tr("Hay %1 avisos: tocá «Mostrar detalles» para verlos.").arg(detalle.size()));
        caja.setDetailedText(detalle.join(QLatin1Char('\n')));
    }
    caja.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    caja.setDefaultButton(QMessageBox::No);
    if (caja.exec() != QMessageBox::Yes) return;

    const QString copia = QFileInfo(stock_->ruta()).absolutePath() + QStringLiteral("/backups/antes_de_importar_%1.db")
                              .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    if (stock_->ruta() != QLatin1String(":memory:")) stock_->backup(copia);    // copia automática, por las dudas
    const auto [agregados, actualizados] = stock_->importar(lectura.productos);
    refrescar();
    QMessageBox::information(this, tr("Importación terminada"),
                             tr("Se agregaron %1 productos y se actualizaron %2.").arg(agregados).arg(actualizados));
}

void VentanaPrincipal::exportarCsv()
{
    const QString ruta = QFileDialog::getSaveFileName(this, tr("Exportar stock"), QStringLiteral("stock.csv"), tr("CSV (*.csv)"));
    if (ruta.isEmpty()) return;
    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("No se pudo exportar"), archivo.errorString());
        return;
    }
    archivo.write(csvDeProductos(stock_->listar(), columnasPropias()));   // el mismo CSV que en el celular (nucleo/util)
    statusBar()->showMessage(tr("Exportado en %1").arg(ruta), 5000);
}

void VentanaPrincipal::hacerBackup()
{
    const QString destino = QFileInfo(stock_->ruta()).absolutePath() + QStringLiteral("/backups/stock_%1.db")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const Resultado r = stock_->backup(destino);
    if (!r.ok) QMessageBox::warning(this, tr("Copia de seguridad"), r.error);
    else QMessageBox::information(this, tr("Copia de seguridad"), tr("Copia guardada en:\n%1").arg(destino));
}

void VentanaPrincipal::acercaDe()
{
    QMessageBox::about(this, tr("Acerca de"),
        tr("<h3>Gestor de Stock %1</h3><p>Hecho con Qt6 y SQLite.</p><p>Los datos se guardan en:<br><code>%2</code></p>")
            .arg(QStringLiteral(GS_VERSION), stock_->ruta().toHtmlEscaped()));
}

// ====================================================================== copiar y pegar renglones

void VentanaPrincipal::copiar()
{
    QList<qint64> ids = idsSeleccionadosEnOrden();
    if (ids.isEmpty() && idActual()) ids << idActual();
    if (ids.isEmpty()) {
        statusBar()->showMessage(tr("Seleccioná uno o más renglones para copiar."), 5000);
        return;
    }
    QList<Producto> productos;
    for (qint64 id : ids) {
        if (const auto p = stock_->obtener(id)) productos << *p;
    }
    // Dos versiones: texto para Excel/WhatsApp/etc. y una completa para pegar en este mismo programa
    auto* datos = new QMimeData;
    const QList<Columna> propias = columnasPropias();
    datos->setText(productosATexto(productos, propias));
    datos->setData(QLatin1String(MIME_PRODUCTOS), productosAJson(productos, propias));
    QApplication::clipboard()->setMimeData(datos);
    statusBar()->showMessage(productos.size() == 1 ? tr("Se copió 1 renglón.")
                                                   : tr("Se copiaron %1 renglones.").arg(productos.size()), 5000);
}

void VentanaPrincipal::pegar()
{
    const QMimeData* datos = QApplication::clipboard()->mimeData();
    QList<Producto> productos;
    QStringList avisos;
    const bool copiadosDeAca = datos && datos->hasFormat(QLatin1String(MIME_PRODUCTOS));
    if (copiadosDeAca) {
        productos = productosDesdeJson(datos->data(QLatin1String(MIME_PRODUCTOS)), columnasPropias());
        for (Producto& p : productos) p.cantidad = 0;     // es una copia: un producto nuevo, todavía sin stock
    } else if (datos && datos->hasText()) {
        const LecturaPortapapeles lectura = productosDesdeTexto(datos->text(), columnasPropias());
        productos = lectura.productos;
        avisos = lectura.avisos;
    }
    if (productos.isEmpty()) {
        QMessageBox::information(this, tr("Pegar"),
                                 tr("En el portapapeles no hay renglones de productos para pegar.\n\n"
                                    "Copiá renglones de esta tabla, o de una planilla que tenga la columna «Nombre»."));
        return;
    }

    QStringList nombres;
    for (int i = 0; i < productos.size() && i < 10; ++i) nombres << QStringLiteral("• ") + productos[i].nombre;
    if (productos.size() > 10) nombres << tr("… y %1 más").arg(productos.size() - 10);

    QMessageBox caja(this);
    caja.setIcon(QMessageBox::Question);
    caja.setWindowTitle(tr("Pegar renglones"));
    caja.setText((productos.size() == 1 ? tr("¿Agregar este producto nuevo?")
                                        : tr("¿Agregar estos %1 productos nuevos?").arg(productos.size()))
                 + QStringLiteral("\n\n") + nombres.join(QLatin1Char('\n')));
    caja.setInformativeText(copiadosDeAca
                                ? tr("Se agregan como copias, con cantidad 0. Si un código ya existe, la copia queda sin código.")
                                : tr("Si un código ya existe, el producto nuevo queda sin código."));
    if (!avisos.isEmpty()) caja.setDetailedText(avisos.join(QLatin1Char('\n')));
    caja.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    caja.setDefaultButton(QMessageBox::Yes);
    if (caja.exec() != QMessageBox::Yes) return;

    QList<qint64> nuevos;
    QStringList errores;
    int sinCodigo = 0;
    for (Producto p : productos) {
        p.id = 0;
        Resultado r = stock_->crear(p);
        if (!r.ok && !p.codigo.isEmpty()) {           // el código ya existe (es único): se pega sin código
            p.codigo.clear();
            r = stock_->crear(p);
            if (r.ok) ++sinCodigo;
        }
        if (r.ok) nuevos << r.id;
        else errores << QStringLiteral("%1: %2").arg(p.nombre, r.error);
    }

    refrescar();
    if (!nuevos.isEmpty()) {                          // quedan marcados los productos recién pegados
        seleccionar(nuevos, nuevos.first());
        irAFila(filaDe(nuevos.first()), QAbstractItemView::EnsureVisible);
    }
    QString mensaje = nuevos.size() == 1 ? tr("Se pegó 1 producto.") : tr("Se pegaron %1 productos.").arg(nuevos.size());
    if (sinCodigo) mensaje += QLatin1Char(' ') + tr("%1 quedaron sin código porque ya existía.").arg(sinCodigo);
    statusBar()->showMessage(mensaje, 8000);
    if (!errores.isEmpty())
        QMessageBox::warning(this, tr("Pegar renglones"), tr("No se pudieron pegar:\n%1").arg(errores.join(QLatin1Char('\n'))));
}

// ====================================================================== columnas

int VentanaPrincipal::columnaDe(const char* clave) const
{
    for (int i = 0; i < cols_.size(); ++i) if (cols_[i].clave == QLatin1String(clave)) return i;
    return -1;
}

int VentanaPrincipal::columnaDeUuid(const QString& uuid) const
{
    if (uuid.isEmpty()) return -1;
    for (int i = 0; i < cols_.size(); ++i) if (cols_[i].uuid == uuid) return i;
    return -1;
}

QList<Columna> VentanaPrincipal::columnasPropias() const
{
    QList<Columna> propias;
    for (const Columna& c : stock_->columnas()) if (c.propia()) propias << c;
    return propias;
}

// Lo que se ve en cada celda y el valor con el que se ordena la columna
void VentanaPrincipal::valorDeCelda(const Producto& p, const Columna& c, QString* texto, QVariant* orden) const
{
    const QString k = c.clave;
    if (k == QLatin1String(CLAVE_CODIGO)) {
        *texto = p.codigo;
        *orden = p.codigo.toLower();
    } else if (k == QLatin1String(CLAVE_NOMBRE)) {
        *texto = p.nombre;
        *orden = p.nombre.toLower();
    } else if (k == QLatin1String(CLAVE_PRECIOS)) {
        double menorPrecio = 0;
        if (!p.precios.isEmpty()) {
            menorPrecio = p.precios.first().precio;
            for (const Precio& pr : p.precios) menorPrecio = qMin(menorPrecio, pr.precio);
        }
        *texto = textoPrecios(p.precios);
        *orden = menorPrecio;
    } else if (k == QLatin1String(CLAVE_CATEGORIA)) {
        *texto = p.categoria;
        *orden = p.categoria.toLower();
    } else if (k == QLatin1String(CLAVE_PROVEEDOR)) {
        *texto = p.proveedor;
        *orden = p.proveedor.toLower();
    } else if (k == QLatin1String(CLAVE_CANTIDAD)) {
        *texto = QString::number(p.cantidad);
        *orden = p.cantidad;
    } else if (k == QLatin1String(CLAVE_MEDIDA)) {
        *texto = p.medidaBolsa;
        *orden = p.medidaBolsa.toLower();
    } else if (k == QLatin1String(CLAVE_VENCIMIENTO)) {
        *texto = p.vencimiento.isEmpty() ? QString() : QDate::fromString(p.vencimiento, Qt::ISODate).toString(QStringLiteral("dd/MM/yyyy"));
        *orden = p.vencimiento.isEmpty() ? QStringLiteral("9999-12-31") : p.vencimiento;   // sin vencimiento queda al final
    } else if (k == QLatin1String(CLAVE_STOCK_MIN)) {
        *texto = QString::number(p.stockMinimo);
        *orden = p.stockMinimo;
    } else if (k == QLatin1String(CLAVE_NOTAS)) {
        *texto = p.notas.simplified();
        *orden = p.notas.toLower();
    } else {                                             // una columna propia
        const QString valor = p.extra.value(c.uuid);
        *texto = textoValorColumna(c.tipo, valor);
        *orden = valorOrdenColumna(c.tipo, valor);
    }
}

// Si lo que dice la base ya no es lo que muestra la tabla (otra columna, otro título, otro orden), se rearma.
// Devuelve true si hubo que rearmar.
bool VentanaPrincipal::actualizarColumnas()
{
    QVector<Columna> nuevas;
    for (const Columna& c : stock_->columnas()) if (c.visible) nuevas << c;
    bool igual = nuevas.size() == cols_.size();
    for (int i = 0; igual && i < nuevas.size(); ++i)
        igual = nuevas[i].uuid == cols_[i].uuid && nuevas[i].nombre == cols_[i].nombre && nuevas[i].tipo == cols_[i].tipo;
    if (igual) return false;
    reconstruirColumnas(nuevas);
    return true;
}

void VentanaPrincipal::reconstruirColumnas(const QVector<Columna>& nuevas)
{
    auto* tabla = ui->tablaProductos;
    auto* cabecera = tabla->horizontalHeader();
    armando_ = true;
    modelo_->removeRows(0, modelo_->rowCount());
    cols_ = nuevas;
    modelo_->setColumnCount(cols_.size());
    QStringList titulos;
    for (const Columna& c : cols_) titulos << c.nombre;
    modelo_->setHorizontalHeaderLabels(titulos);
    for (int v = 0; v < cabecera->count(); ++v) {         // los títulos vuelven a su lugar: el orden ya lo da la base
        const int logica = cabecera->logicalIndex(v);
        if (logica != v) cabecera->moveSection(cabecera->visualIndex(v), v);
    }
    for (int i = 0; i < cols_.size(); ++i)
        tabla->setColumnWidth(i, ajustes_->value(QStringLiteral("tabla/ancho/") + cols_[i].uuid, anchoPorDefecto(cols_[i])).toInt());
    // La tabla sigue ordenada por la misma columna (por cuál es, no por el número de columna)
    int seccion = columnaDeUuid(uuidOrden_);
    if (seccion < 0) seccion = columnaDe(CLAVE_NOMBRE);
    if (seccion < 0) seccion = 0;
    cabecera->setSortIndicator(seccion, sentidoOrden_);
    armando_ = false;
}

// Se arrastró un título: se guarda el nuevo orden (las columnas ocultas conservan su lugar)
void VentanaPrincipal::columnaMovida()
{
    if (armando_) return;
    auto* cabecera = ui->tablaProductos->horizontalHeader();
    QList<qint64> enOrden;
    for (int v = 0; v < cabecera->count(); ++v) {
        const int logica = cabecera->logicalIndex(v);
        if (logica >= 0 && logica < cols_.size()) enOrden << cols_[logica].id;
    }
    QList<qint64> completa;
    int k = 0;
    for (const Columna& c : stock_->columnas()) completa << (c.visible && k < enOrden.size() ? enOrden[k++] : c.id);
    stock_->ordenarColumnas(completa);
    refrescar();
}

void VentanaPrincipal::menuEncabezado(const QPoint& pos)
{
    auto* cabecera = ui->tablaProductos->horizontalHeader();
    const int seccion = cabecera->logicalIndexAt(pos);
    QMenu menu(this);
    if (seccion >= 0 && seccion < cols_.size()) {
        const Columna c = cols_[seccion];
        connect(menu.addAction(tr("Renombrar «%1»…").arg(c.nombre)), &QAction::triggered, this, [this, c] {
            if (DialogoColumnas::pedirRenombrar(*stock_, c, this)) refrescar();
        });
        QAction* ocultar = menu.addAction(tr("Ocultar esta columna"));
        ocultar->setEnabled(c.clave != QLatin1String(CLAVE_NOMBRE));            // el nombre siempre se ve
        connect(ocultar, &QAction::triggered, this, [this, c] {
            const Resultado r = stock_->mostrarColumna(c.id, false);
            if (!r.ok) QMessageBox::warning(this, tr("Ocultar columna"), r.error);
            refrescar();
        });
        connect(menu.addAction(tr("Eliminar esta columna…")), &QAction::triggered, this, [this, c] {
            if (DialogoColumnas::pedirEliminar(*stock_, c, this)) refrescar();
        });
        menu.addSeparator();
    }
    connect(menu.addAction(tr("Agregar columna…")), &QAction::triggered, this, [this] {
        if (DialogoColumnas::pedirAgregar(*stock_, this)) refrescar();
    });
    connect(menu.addAction(tr("Columnas de la tabla…")), &QAction::triggered, this, &VentanaPrincipal::columnas);
    menu.exec(cabecera->mapToGlobal(pos));
}

void VentanaPrincipal::columnas()
{
    DialogoColumnas dlg(*stock_, this);
    dlg.exec();
    if (dlg.huboCambios()) refrescar();
}

void VentanaPrincipal::abrirSincronizacion()
{
    DialogoSincronizacion dlg(*stock_, *servidor_, ajustes_, this);
    dlg.exec();
}

void VentanaPrincipal::historial()
{
    DialogoHistorial dialogo(*stock_, this);
    dialogo.exec();
    if (dialogo.huboCambios()) refrescar();       // se anuló algo: cambió el stock
}

void VentanaPrincipal::pendientes()
{
    DialogoPendientes dialogo(*stock_, this);
    dialogo.exec();
    refrescar();                                  // el número del botón y, si se anuló algo, el stock
}

void VentanaPrincipal::cierreDeCaja()
{
    DialogoCaja(*stock_, this).exec();
}

void VentanaPrincipal::cambiarPrecios()
{
    DialogoPrecios dialogo(*stock_, ajustes_, this);
    dialogo.exec();
    if (dialogo.huboCambios()) refrescar();
}

void VentanaPrincipal::queComprar()
{
    DialogoCompras(*stock_, ajustes_, this).exec();
}

void VentanaPrincipal::actualizarPendientes()
{
    if (!btnPendientes_) return;
    const int cuantas = stock_->cantidadSinCobrar();
    btnPendientes_->setText(cuantas ? tr("Pendientes (%1)").arg(cuantas) : tr("Pendientes"));
}

void VentanaPrincipal::abrirReportes(bool avisos)
{
    DialogoReportes dialogo(*stock_, avisos ? DialogoReportes::Pestana::Avisos : DialogoReportes::Pestana::Reportes, this);
    dialogo.exec();
}

void VentanaPrincipal::actualizarAvisos()
{
    const QList<Alerta> avisos = stock_->alertas();
    if (avisos.isEmpty()) {
        ui->labelAvisos->hide();
        return;
    }
    int poco = 0, vencidos = 0, porVencer = 0;
    for (const Alerta& a : avisos) {
        if (a.tipo == Alerta::Tipo::StockBajo) ++poco;
        else if (a.tipo == Alerta::Tipo::Vencido) ++vencidos;
        else ++porVencer;
    }
    QStringList partes;
    if (poco) partes << tr("%n con poco stock", nullptr, poco);
    if (vencidos) partes << tr("%n vencido(s)", nullptr, vencidos);
    if (porVencer) partes << tr("%n por vencer", nullptr, porVencer);
    ui->labelAvisos->setText(QStringLiteral("%1 · <a href=\"avisos\" style=\"color:%2\">Ver los avisos</a>")
                                 .arg(partes.join(QStringLiteral(" · ")), tema::colores().acento.name()));
    ui->labelAvisos->show();
}
