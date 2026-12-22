#include "Tema.h"
#include "dialogopendientes.h"
#include "ui_dialogo_pendientes.h"

#include "db.h"
#include "util.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
enum ColumnaArbol { ColCliente, ColDetalle, ColTotal };
constexpr int ROL_ID = Qt::UserRole + 1;         // el id de la venta (en la fila del cliente no hay)
constexpr int ROL_CLIENTE = Qt::UserRole + 2;    // el nombre sin tildes ni mayúsculas, para volver a elegirlo al recargar

QString fechaTexto(const QString& iso, const QString& formato)
{
    const QDateTime f = QDateTime::fromString(iso, Qt::ISODate);
    return f.isValid() ? QLocale().toString(f, formato) : iso;
}

// ¿Cómo pagó? Devuelve false si se canceló. Acá el medio es obligatorio: cobrar es justamente anotar eso.
bool preguntarMedioPago(QWidget* padre, const QString& texto, QString* medio)
{
    QDialog d(padre);
    d.setObjectName(QStringLiteral("dialogoCobrar"));
    d.setWindowTitle(QObject::tr("Cobrar"));
    auto* columna = new QVBoxLayout(&d);
    auto* pregunta = new QLabel(texto);
    pregunta->setTextFormat(Qt::PlainText);
    pregunta->setWordWrap(true);
    pregunta->setMinimumWidth(360);
    columna->addWidget(pregunta);
    auto* combo = new QComboBox;
    combo->setObjectName(QStringLiteral("comboMedioCobro"));
    combo->setEditable(true);
    combo->addItems(mediosDePago());
    combo->setCurrentIndex(-1);
    combo->lineEdit()->setPlaceholderText(QObject::tr("¿Cómo te pagaron?"));
    columna->addWidget(combo);
    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* cobrar = botones->button(QDialogButtonBox::Ok);
    cobrar->setText(QObject::tr("Cobrar"));
    cobrar->setEnabled(false);
    botones->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Cancelar"));
    columna->addWidget(botones);
    QObject::connect(combo, &QComboBox::currentTextChanged, cobrar, [cobrar](const QString& t) { cobrar->setEnabled(!t.trimmed().isEmpty()); });
    QObject::connect(botones, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(botones, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    *medio = combo->currentText().simplified();
    return true;
}
}

DialogoPendientes::DialogoPendientes(Stock& stock, QWidget* parent)
    : QDialog(parent), ui(new Ui::DialogoPendientes), stock_(stock)
{
    ui->setupUi(this);
    auto* cabecera = ui->arbol->header();
    cabecera->setStretchLastSection(false);
    cabecera->setSectionResizeMode(ColDetalle, QHeaderView::Stretch);
    ui->arbol->setColumnWidth(ColCliente, 250);
    ui->arbol->setColumnWidth(ColTotal, 130);
    ui->btnCobrar->setIcon(tema::icono(QStringLiteral("dinero"), tema::colores().sobreAcento));
    tema::marcarPrimario(ui->btnCobrar);
    ui->btnAnular->setIcon(tema::icono(QStringLiteral("deshacer")));
    tema::marcarPeligro(ui->btnAnular);
    ui->btnAnular->setAutoDefault(false);      // Enter es «Cobrar», nunca «Anular»
    ui->btnCobrar->setDefault(true);
    ui->buttonBox->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));

    connect(ui->arbol, &QTreeWidget::currentItemChanged, this, [this] { actualizarBotones(); });
    connect(ui->btnCobrar, &QPushButton::clicked, this, &DialogoPendientes::cobrarElegidas);
    connect(ui->btnAnular, &QPushButton::clicked, this, &DialogoPendientes::anularElegida);
    cargar();
}

DialogoPendientes::~DialogoPendientes()
{
    delete ui;
}

QTreeWidget* DialogoPendientes::arbol() const { return ui->arbol; }
QString DialogoPendientes::textoResumen() const { return ui->labelResumen->text(); }

void DialogoPendientes::elegir(int cliente, int venta)
{
    QTreeWidgetItem* item = ui->arbol->topLevelItem(cliente);
    if (item && venta >= 0) item = item->child(venta);
    if (item) ui->arbol->setCurrentItem(item);
}

const Operacion* DialogoPendientes::operacion(qint64 id) const
{
    for (const Operacion& o : pendientes_) if (o.id == id) return &o;
    return nullptr;
}

void DialogoPendientes::cargar()
{
    const QTreeWidgetItem* actual = ui->arbol->currentItem();
    while (actual && actual->parent()) actual = actual->parent();
    const QString elegido = actual ? actual->data(ColCliente, ROL_CLIENTE).toString() : QString();

    pendientes_ = stock_.pendientesDeCobro();
    ui->arbol->clear();
    // «Juana Pérez» y «juana perez» son la misma; en orden alfabético
    QMap<QString, QList<const Operacion*>> porCliente;
    double total = 0;
    for (const Operacion& o : pendientes_) {
        porCliente[normalizarBusqueda(o.cliente)] << &o;
        total += o.total;
    }
    for (auto it = porCliente.cbegin(); it != porCliente.cend(); ++it) {
        double debe = 0;
        for (const Operacion* o : it.value()) debe += o->total;
        auto* cliente = new QTreeWidgetItem(ui->arbol);
        cliente->setText(ColCliente, it.value().last()->cliente);
        cliente->setData(ColCliente, ROL_CLIENTE, it.key());
        cliente->setText(ColDetalle, it.value().size() == 1 ? tr("1 venta sin cobrar") : tr("%1 ventas sin cobrar").arg(it.value().size()));
        cliente->setText(ColTotal, formatearPrecio(debe));
        for (int c : {ColCliente, ColTotal}) {
            QFont letra = cliente->font(c);
            letra.setBold(true);
            cliente->setFont(c, letra);
        }
        cliente->setTextAlignment(ColTotal, Qt::AlignRight | Qt::AlignVCenter);
        for (const Operacion* o : it.value()) {
            auto* venta = new QTreeWidgetItem(cliente);
            QStringList productos, renglones;
            for (const ItemOperacion& i : o->items) {
                productos << QStringLiteral("%1 ×%2").arg(i.nombre).arg(i.cantidad);
                renglones << (i.presentacion.isEmpty() ? i.nombre : i.nombre + QStringLiteral(" — ") + i.presentacion)
                                 + QStringLiteral(":  %1 × %2").arg(i.cantidad).arg(formatearPrecio(i.precioUnitario));
            }
            if (o->descuento > 0) renglones << tr("Descuento:  − %1").arg(formatearPrecio(o->descuento));
            if (o->recargo > 0) renglones << tr("Recargo:  + %1").arg(formatearPrecio(o->recargo));
            venta->setText(ColCliente, fechaTexto(o->fecha, QStringLiteral("ddd dd/MM/yyyy HH:mm")));
            venta->setText(ColDetalle, productos.join(QStringLiteral(", ")));
            venta->setToolTip(ColDetalle, renglones.join(QLatin1Char('\n')));
            venta->setText(ColTotal, formatearPrecio(o->total));
            venta->setTextAlignment(ColTotal, Qt::AlignRight | Qt::AlignVCenter);
            venta->setData(ColCliente, ROL_ID, o->id);
        }
        cliente->setExpanded(true);
        if (!elegido.isEmpty() && it.key() == elegido) ui->arbol->setCurrentItem(cliente);
    }
    ui->labelResumen->setText(pendientes_.isEmpty()
        ? tr("No hay ventas pendientes de cobro. Para dejar una, marcá «Queda pendiente de cobro» al hacer la venta.")
        : tr("Falta cobrar %1 en total. Elegí el cliente para cobrarle todo, o una sola de sus ventas.").arg(formatearPrecio(total)));
    actualizarBotones();
}

QList<qint64> DialogoPendientes::idsElegidos() const
{
    const QTreeWidgetItem* item = ui->arbol->currentItem();
    if (!item) return {};
    if (item->parent()) return {item->data(ColCliente, ROL_ID).toLongLong()};
    QList<qint64> ids;
    for (int i = 0; i < item->childCount(); ++i) ids << item->child(i)->data(ColCliente, ROL_ID).toLongLong();
    return ids;
}

void DialogoPendientes::actualizarBotones()
{
    const QList<qint64> ids = idsElegidos();
    ui->btnCobrar->setEnabled(!ids.isEmpty());
    ui->btnCobrar->setText(ids.size() > 1 ? tr("Cobrar las %1 ventas…").arg(ids.size()) : tr("Cobrar…"));
    ui->btnAnular->setEnabled(ids.size() == 1);          // de a una: es para deshacer esa venta
}

void DialogoPendientes::cobrarElegidas()
{
    const QList<qint64> ids = idsElegidos();
    if (ids.isEmpty()) return;
    double total = 0;
    QString cliente;
    for (qint64 id : ids) {
        if (const Operacion* o = operacion(id)) { total += o->total; cliente = o->cliente; }
    }
    QString medio;
    if (!preguntarMedioPago(this, ids.size() == 1 ? tr("%1 paga %2.").arg(cliente, formatearPrecio(total))
                                                  : tr("%1 paga %2 (%3 ventas).").arg(cliente, formatearPrecio(total)).arg(ids.size()), &medio))
        return;
    const Resultado r = stock_.cobrarOperaciones(ids, medio);
    if (!r.ok) QMessageBox::warning(this, tr("No se pudo cobrar"), r.error);   // p. ej. se cobró en el celular mientras tanto
    else huboCambios_ = true;
    cargar();
}

void DialogoPendientes::anularElegida()
{
    const QList<qint64> ids = idsElegidos();
    const Operacion* o = ids.size() == 1 ? operacion(ids.first()) : nullptr;
    if (!o) return;
    QMessageBox caja(this);
    caja.setIcon(QMessageBox::Question);
    caja.setWindowTitle(tr("Anular la venta"));
    caja.setText(tr("¿Anular la venta de %1 del %2 por %3?").arg(o->cliente, fechaTexto(o->fecha, QStringLiteral("dd/MM/yyyy")), formatearPrecio(o->total)));
    caja.setInformativeText(tr("Los productos vuelven al stock y ya no figura como deuda. Queda en el historial como anulada. No se puede deshacer."));
    QPushButton* anular = caja.addButton(tr("Anular"), QMessageBox::DestructiveRole);
    caja.setDefaultButton(caja.addButton(tr("Cancelar"), QMessageBox::RejectRole));   // un Enter de más no anula
    caja.exec();
    if (caja.clickedButton() != anular) return;
    const Resultado r = stock_.anularOperacion(ids.first());
    if (!r.ok) QMessageBox::warning(this, caja.windowTitle(), r.error);
    else huboCambios_ = true;
    cargar();
}
