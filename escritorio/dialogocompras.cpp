#include "Tema.h"
#include "dialogocompras.h"
#include "ui_dialogo_compras.h"

#include "db.h"
#include "util.h"

#include <QClipboard>
#include <QEvent>
#include <QGuiApplication>
#include <QHeaderView>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>

namespace {
enum ColumnaTabla { ColProducto, ColVende, ColQuedan, ColPedir };
constexpr int ROL_PROVEEDOR = Qt::UserRole + 1;
const QLatin1String AJUSTE_SEMANAS("compras/semanas");
constexpr int SEMANAS_POR_DEFECTO = 2;
}

DialogoCompras::DialogoCompras(Stock& stock, QSettings* ajustes, QWidget* parent)
    : QDialog(parent), ui(new Ui::DialogoCompras), stock_(stock), ajustes_(ajustes)
{
    ui->setupUi(this);
    for (const auto& [texto, semanas] : {std::pair{tr("1 semana"), 1}, {tr("2 semanas"), 2}, {tr("1 mes"), 4}, {tr("2 meses"), 8}})
        ui->comboSemanas->addItem(texto, semanas);
    const int guardadas = ui->comboSemanas->findData(ajustes_->value(AJUSTE_SEMANAS, SEMANAS_POR_DEFECTO).toInt());
    ui->comboSemanas->setCurrentIndex(guardadas >= 0 ? guardadas : ui->comboSemanas->findData(SEMANAS_POR_DEFECTO));

    ui->listaProveedores->setIconSize(QSize(16, 16));
    auto* tabla = ui->tablaProductos;
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(ColProducto, QHeaderView::Stretch);
    for (int c : {ColVende, ColQuedan}) tabla->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    tabla->setColumnWidth(ColPedir, 110);

    ui->btnCopiar->setIcon(tema::icono(QStringLiteral("pegar"), tema::colores().sobreAcento));
    tema::marcarPrimario(ui->btnCopiar);
    ui->btnCopiar->setDefault(true);
    ui->buttonBox->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));

    connect(ui->comboSemanas, &QComboBox::currentIndexChanged, this, [this] {
        ajustes_->setValue(AJUSTE_SEMANAS, ui->comboSemanas->currentData().toInt());
        copiados_.clear();                               // las cantidades son otras
        cargar();
    });
    connect(ui->listaProveedores, &QListWidget::currentRowChanged, this, [this] { mostrarProveedor(); });
    connect(ui->btnCopiar, &QPushButton::clicked, this, &DialogoCompras::copiar);
    cargar();
}

DialogoCompras::~DialogoCompras()
{
    delete ui;
}

QListWidget* DialogoCompras::proveedores() const { return ui->listaProveedores; }
QSpinBox* DialogoCompras::spinPedir(int fila) const { return qobject_cast<QSpinBox*>(ui->tablaProductos->cellWidget(fila, ColPedir)); }
QString DialogoCompras::textoResumen() const { return ui->labelResumen->text(); }

int DialogoCompras::cantidad(const ProductoAPedir& p) const { return corregidas_.value(p.productoId, p.pedir); }

QString DialogoCompras::proveedorElegido() const
{
    const QListWidgetItem* item = ui->listaProveedores->currentItem();
    return item ? item->data(ROL_PROVEEDOR).toString() : QString();
}

QList<const ProductoAPedir*> DialogoCompras::productosDe(const QString& proveedor) const
{
    QList<const ProductoAPedir*> lista;
    for (const ProductoAPedir& p : productos_) if (p.proveedor == proveedor) lista << &p;
    return lista;
}

void DialogoCompras::cargar()
{
    const bool habiaElegido = ui->listaProveedores->currentItem();   // «Sin proveedor» también es un texto vacío
    const QString elegido = proveedorElegido();
    productos_ = stock_.queComprar(ui->comboSemanas->currentData().toInt());

    int fila = 0;
    {
        const QSignalBlocker sinAvisar(ui->listaProveedores);
        ui->listaProveedores->clear();
        for (const ProductoAPedir& p : productos_) {     // ya vienen ordenados por proveedor
            const int ultima = ui->listaProveedores->count() - 1;
            if (ultima >= 0 && ui->listaProveedores->item(ultima)->data(ROL_PROVEEDOR).toString() == p.proveedor) continue;
            auto* item = new QListWidgetItem(ui->listaProveedores);
            item->setData(ROL_PROVEEDOR, p.proveedor);
            item->setSizeHint(QSize(0, fontMetrics().height() + 12));      // igual con la tilde o sin ella
            if (habiaElegido && p.proveedor == elegido) fila = ultima + 1;
            actualizarProveedor(ultima + 1);
        }
        ui->listaProveedores->setCurrentRow(productos_.isEmpty() ? -1 : fila);
    }
    const bool hay = !productos_.isEmpty();
    ui->listaProveedores->setVisible(hay);
    ui->tablaProductos->setVisible(hay);
    ui->labelResumen->setText(hay
        ? tr("Sale de lo que se vendió en las últimas 8 semanas y de lo que queda. Podés corregir las cantidades antes de copiar el pedido.")
        : tr("Por ahora no hace falta pedir nada: con lo que hay alcanza para %1, según lo que se vendió en las últimas 8 semanas.")
              .arg(ui->comboSemanas->currentText()));
    ui->labelResumen->setAlignment(hay ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignLeft | Qt::AlignTop);
    mostrarProveedor();
}

void DialogoCompras::mostrarProveedor()
{
    auto* tabla = ui->tablaProductos;
    const QList<const ProductoAPedir*> lista = productos_.isEmpty() ? QList<const ProductoAPedir*>() : productosDe(proveedorElegido());
    tabla->setRowCount(0);
    tabla->setRowCount(int(lista.size()));
    for (int f = 0; f < lista.size(); ++f) {
        const ProductoAPedir& p = *lista.at(f);
        auto* nombre = new QTableWidgetItem(p.otroProveedor.isEmpty() ? p.nombre : tr("%1  (o %2)").arg(p.nombre, p.otroProveedor));
        nombre->setToolTip(nombre->text());
        tabla->setItem(f, ColProducto, nombre);
        auto* vende = new QTableWidgetItem(textoRitmo(p.vendidas, p.dias));
        if (p.vendidas > 0) vende->setToolTip(tr("Se vendieron %1 en %2 días con stock").arg(p.vendidas).arg(p.dias));
        tabla->setItem(f, ColVende, vende);
        auto* quedan = new QTableWidgetItem(p.minimo > 0 ? tr("%1 (mín. %2)").arg(p.quedan).arg(p.minimo) : QString::number(p.quedan));
        if (p.quedan == 0) quedan->setForeground(tema::color(tema::Estado::Error));
        tabla->setItem(f, ColQuedan, quedan);

        auto* pedir = new QSpinBox;
        pedir->setRange(0, 99999);                       // 0: no va en el pedido (sin texto especial: no dejaba escribir encima)
        pedir->setValue(cantidad(p));
        pedir->setFocusPolicy(Qt::StrongFocus);
        pedir->installEventFilter(this);                 // la rueda desplaza la lista, no cambia la cantidad
        connect(pedir, &QSpinBox::valueChanged, this, [this, id = p.productoId](int valor) {
            corregidas_.insert(id, valor);
            copiados_.remove(proveedorElegido());        // lo copiado ya no es esto
            actualizarProveedor(ui->listaProveedores->currentRow());
            actualizarBoton();
        });
        tabla->setCellWidget(f, ColPedir, pedir);
    }
    actualizarBoton();
}

void DialogoCompras::actualizarProveedor(int fila)
{
    QListWidgetItem* item = ui->listaProveedores->item(fila);
    if (!item) return;
    const QString proveedor = item->data(ROL_PROVEEDOR).toString();
    int cuantos = 0;
    for (const ProductoAPedir* p : productosDe(proveedor)) if (cantidad(*p) > 0) ++cuantos;
    const QString nombre = proveedor.isEmpty() ? tr("Sin proveedor") : proveedor;
    item->setText(QStringLiteral("%1 (%2)").arg(nombre).arg(cuantos));
    item->setToolTip(nombre);
    item->setIcon(copiados_.contains(proveedor) ? tema::icono(QStringLiteral("listo"), tema::colores().acento) : QIcon());
}

void DialogoCompras::actualizarBoton()
{
    const QString proveedor = proveedorElegido();
    bool hay = false;
    if (!productos_.isEmpty()) for (const ProductoAPedir* p : productosDe(proveedor)) hay = hay || cantidad(*p) > 0;
    ui->btnCopiar->setEnabled(hay);
    ui->labelEstado->setText(hay && copiados_.contains(proveedor) ? tr("Pedido copiado: pegalo en WhatsApp.") : QString());
}

void DialogoCompras::copiar()
{
    const QString proveedor = proveedorElegido();
    QList<QPair<QString, int>> pedido;
    for (const ProductoAPedir* p : productosDe(proveedor)) pedido.append({p->nombre, cantidad(*p)});
    const QString texto = textoPedido(pedido);
    if (texto.isEmpty()) return;
    QGuiApplication::clipboard()->setText(texto);
    copiados_.insert(proveedor);
    actualizarProveedor(ui->listaProveedores->currentRow());
    actualizarBoton();
}

bool DialogoCompras::eventFilter(QObject* objeto, QEvent* evento)
{
    if (evento->type() == QEvent::Wheel && qobject_cast<QSpinBox*>(objeto)) {
        evento->ignore();                                // sigue de largo hasta la tabla
        return true;
    }
    return QDialog::eventFilter(objeto, evento);
}
