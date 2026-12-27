#include "Tema.h"
#include "dialogoprecios.h"
#include "ui_dialogo_precios.h"

#include "db.h"
#include "util.h"

#include <QDateTime>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>

#include <algorithm>
#include <tuple>

namespace {
enum ColumnaTabla { ColProducto, ColAhora, ColNuevo };
const QLatin1String AJUSTE_REDONDEO("precios/redondeo");
constexpr int REDONDEO_POR_DEFECTO = 100;
constexpr double PORCENTAJE_MAXIMO = 1000;

// Un filtro: el primero es «todos» (sin dato); los demás, en orden, con el vacío al final. Con «conservar», el elegido
// sigue puesto aunque ya no tenga precios: si pasara solo a «todos», se cambiarían los de todo el negocio
void llenar(QComboBox* combo, const QString& todos, const QString& sinNada, const QList<QString>& nombres, bool conservar)
{
    const bool habia = combo->currentData().isValid();
    const QString elegido = combo->currentData().toString();
    const QSignalBlocker sinAvisar(combo);
    combo->clear();
    combo->addItem(todos);
    QStringList ordenados = nombres;
    std::sort(ordenados.begin(), ordenados.end(), [](const QString& a, const QString& b) {
        return std::make_tuple(a.isEmpty(), normalizarBusqueda(a), a) < std::make_tuple(b.isEmpty(), normalizarBusqueda(b), b);
    });
    ordenados.removeDuplicates();
    for (const QString& n : ordenados) combo->addItem(n.isEmpty() ? sinNada : n, n);
    if (!habia) return;
    for (int i = 1; i < combo->count(); ++i)
        if (normalizarBusqueda(combo->itemData(i).toString()) == normalizarBusqueda(elegido)) { combo->setCurrentIndex(i); return; }
    if (!conservar) return;
    combo->addItem(elegido.isEmpty() ? sinNada : elegido, elegido);
    combo->setCurrentIndex(combo->count() - 1);
}

bool pasa(const QComboBox* combo, const QString& valor)
{
    return !combo->currentData().isValid() || combo->currentData().toString() == valor;
}
}

DialogoPrecios::DialogoPrecios(Stock& stock, QSettings* ajustes, QWidget* parent)
    : QDialog(parent), ui(new Ui::DialogoPrecios), stock_(stock), ajustes_(ajustes)
{
    ui->setupUi(this);
    ui->comboSentido->addItems({tr("Aumentar"), tr("Bajar")});
    for (int r : {10, 50, 100, 500, 1000}) ui->comboRedondeo->addItem(formatearPrecio(r), r);
    ui->comboRedondeo->addItem(tr("Sin redondear"), 0);
    const int guardado = ui->comboRedondeo->findData(ajustes_->value(AJUSTE_REDONDEO, REDONDEO_POR_DEFECTO).toInt());
    ui->comboRedondeo->setCurrentIndex(guardado >= 0 ? guardado : ui->comboRedondeo->findData(REDONDEO_POR_DEFECTO));

    auto* tabla = ui->tablaPrecios;
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(ColProducto, QHeaderView::Stretch);
    for (int c : {ColAhora, ColNuevo}) tabla->setColumnWidth(c, 130);

    ui->btnCambiar->setIcon(tema::icono(QStringLiteral("listo"), tema::colores().sobreAcento));
    tema::marcarPrimario(ui->btnCambiar);
    ui->btnDeshacer->setIcon(tema::icono(QStringLiteral("deshacer")));
    ui->buttonBox->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));
    // Un Enter después de escribir el porcentaje no cambia nada
    for (QPushButton* b : {ui->btnCambiar, ui->btnDeshacer, ui->btnMarcar, ui->buttonBox->button(QDialogButtonBox::Close)}) b->setAutoDefault(false);

    connect(ui->comboProveedor, &QComboBox::currentIndexChanged, this, [this] { cargarCategorias(false); mostrar(); });
    connect(ui->comboCategoria, &QComboBox::currentIndexChanged, this, [this] { mostrar(); });
    connect(ui->comboSentido, &QComboBox::currentIndexChanged, this, [this] { calcular(); });
    connect(ui->comboRedondeo, &QComboBox::currentIndexChanged, this, [this] {
        ajustes_->setValue(AJUSTE_REDONDEO, ui->comboRedondeo->currentData().toInt());
        calcular();
    });
    connect(ui->editPorcentaje, &QLineEdit::textEdited, this, [this] { aviso_.clear(); });
    connect(ui->editPorcentaje, &QLineEdit::textChanged, this, [this] { calcular(); });
    connect(tabla, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (cargando_ || item->column() != ColProducto) return;
        const auto cual = clave(precios_.at(filas_.at(item->row())));
        if (item->checkState() == Qt::Checked) sacados_.remove(cual);
        else sacados_.insert(cual);
        calcular();
    });
    connect(ui->btnMarcar, &QPushButton::clicked, this, &DialogoPrecios::marcarTodos);
    connect(ui->btnCambiar, &QPushButton::clicked, this, &DialogoPrecios::cambiar);
    connect(ui->btnDeshacer, &QPushButton::clicked, this, &DialogoPrecios::deshacer);
    cargar();
    ui->editPorcentaje->setFocus();
}

DialogoPrecios::~DialogoPrecios()
{
    delete ui;
}

QTableWidget* DialogoPrecios::tabla() const { return ui->tablaPrecios; }

std::optional<double> DialogoPrecios::porcentaje() const
{
    const QString t = ui->editPorcentaje->text().remove(QLatin1Char('%')).trimmed();
    double valor = 0;
    if (t.isEmpty()) return 0.0;
    const bool baja = ui->comboSentido->currentIndex() == 1;
    if (!parsearPrecio(t, &valor) || valor > PORCENTAJE_MAXIMO || (baja && valor >= 100)) return std::nullopt;
    return baja ? -valor : valor;
}

void DialogoPrecios::cargar()
{
    precios_ = stock_.preciosActuales();
    QList<QString> proveedores;
    for (const CambioPrecio& p : precios_) proveedores << p.proveedor;
    llenar(ui->comboProveedor, tr("Todos los proveedores"), tr("Sin proveedor"), proveedores, true);
    cargarCategorias(true);
    mostrar();
}

void DialogoPrecios::cargarCategorias(bool conservar)
{
    QList<QString> categorias;
    for (const CambioPrecio& p : precios_) if (pasa(ui->comboProveedor, p.proveedor)) categorias << p.categoria;
    llenar(ui->comboCategoria, tr("Todas las categorías"), tr("Sin categoría"), categorias, conservar);
}

void DialogoPrecios::mostrar()
{
    cargando_ = true;
    filas_.clear();
    for (int i = 0; i < precios_.size(); ++i)
        if (pasa(ui->comboProveedor, precios_.at(i).proveedor) && pasa(ui->comboCategoria, precios_.at(i).categoria)) filas_ << i;
    auto* tabla = ui->tablaPrecios;
    tabla->setRowCount(0);
    tabla->setRowCount(int(filas_.size()));
    for (int f = 0; f < filas_.size(); ++f) {
        const CambioPrecio& p = precios_.at(filas_.at(f));
        QString texto = p.producto;
        if (!p.presentacion.isEmpty()) texto += QStringLiteral(" · ") + p.presentacion;
        if (!p.otroProveedor.isEmpty()) texto += tr("  (o %1)").arg(p.otroProveedor);
        auto* nombre = new QTableWidgetItem(texto);
        nombre->setToolTip(nombre->text());
        nombre->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        nombre->setCheckState(sacados_.contains(clave(p)) ? Qt::Unchecked : Qt::Checked);
        tabla->setItem(f, ColProducto, nombre);
        for (int c : {ColAhora, ColNuevo}) {
            auto* precio = new QTableWidgetItem(c == ColAhora ? formatearPrecio(p.antes) : QString());
            precio->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            tabla->setItem(f, c, precio);
        }
    }
    cargando_ = false;
    calcular();
}

void DialogoPrecios::calcular()
{
    const std::optional<double> cuanto = porcentaje();
    const bool hayCuenta = cuanto && *cuanto != 0;
    const double redondeo = ui->comboRedondeo->currentData().toDouble();
    int cambian = 0, iguales = 0, marcados = 0;
    cargando_ = true;
    for (int f = 0; f < filas_.size(); ++f) {
        CambioPrecio& p = precios_[filas_.at(f)];
        const bool va = !sacados_.contains(clave(p));
        p.despues = hayCuenta && va ? precioNuevo(p.antes, *cuanto, redondeo) : p.antes;
        const bool cambia = p.despues != p.antes;
        marcados += va;
        cambian += cambia;
        iguales += va && !cambia;
        QTableWidgetItem* nuevo = ui->tablaPrecios->item(f, ColNuevo);
        nuevo->setText(!hayCuenta || !va ? QString() : cambia ? formatearPrecio(p.despues) : tr("Queda igual"));
        QFont letra = ui->tablaPrecios->font();
        letra.setBold(cambia);
        nuevo->setFont(letra);
        nuevo->setForeground(cambia ? tema::colores().texto : tema::colores().texto3);
    }
    cargando_ = false;

    QString texto;
    if (precios_.isEmpty()) texto = aviso_.isEmpty() ? tr("Todavía no hay productos con precio.") : aviso_;
    else if (!cuanto) texto = ui->comboSentido->currentIndex() == 1 ? tr("Ese porcentaje no se puede: para bajar tiene que ser menos de 100.")
                                                                      : tr("Ese porcentaje no se puede: escribí un número, por ejemplo 10 o 12,5.");
    else if (!hayCuenta) texto = aviso_.isEmpty() ? tr("Escribí el porcentaje para ver cómo queda cada precio. Hasta que no toques «Cambiar» no cambia nada.") : aviso_;
    else if (!marcados) texto = tr("No hay ningún precio marcado.");
    else if (!cambian) texto = tr("Con ese redondeo no cambia ninguno: probá redondear a menos.");
    else {
        texto = cambian == 1 ? tr("Va a cambiar 1 precio.") : tr("Van a cambiar %1 precios.").arg(cambian);
        if (iguales) texto += QLatin1Char(' ') + (iguales == 1 ? tr("Hay 1 que queda igual por el redondeo.") : tr("Hay %1 que quedan igual por el redondeo.").arg(iguales));
    }
    ui->labelEstado->setText(texto);
    QPalette paleta = this->palette();
    if (!cuanto) paleta.setColor(QPalette::WindowText, tema::color(tema::Estado::Error));
    ui->labelEstado->setPalette(paleta);

    ui->btnCambiar->setEnabled(cambian > 0);
    ui->btnCambiar->setText(cambian == 0 ? tr("Cambiar precios") : cambian == 1 ? tr("Cambiar 1 precio") : tr("Cambiar %1 precios").arg(cambian));
    ui->btnMarcar->setEnabled(!filas_.isEmpty());
    ui->btnMarcar->setText(marcados ? tr("Desmarcar todos") : tr("Marcar todos"));
    ui->btnDeshacer->setEnabled(stock_.ultimoCambioPrecios().precios > 0);
}

void DialogoPrecios::marcarTodos()
{
    bool alguno = false;
    for (int i : filas_) alguno = alguno || !sacados_.contains(clave(precios_.at(i)));
    cargando_ = true;
    for (int f = 0; f < filas_.size(); ++f) {
        const auto cual = clave(precios_.at(filas_.at(f)));
        if (alguno) sacados_.insert(cual);
        else sacados_.remove(cual);
        ui->tablaPrecios->item(f, ColProducto)->setCheckState(alguno ? Qt::Unchecked : Qt::Checked);
    }
    cargando_ = false;
    calcular();
}

void DialogoPrecios::cambiar()
{
    const std::optional<double> cuanto = porcentaje();
    QList<CambioPrecio> cambios;
    for (int i : filas_) if (precios_.at(i).despues != precios_.at(i).antes) cambios << precios_.at(i);
    if (!cuanto || cambios.isEmpty()) return;
    const auto filtro = [](const QComboBox* combo) { return combo->currentData().isValid() ? combo->currentText() : QString(); };
    const QString detalle = textoCambioPrecios(*cuanto, filtro(ui->comboProveedor), filtro(ui->comboCategoria));
    const Resultado r = stock_.cambiarPrecios(cambios, detalle);
    if (!r.ok) {
        cargar();                                        // con los precios de ahora
        QMessageBox::warning(this, tr("Cambiar precios"), r.error);
        return;
    }
    huboCambios_ = true;
    aviso_ = cambios.size() == 1 ? tr("Listo: se cambió 1 precio (%1).").arg(detalle)
                                 : tr("Listo: se cambiaron %1 precios (%2).").arg(QString::number(cambios.size()), detalle);
    sacados_.clear();
    ui->editPorcentaje->clear();                         // tocar de nuevo el botón no los cambia dos veces
    cargar();
}

void DialogoPrecios::deshacer()
{
    const CambioAnterior ultimo = stock_.ultimoCambioPrecios();
    if (!ultimo.precios) return;
    QMessageBox caja(QMessageBox::Question, tr("Deshacer el último cambio"), tr("¿Volver a los precios de antes?"), QMessageBox::NoButton, this);
    const QDateTime fecha = QDateTime::fromString(ultimo.fecha, Qt::ISODate);
    caja.setInformativeText(tr("%1, %2: %3.\n\nLos que se hayan cambiado después quedan como están.")
                                .arg(QLocale().toString(fecha, QStringLiteral("ddd dd/MM HH:mm")), ultimo.detalle,
                                     ultimo.precios == 1 ? tr("1 precio") : tr("%1 precios").arg(ultimo.precios)));
    QPushButton* si = caja.addButton(tr("Volver a los de antes"), QMessageBox::AcceptRole);
    caja.addButton(tr("Cancelar"), QMessageBox::RejectRole);
    caja.exec();
    if (caja.clickedButton() != si) return;

    const PreciosDeshechos r = stock_.deshacerCambioPrecios();
    if (!r.ok) {
        QMessageBox::warning(this, tr("Deshacer el último cambio"), r.error);
        return;
    }
    huboCambios_ = huboCambios_ || r.vueltos > 0;
    aviso_ = textoDeshecho(r);
    ui->editPorcentaje->clear();
    cargar();
}
