#include "Tema.h"
#include "dialogopendientes.h"
#include "ui_dialogo_pendientes.h"

#include "db.h"
#include "util.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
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
constexpr int ROL_RENGLON = Qt::UserRole + 3;    // en la fila de un producto: qué renglón de la venta es

QString fechaTexto(const QString& iso, const QString& formato)
{
    const QDateTime f = QDateTime::fromString(iso, Qt::ISODate);
    return f.isValid() ? QLocale().toString(f, formato) : iso;
}

struct Pago { QString medio; double recargo = 0; bool recargoEnPorcentaje = false; };

// ¿Cómo pagó, y con recargo? Devuelve false si se canceló. El medio es obligatorio: cobrar es justamente anotar eso.
bool preguntarPago(QWidget* padre, const QString& texto, double importe, Pago* pago)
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

    auto* filaRecargo = new QHBoxLayout;
    auto* spin = new QDoubleSpinBox;
    spin->setObjectName(QStringLiteral("spinRecargoCobro"));
    spin->setMaximum(1000000000);
    spin->setSuffix(QStringLiteral(" %"));
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin->setToolTip(QObject::tr("Opcional: se suma a lo que paga, por ejemplo por pagar con tarjeta"));
    auto* tipo = new QComboBox;
    tipo->setObjectName(QStringLiteral("comboTipoRecargoCobro"));
    tipo->addItems({QObject::tr("en %"), QObject::tr("en pesos")});
    filaRecargo->addWidget(new QLabel(QObject::tr("Recargo (opcional):")));
    filaRecargo->addWidget(spin, 1);
    filaRecargo->addWidget(tipo);
    columna->addLayout(filaRecargo);
    auto* total = new QLabel;
    total->setObjectName(QStringLiteral("labelTotalCobro"));
    QFont letra = total->font();
    letra.setBold(true);
    total->setFont(letra);
    columna->addWidget(total);

    auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* cobrar = botones->button(QDialogButtonBox::Ok);
    cobrar->setText(QObject::tr("Cobrar"));
    cobrar->setEnabled(false);
    botones->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Cancelar"));
    columna->addWidget(botones);
    const auto actualizar = [=] {
        const bool porcentaje = tipo->currentIndex() == 0;
        spin->setPrefix(porcentaje ? QString() : QStringLiteral("$ "));
        spin->setSuffix(porcentaje ? QStringLiteral(" %") : QString());
        const double recargo = montoEnPesos(spin->value(), porcentaje, importe);
        total->setText(recargo > 0 ? QObject::tr("Total a cobrar: %1 (recargo %2)").arg(formatearPrecio(importe + recargo), formatearPrecio(recargo))
                                   : QObject::tr("Total a cobrar: %1").arg(formatearPrecio(importe)));
    };
    QObject::connect(spin, &QDoubleSpinBox::valueChanged, &d, actualizar);
    QObject::connect(tipo, &QComboBox::currentIndexChanged, &d, [=] { spin->setValue(0); actualizar(); });   // 15 % no son $ 15
    actualizar();
    QObject::connect(combo, &QComboBox::currentTextChanged, cobrar, [cobrar](const QString& t) { cobrar->setEnabled(!t.trimmed().isEmpty()); });
    QObject::connect(botones, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(botones, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return false;
    *pago = {combo->currentText().simplified(), spin->value(), tipo->currentIndex() == 0};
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

    connect(ui->arbol, &QTreeWidget::itemSelectionChanged, this, [this] { actualizarBotones(); });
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

void DialogoPendientes::elegir(int cliente, int venta, int producto)
{
    QTreeWidgetItem* item = ui->arbol->topLevelItem(cliente);
    if (item && venta >= 0) item = item->child(venta);
    if (item && producto >= 0) item = item->child(producto);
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
            venta->setText(ColCliente, fechaTexto(o->fecha, QStringLiteral("ddd dd/MM/yyyy HH:mm")));
            venta->setText(ColDetalle, o->items.size() == 1 ? tr("1 producto") : tr("%1 productos").arg(o->items.size()));
            venta->setText(ColTotal, formatearPrecio(o->total));
            venta->setTextAlignment(ColTotal, Qt::AlignRight | Qt::AlignVCenter);
            venta->setData(ColCliente, ROL_ID, o->id);
            // Un renglón por producto: se ve todo lo que llevó y se puede cobrar uno solo
            const auto renglon = [venta](const QString& texto, const QString& importe) {
                auto* fila = new QTreeWidgetItem(venta);
                fila->setText(ColDetalle, texto);
                fila->setToolTip(ColDetalle, texto);
                fila->setText(ColTotal, importe);
                fila->setTextAlignment(ColTotal, Qt::AlignRight | Qt::AlignVCenter);
                return fila;
            };
            for (int i = 0; i < o->items.size(); ++i) {
                const ItemOperacion& it = o->items.at(i);
                renglon((it.presentacion.isEmpty() ? it.nombre : it.nombre + QStringLiteral(" — ") + it.presentacion)
                            + QStringLiteral("   %1 × %2").arg(it.cantidad).arg(formatearPrecio(it.precioUnitario)),
                        formatearPrecio(it.cantidad * it.precioUnitario))->setData(ColCliente, ROL_RENGLON, i);
            }
            // Estos no se eligen: al cobrar un producto se reparten en proporción
            if (o->descuento > 0) renglon(tr("Descuento"), QStringLiteral("− ") + formatearPrecio(o->descuento))->setFlags(Qt::ItemIsEnabled);
            if (o->recargo > 0) renglon(tr("Recargo"), QStringLiteral("+ ") + formatearPrecio(o->recargo))->setFlags(Qt::ItemIsEnabled);
            venta->setExpanded(true);
        }
        cliente->setExpanded(true);
        if (!elegido.isEmpty() && it.key() == elegido) ui->arbol->setCurrentItem(cliente);
    }
    ui->labelResumen->setText(pendientes_.isEmpty()
        ? tr("No hay ventas pendientes de cobro. Para dejar una, marcá «Queda pendiente de cobro» al hacer la venta.")
        : tr("Falta cobrar %1 en total. Elegí el cliente para cobrarle todo, una de sus ventas o un solo producto "
             "(con Ctrl, varios).").arg(formatearPrecio(total)));
    actualizarBotones();
}

QList<CobroVenta> DialogoPendientes::elegidas() const
{
    // Vale lo más específico: si se eligió algo adentro de un cliente o de una venta, su propia fila no cuenta (después
    // de cobrar queda elegido el cliente, y un Ctrl+clic en un producto no tiene que cobrarle todo)
    const auto elegidoAdentro = [](const QTreeWidgetItem* fila) {
        for (int i = 0; i < fila->childCount(); ++i) {
            const QTreeWidgetItem* hijo = fila->child(i);
            if (hijo->isSelected()) return true;
            for (int j = 0; j < hijo->childCount(); ++j) if (hijo->child(j)->isSelected()) return true;
        }
        return false;
    };
    QList<CobroVenta> lista;
    const QTreeWidgetItem* cliente = nullptr;
    for (int c = 0; c < ui->arbol->topLevelItemCount(); ++c) {
        const QTreeWidgetItem* cl = ui->arbol->topLevelItem(c);
        const bool todas = cl->isSelected() && !elegidoAdentro(cl);
        for (int v = 0; v < cl->childCount(); ++v) {
            const QTreeWidgetItem* venta = cl->child(v);
            CobroVenta cobro{venta->data(ColCliente, ROL_ID).toLongLong(), {}};
            int productos = 0;
            for (int p = 0; p < venta->childCount(); ++p) {
                const QVariant renglon = venta->child(p)->data(ColCliente, ROL_RENGLON);
                if (!renglon.isValid()) continue;
                ++productos;
                if (venta->child(p)->isSelected()) cobro.renglones << renglon.toInt();
            }
            const bool entera = todas || (venta->isSelected() && cobro.renglones.isEmpty());
            if (!entera && cobro.renglones.isEmpty()) continue;
            if (entera || cobro.renglones.size() == productos) cobro.renglones.clear();
            if (cliente && cl != cliente) return {};    // de a un cliente por vez: paga uno solo
            cliente = cl;
            lista << cobro;
        }
    }
    return lista;
}

void DialogoPendientes::actualizarBotones()
{
    const QList<CobroVenta> cobros = elegidas();
    int productos = 0;
    for (const CobroVenta& c : cobros) productos += int(c.renglones.size());
    ui->btnCobrar->setEnabled(!cobros.isEmpty());
    ui->btnCobrar->setText(productos == 1 && cobros.size() == 1 ? tr("Cobrar solo este producto…")
                         : productos > 0 ? tr("Cobrar lo elegido…")
                         : cobros.size() > 1 ? tr("Cobrar las %1 ventas…").arg(cobros.size()) : tr("Cobrar…"));
    ui->btnAnular->setEnabled(cobros.size() == 1 && productos == 0);          // de a una y entera: es para deshacer esa venta
}

void DialogoPendientes::cobrarElegidas()
{
    const QList<CobroVenta> cobros = elegidas();
    if (cobros.isEmpty()) return;
    double total = 0;
    QString cliente;
    QStringList productos;                           // si no se cobra todo, se nombra qué
    for (const CobroVenta& c : cobros) {
        const Operacion* o = operacion(c.id);
        if (!o) continue;
        total += parteDeVenta(*o, c.renglones).total;
        cliente = o->cliente;
        for (int i : c.renglones) productos << QStringLiteral("%1 ×%2").arg(o->items.at(i).nombre).arg(o->items.at(i).cantidad);
    }
    const QString importe = formatearPrecio(total);
    const QString texto = !productos.isEmpty() && cobros.size() == 1
                              ? tr("%1 paga %2 por %3. El resto queda pendiente.").arg(cliente, importe, productos.join(QStringLiteral(", ")))
                        : !productos.isEmpty() ? tr("%1 paga %2 por lo elegido. El resto queda pendiente.").arg(cliente, importe)
                        : cobros.size() == 1 ? tr("%1 paga %2.").arg(cliente, importe)
                                             : tr("%1 paga %2 (%3 ventas).").arg(cliente, importe).arg(cobros.size());
    Pago pago;
    if (!preguntarPago(this, texto, total, &pago)) return;
    const Resultado r = stock_.cobrar(cobros, pago.medio, pago.recargo, pago.recargoEnPorcentaje);
    if (!r.ok) QMessageBox::warning(this, tr("No se pudo cobrar"), r.error);   // p. ej. se cobró en el celular mientras tanto
    else huboCambios_ = true;
    cargar();
}

void DialogoPendientes::anularElegida()
{
    const QList<CobroVenta> elegida = elegidas();
    const Operacion* o = elegida.size() == 1 && elegida.first().renglones.isEmpty() ? operacion(elegida.first().id) : nullptr;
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
    const Resultado r = stock_.anularOperacion(elegida.first().id);
    if (!r.ok) QMessageBox::warning(this, caja.windowTitle(), r.error);
    else huboCambios_ = true;
    cargar();
}
