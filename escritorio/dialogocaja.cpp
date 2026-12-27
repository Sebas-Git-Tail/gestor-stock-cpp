#include "Tema.h"
#include "dialogocaja.h"
#include "ui_dialogo_caja.h"

#include "db.h"
#include "util.h"

#include <QDateTime>
#include <QEvent>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>

#include <cmath>

namespace {
enum ColumnaTabla { ColCuando, ColEsperado, ColContado, ColDiferencia, ColNota };

QString fechaTexto(const QString& iso, const QString& formato)
{
    const QDateTime f = QDateTime::fromString(iso, Qt::ISODate);
    return f.isValid() ? QLocale().toString(f, formato) : iso;
}

QColor colorDiferencia(double diferencia)
{
    if (diferencia == 0) return tema::color(tema::Estado::Ok);
    return tema::color(diferencia < 0 ? tema::Estado::Error : tema::Estado::Aviso);
}

// Si después de cerrar llegaron ventas de ese período (las tenía el otro equipo sin sincronizar), cuánto da ahora
QString textoCambio(const CierreCaja& c)
{
    if (c.efectivoAhora == c.efectivo) return {};
    CierreCaja ahora = c;
    ahora.efectivo = c.efectivoAhora;
    return DialogoCaja::tr("Después cambiaron las ventas de ese día. Ahora da: %1").arg(textoDiferencia(ahora.diferencia()).toLower());
}

void pintar(QLabel* etiqueta, const QColor& color)
{
    QPalette p = etiqueta->palette();
    p.setColor(QPalette::WindowText, color);
    etiqueta->setPalette(p);
}
}

DialogoCaja::DialogoCaja(Stock& stock, QWidget* parent)
    : QDialog(parent), ui(new Ui::DialogoCaja), stock_(stock)
{
    ui->setupUi(this);
    for (QLabel* l : {ui->labelEsperadoTexto, ui->labelEsperado, ui->labelDiferencia}) {
        QFont letra = l->font();
        letra.setBold(true);
        letra.setPointSizeF(letra.pointSizeF() * 1.15);
        l->setFont(letra);
    }
    for (QLineEdit* campo : {ui->editInicial, ui->editSalidas, ui->editContado, ui->editQueda}) {
        campo->setAlignment(Qt::AlignRight);
        campo->setPlaceholderText(QStringLiteral("$ 0"));
        campo->installEventFilter(this);
        connect(campo, &QLineEdit::textChanged, this, [this] { actualizar(); });
    }
    ui->editContado->setPlaceholderText(tr("Contá la plata"));
    connect(ui->editQueda, &QLineEdit::textEdited, this, [this] { quedaEscrita_ = true; });
    connect(ui->comboDesde, &QComboBox::currentIndexChanged, this, [this] { if (!cargando_) contar(); });

    auto* tabla = ui->tablaCierres;
    tabla->verticalHeader()->setVisible(false);
    for (int c : {ColCuando, ColEsperado, ColContado, ColDiferencia}) tabla->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    tabla->horizontalHeader()->setSectionResizeMode(ColNota, QHeaderView::Stretch);
    connect(tabla, &QTableWidget::itemSelectionChanged, this, &DialogoCaja::mostrarElegido);

    ui->btnCerrarCaja->setIcon(tema::icono(QStringLiteral("listo"), tema::colores().sobreAcento));
    tema::marcarPrimario(ui->btnCerrarCaja);
    ui->btnBorrar->setIcon(tema::icono(QStringLiteral("borrar"), tema::colores().error));
    tema::marcarPeligro(ui->btnBorrar);
    ui->buttonBox->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));
    // Un Enter después de escribir no cierra la caja ni la ventana
    for (QPushButton* b : {ui->btnCerrarCaja, ui->btnBorrar, ui->buttonBox->button(QDialogButtonBox::Close)}) b->setAutoDefault(false);
    connect(ui->btnCerrarCaja, &QPushButton::clicked, this, &DialogoCaja::cerrarCaja);
    connect(ui->btnBorrar, &QPushButton::clicked, this, &DialogoCaja::borrarElegido);
    cargar();
    ui->editContado->setFocus();
}

DialogoCaja::~DialogoCaja()
{
    delete ui;
}

QTableWidget* DialogoCaja::tabla() const { return ui->tablaCierres; }
void DialogoCaja::elegir(int fila) { ui->tablaCierres->selectRow(fila); }

std::optional<double> DialogoCaja::plata(const QLineEdit* campo)
{
    const QString t = campo->text().remove(QLatin1Char('$')).trimmed();
    double valor = 0;
    if (t.isEmpty()) return 0.0;
    if (!parsearPrecio(t, &valor) || valor > 1e9) return std::nullopt;
    return valor;
}

const CierreCaja* DialogoCaja::elegido() const
{
    const QList<QTableWidgetItem*> items = ui->tablaCierres->selectedItems();
    return items.isEmpty() ? nullptr : &cierres_.at(items.first()->row());
}

void DialogoCaja::cargar()
{
    cargando_ = true;
    cierres_ = stock_.cierresDeCaja();
    hasta_ = QDateTime::currentDateTime().toString(Qt::ISODate);

    const CierreCaja ultimo = cierres_.isEmpty() ? CierreCaja{} : cierres_.first();
    const QString hoy = hasta_.left(10);
    ui->comboDesde->clear();
    if (!cierres_.isEmpty())
        ui->comboDesde->addItem(tr("Desde el último cierre (%1)").arg(fechaTexto(ultimo.fecha, QStringLiteral("ddd dd/MM HH:mm"))), ultimo.fecha);
    if (ultimo.fecha.left(10) != hoy) ui->comboDesde->addItem(tr("Desde hoy a la mañana"), hoy + QStringLiteral("T00:00:00"));
    ui->comboDesde->setCurrentIndex(qMax(0, ui->comboDesde->findData(inicioDeCaja(ultimo.fecha, hasta_))));

    ui->editInicial->setText(ultimo.queda > 0 ? formatearPrecio(ultimo.queda) : QString());
    for (QLineEdit* campo : {ui->editSalidas, ui->editContado, ui->editQueda, ui->editNota}) campo->clear();
    quedaEscrita_ = false;

    auto* tabla = ui->tablaCierres;
    const QSignalBlocker sinAvisar(tabla);
    tabla->setRowCount(0);
    tabla->setRowCount(int(cierres_.size()));
    for (int f = 0; f < cierres_.size(); ++f) {
        const CierreCaja& c = cierres_.at(f);
        const QString cambio = textoCambio(c);
        const QStringList textos = {fechaTexto(c.fecha, QStringLiteral("ddd dd/MM/yy HH:mm")), formatearPrecio(c.esperado()),
                                    formatearPrecio(c.contado), textoDiferencia(c.diferencia()),
                                    cambio.isEmpty() ? c.nota : c.nota.isEmpty() ? cambio : cambio + QStringLiteral(" · ") + c.nota};
        for (int col = 0; col < textos.size(); ++col) {
            auto* item = new QTableWidgetItem(textos.at(col));
            if (col == ColEsperado || col == ColContado) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (col == ColDiferencia) item->setForeground(colorDiferencia(c.diferencia()));
            tabla->setItem(f, col, item);
        }
    }
    ui->labelAnteriores->setText(cierres_.isEmpty() ? tr("Todavía no hay cierres: el primero va a aparecer acá.") : tr("Cierres anteriores"));
    mostrarElegido();
    cargando_ = false;
    contar();
}

void DialogoCaja::mostrarElegido()
{
    const CierreCaja* c = elegido();
    ui->btnBorrar->setEnabled(c);
    ui->labelDetalle->setVisible(c);
    if (!c) return;
    QStringList partes = {tr("Había al empezar %1 · Se cobró en efectivo %2 · Salió %3 · Quedó en la caja %4")
                              .arg(formatearPrecio(c->inicial), formatearPrecio(c->efectivo), formatearPrecio(c->salidas), formatearPrecio(c->queda))};
    if (!c->nota.isEmpty()) partes << c->nota;
    if (const QString cambio = textoCambio(*c); !cambio.isEmpty()) partes << cambio;
    ui->labelDetalle->setText(partes.join(QLatin1Char('\n')));
}

void DialogoCaja::contar()
{
    movimiento_ = stock_.movimientoCaja(ui->comboDesde->currentData().toString(), hasta_);
    ui->labelCobradoTexto->setText(movimiento_.ventas == 1 ? tr("Se cobró en efectivo (1 venta)")
                                                           : tr("Se cobró en efectivo (%1 ventas)").arg(movimiento_.ventas));
    ui->labelCobrado->setText(QStringLiteral("+ ") + formatearPrecio(movimiento_.cobrado));
    ui->labelDevueltoTexto->setText(movimiento_.devoluciones == 1 ? tr("Se devolvió (1 venta anulada)")
                                                                  : tr("Se devolvió (%1 ventas anuladas)").arg(movimiento_.devoluciones));
    ui->labelDevuelto->setText(QStringLiteral("− ") + formatearPrecio(movimiento_.devuelto));
    ui->labelDevueltoTexto->setVisible(movimiento_.devoluciones > 0);
    ui->labelDevuelto->setVisible(movimiento_.devoluciones > 0);
    ui->labelAviso->setText(movimiento_.ventasSinMedio == 0 ? QString()
        : movimiento_.ventasSinMedio == 1 ? tr("Hay 1 venta sin medio de pago, por %1: no está contada.").arg(formatearPrecio(movimiento_.sinMedio))
        : tr("Hay %1 ventas sin medio de pago, por %2: no están contadas.").arg(movimiento_.ventasSinMedio).arg(formatearPrecio(movimiento_.sinMedio)));
    ui->labelAviso->setVisible(movimiento_.ventasSinMedio > 0);
    pintar(ui->labelAviso, tema::color(tema::Estado::Aviso));
    actualizar();
}

void DialogoCaja::actualizar()
{
    if (cargando_) return;
    const auto inicial = plata(ui->editInicial), salidas = plata(ui->editSalidas), contado = plata(ui->editContado);
    const bool conto = !ui->editContado->text().trimmed().isEmpty();      // 0 también es una respuesta
    if (!quedaEscrita_) {
        const QSignalBlocker sinAvisar(ui->editQueda);
        const double queda = conto && contado && inicial ? qMin(*inicial, *contado) : 0;
        ui->editQueda->setText(queda > 0 ? formatearPrecio(queda) : QString());
    }
    const auto queda = plata(ui->editQueda);

    CierreCaja c;
    c.inicial = inicial.value_or(0);
    c.salidas = salidas.value_or(0);
    c.contado = contado.value_or(0);
    c.efectivo = movimiento_.efectivo();
    ui->labelEsperado->setText(inicial && salidas ? formatearPrecio(c.esperado()) : QStringLiteral("—"));

    QString error;
    if (!inicial || !salidas || !contado || !queda) error = tr("Hay un importe mal escrito.");
    else if (conto && *queda > *contado) error = tr("No puede quedar más de lo que hay.");
    if (!error.isEmpty()) {
        ui->labelDiferencia->setText(error);
        pintar(ui->labelDiferencia, tema::color(tema::Estado::Error));
    } else {
        ui->labelDiferencia->setText(conto ? textoDiferencia(c.diferencia()) : QString());
        pintar(ui->labelDiferencia, colorDiferencia(c.diferencia()));
    }
    ui->btnCerrarCaja->setEnabled(conto && error.isEmpty());
}

void DialogoCaja::cerrarCaja()
{
    if (!ui->btnCerrarCaja->isEnabled()) return;
    // Si con la ventana abierta se cerró (o se borró un cierre) en el celular, este contaría de nuevo las mismas ventas
    const QList<CierreCaja> ultimo = stock_.cierresDeCaja(1);
    if ((ultimo.isEmpty() ? QString() : ultimo.first().uuid) != (cierres_.isEmpty() ? QString() : cierres_.first().uuid)) {
        cargar();
        QMessageBox::information(this, tr("Cambiaron los cierres"),
                                 tr("Mientras tenías esta ventana abierta cambiaron los cierres desde el celular. Mirá la lista: si hace falta, contá de nuevo."));
        return;
    }
    CierreCaja c;
    c.desde = ui->comboDesde->currentData().toString();
    c.fecha = hasta_ = QDateTime::currentDateTime().toString(Qt::ISODate);
    // Si con la ventana abierta llegó algo del celular, la cuenta que está viendo ya no es: que la mire de nuevo
    if (stock_.movimientoCaja(c.desde, c.fecha).efectivo() != movimiento_.efectivo()) {
        contar();
        QMessageBox::information(this, tr("Cambiaron las ventas"),
                                 tr("Mientras tenías esta ventana abierta llegaron ventas del celular. Mirá de nuevo la diferencia antes de cerrar la caja."));
        return;
    }
    c.inicial = plata(ui->editInicial).value_or(0);
    c.salidas = plata(ui->editSalidas).value_or(0);
    c.contado = plata(ui->editContado).value_or(0);
    c.queda = plata(ui->editQueda).value_or(0);
    c.nota = ui->editNota->text();
    const Resultado r = stock_.cerrarCaja(c);
    if (!r.ok) {
        QMessageBox::warning(this, tr("No se pudo cerrar la caja"), r.error);
        return;
    }
    cargar();
    elegir(0);
    ui->labelDiferencia->setText(tr("Caja cerrada. %1.").arg(textoDiferencia(cierres_.first().diferencia())));
    pintar(ui->labelDiferencia, colorDiferencia(cierres_.first().diferencia()));
}

void DialogoCaja::borrarElegido()
{
    const CierreCaja* c = elegido();
    if (!c) return;
    const qint64 id = c->id;
    QMessageBox caja(this);
    caja.setIcon(QMessageBox::Question);
    caja.setWindowTitle(tr("Borrar el cierre"));
    caja.setText(tr("¿Borrar el cierre del %1?").arg(fechaTexto(c->fecha, QStringLiteral("dddd dd/MM/yyyy HH:mm"))));
    caja.setInformativeText(tr("Las ventas no cambian. Si era el último, se vuelve a contar desde el anterior. No se puede deshacer."));
    QPushButton* borrar = caja.addButton(tr("Borrar"), QMessageBox::DestructiveRole);
    caja.setDefaultButton(caja.addButton(tr("Cancelar"), QMessageBox::RejectRole));
    caja.exec();
    if (caja.clickedButton() != borrar) return;
    const Resultado r = stock_.borrarCierre(id);
    if (!r.ok) QMessageBox::warning(this, caja.windowTitle(), r.error);
    cargar();
}

bool DialogoCaja::eventFilter(QObject* objeto, QEvent* evento)
{
    if (auto* campo = qobject_cast<QLineEdit*>(objeto)) {
        const bool entra = evento->type() == QEvent::FocusIn;
        if (entra || evento->type() == QEvent::FocusOut) {           // «$ 24.500» para leer, «24500» para corregirlo
            const auto valor = plata(campo);
            if (valor && !campo->text().trimmed().isEmpty()) {
                const QSignalBlocker sinAvisar(campo);
                const bool entero = std::floor(*valor) == *valor;
                campo->setText(entra ? QString::number(*valor, 'f', entero ? 0 : 2).replace(QLatin1Char('.'), QLatin1Char(',')) : formatearPrecio(*valor));
            }
            if (entra) QTimer::singleShot(0, campo, &QLineEdit::selectAll);      // escribir reemplaza lo que había
        }
    }
    return QDialog::eventFilter(objeto, evento);
}
