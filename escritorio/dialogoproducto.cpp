#include "dialogoproducto.h"
#include "fotos.h"
#include "ui_dialogo_producto.h"
#include "util.h"

#include <QCalendarWidget>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QScreen>
#include <QScrollBar>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTableWidgetItem>
#include <QTimer>

namespace {
// Lo que se deja libre del alto de la pantalla: el título de la ventana y el panel (en Wayland, Qt no lo descuenta)
constexpr int ALTO_RESERVADO = 90;
constexpr QSize MINIATURA(96, 72);

QString numeroComoTexto(double v) { return QString::number(v, 'g', QLocale::FloatingPointShortest); }
}

DialogoProducto::DialogoProducto(const QStringList& categorias, const QStringList& proveedores,
                                 const Producto* producto, QWidget* parent, const QList<Columna>& columnas)
    : QDialog(parent), ui(new Ui::DialogoProducto)
{
    ui->setupUi(this);
    ui->dateVencimiento->calendarWidget()->setFirstDayOfWeek(Qt::Sunday);   // pedido de la tía: la semana empieza el domingo
    ui->comboCategoria->addItems(categorias);
    ui->comboProveedor->addItems(proveedores);
    ui->tablaPrecios->setColumnWidth(0, 190);
    ui->dateVencimiento->setDate(QDate::currentDate());

    connect(ui->btnAgregarPrecio, &QPushButton::clicked, this, &DialogoProducto::filaNueva);
    connect(ui->btnQuitarPrecio, &QPushButton::clicked, this, &DialogoProducto::quitarFila);
    connect(ui->btnElegirFoto, &QPushButton::clicked, this, &DialogoProducto::elegirFoto);
    connect(ui->btnQuitarFoto, &QPushButton::clicked, this, [this] { cambiarFoto({}); });
    connect(ui->btnVerFoto, &QPushButton::clicked, this, [this] { mostrarFotoGrande(foto_, ui->inputNombre->text(), this); });
    mostrarFoto();

    // La rueda desplaza el formulario: ni les cambia el valor a estos campos (ver eventFilter) ni se lleva el foco
    for (QWidget* campo : std::initializer_list<QWidget*>{ui->comboCategoria, ui->comboProveedor, ui->spinCantidad,
                                                          ui->dateVencimiento, ui->spinStockMinimo}) {
        campo->setFocusPolicy(Qt::StrongFocus);
        campo->installEventFilter(this);
    }
    ui->tablaPrecios->setFocusPolicy(Qt::StrongFocus);
    ui->textNotas->setFocusPolicy(Qt::StrongFocus);

    if (producto) {
        idProducto_ = producto->id;
        setWindowTitle(tr("Editar producto"));
        ui->inputCodigo->setText(producto->codigo);
        ui->inputNombre->setText(producto->nombre);
        ui->comboCategoria->setCurrentText(producto->categoria);
        ui->comboProveedor->setCurrentText(producto->proveedor);
        ui->spinCantidad->setValue(producto->cantidad);
        ui->spinStockMinimo->setValue(producto->stockMinimo);
        ui->inputMedidaBolsa->setText(producto->medidaBolsa);
        ui->textNotas->setPlainText(producto->notas);
        for (const Precio& p : producto->precios) agregarFila(p.presentacion, numeroComoTexto(p.precio));
        if (!producto->vencimiento.isEmpty()) {
            ui->checkVence->setChecked(true);
            ui->dateVencimiento->setDate(QDate::fromString(producto->vencimiento, Qt::ISODate));
        }
    } else {
        ui->comboCategoria->setCurrentText(QString());
        ui->comboProveedor->setCurrentText(QString());
    }
    armarColumnas(columnas, producto);
}

DialogoProducto::~DialogoProducto() = default;

void DialogoProducto::fijarCodigo(const QString& codigo)
{
    ui->inputCodigo->setText(codigo);
    ui->inputNombre->setFocus();                  // lo que falta escribir es el nombre
}

// ---------------------------------------------------------------------- la foto

void DialogoProducto::ponerFoto(const QByteArray& jpg)
{
    foto_ = jpg;
    mostrarFoto();
}

void DialogoProducto::cambiarFoto(const QByteArray& jpg)
{
    fotoCambiada_ = true;
    ponerFoto(jpg);
    if (!isVisible()) return;
    // La foto ocupa más que el botón solo: la ventana crece si la pantalla da, y si no se desplaza hasta ella
    const QSize antes = size();
    ajustarTamano();
    resize(size().expandedTo(antes));
    QTimer::singleShot(0, this, [this] { ui->areaFormulario->ensureWidgetVisible(ui->btnElegirFoto, 0, MINIATURA.height() / 2); });
}

void DialogoProducto::mostrarFoto()
{
    const QPixmap chica = pixmapDeFoto(foto_, MINIATURA);
    ui->btnVerFoto->setIcon(chica);
    ui->btnVerFoto->setIconSize(chica.size());
    // La foto sola, sin el alto ni los bordes de los demás botones
    ui->btnVerFoto->setStyleSheet(QStringLiteral("QPushButton { border: none; background: transparent; padding: 0; min-height: %1px; max-height: %1px; }")
                                      .arg(chica.height()));
    if (!chica.isNull()) ui->btnVerFoto->setFixedSize(chica.size());
    ui->btnVerFoto->setVisible(!chica.isNull());
    ui->btnQuitarFoto->setVisible(!foto_.isEmpty());
    ui->btnElegirFoto->setText(foto_.isEmpty() ? tr("Elegir foto…") : tr("Cambiar…"));
}

void DialogoProducto::elegirFoto()
{
    static QString carpeta;                       // la última, mientras el programa esté abierto
    if (carpeta.isEmpty()) carpeta = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString ruta = QFileDialog::getOpenFileName(this, tr("Elegir foto"), carpeta, filtroDeFotos());
    if (ruta.isEmpty()) return;
    carpeta = QFileInfo(ruta).absolutePath();
    usarFoto(ruta);
}

void DialogoProducto::usarFoto(const QString& ruta)
{
    QString error;
    const QByteArray jpg = achicarFoto(ruta, &error);
    if (jpg.isEmpty()) QMessageBox::warning(this, tr("Foto"), error);
    else cambiarFoto(jpg);
}

void DialogoProducto::showEvent(QShowEvent* evento)
{
    if (!evento->spontaneous() && !testAttribute(Qt::WA_Resized)) ajustarTamano();
    QDialog::showEvent(evento);                   // acá Qt la centra, ya con el tamaño definitivo
}

// Cada columna propia suma un renglón, y con varias la ventana no entraba en la pantalla de la tía (768 px de alto).
// Si el formulario entra, abre del mismo tamaño que tendría sin desplazarse; si no, hasta donde da la pantalla.
void DialogoProducto::ajustarTamano()
{
    const QSize pantalla = (parentWidget() ? parentWidget() : this)->screen()->availableGeometry().size();
    const QSize minimo = ui->contenidoFormulario->minimumSizeHint();
    const int botones = sizeHint().height() - ui->areaFormulario->sizeHint().height();      // y los márgenes
    // La cuenta que hace Qt con cualquier ventana: su alto ideal hasta 2/3 de la pantalla, pero nunca menos que el mínimo
    const int ideal = qMin(ui->contenidoFormulario->sizeHint().height() + botones, pantalla.height() * 2 / 3);
    const int alto = qMin(qMax(ideal, minimo.height() + botones), pantalla.height() - ALTO_RESERVADO);
    const QMargins m = ui->layoutDialogo->contentsMargins();
    const int ancho = minimo.width() + m.left() + m.right() + ui->areaFormulario->verticalScrollBar()->sizeHint().width();
    resize(qMin(qMax(width(), ancho), pantalla.width()), alto);
}

bool DialogoProducto::eventFilter(QObject* objeto, QEvent* evento)
{
    if (evento->type() == QEvent::Wheel) {
        const auto* campo = qobject_cast<QWidget*>(objeto);
        const bool seDesplaza = ui->areaFormulario->verticalScrollBar()->maximum() > 0;
        if (campo && (seDesplaza || !campo->hasFocus())) {
            evento->ignore();                     // sigue de largo hasta el área que se desplaza
            return true;
        }
    }
    return QDialog::eventFilter(objeto, evento);
}

void DialogoProducto::mostrar(QWidget* campo)
{
    campo->setFocus();
    ui->areaFormulario->ensureWidgetVisible(campo);
}

// Títulos de las columnas, campos de las que se quitaron (escondidos) y un campo por cada columna propia
void DialogoProducto::armarColumnas(const QList<Columna>& columnas, const Producto* producto)
{
    if (columnas.isEmpty()) return;

    // Clave de la columna -> la etiqueta y el campo que la muestran
    struct Fila { const char* clave; QLabel* etiqueta; QWidget* campo; };
    const Fila filas[] = {
        {CLAVE_CODIGO, ui->labelCodigo, ui->inputCodigo},
        {CLAVE_NOMBRE, ui->labelNombre, ui->inputNombre},
        {CLAVE_CATEGORIA, ui->labelCategoria, ui->comboCategoria},
        {CLAVE_PROVEEDOR, ui->labelProveedor, ui->comboProveedor},
        {CLAVE_CANTIDAD, ui->labelCantidad, ui->spinCantidad},
        {CLAVE_MEDIDA, ui->labelMedidaBolsa, ui->inputMedidaBolsa},
        {CLAVE_VENCIMIENTO, nullptr, ui->dateVencimiento},        // en esta fila la etiqueta es el tilde «vence»
        {CLAVE_STOCK_MIN, ui->labelStockMinimo, ui->spinStockMinimo},
        {CLAVE_NOTAS, ui->labelNotas, ui->textNotas},
    };
    for (const Fila& f : filas) {
        const Columna* c = nullptr;
        for (const Columna& col : columnas) if (col.clave == QLatin1String(f.clave)) c = &col;
        ui->formulario->setRowVisible(f.campo, c != nullptr);            // quitada: no se muestra
        if (!c) continue;
        if (f.etiqueta) f.etiqueta->setText(c->nombre + QLatin1Char(':'));
        else ui->checkVence->setText(c->nombre);
    }
    for (const Columna& c : columnas)
        if (c.clave == QLatin1String(CLAVE_PRECIOS)) ui->labelPrecios->setText(c.nombre + QLatin1Char(':'));

    ui->labelFoto->setText(tr("Foto:"));

    // Una fila por cada columna propia, antes de las notas
    int filaNotas = ui->formulario->rowCount();
    QFormLayout::ItemRole rol;
    ui->formulario->getWidgetPosition(ui->textNotas, &filaNotas, &rol);
    QWidget* anterior = ui->spinStockMinimo;
    for (const Columna& c : columnas) {
        if (!c.propia()) continue;
        auto* campo = new QLineEdit(this);
        campo->setObjectName(QStringLiteral("campoPropio_") + c.uuid);
        if (c.uuid == QLatin1String(UUID_COLUMNA_GANANCIA) && c.tipo == TipoColumna::Numero) {
            campo->setPlaceholderText(tr("Ej.: 30 (lo que le gana sobre el costo)"));
            campo->setToolTip(tr("Porcentaje que se le suma al costo: con 30, lo que cuesta $100 se vende a $130.\n"
                                 "Con esto, Reportes calcula la ganancia de lo vendido."));
        }
        else if (c.tipo == TipoColumna::Numero) campo->setPlaceholderText(tr("Ej.: 12,5"));
        else if (c.tipo == TipoColumna::Fecha) campo->setPlaceholderText(tr("dd/mm/aaaa"));
        if (producto) campo->setText(textoValorColumna(c.tipo, producto->extra.value(c.uuid)));
        ui->formulario->insertRow(filaNotas++, c.nombre + QLatin1Char(':'), campo);
        setTabOrder(anterior, campo);
        anterior = campo;
        propias_.append({c, campo});
    }
    setTabOrder(anterior, ui->textNotas);
}

QLineEdit* DialogoProducto::campoPropio(const QString& nombreDeColumna) const
{
    for (const CampoPropio& p : propias_) if (p.columna.nombre == nombreDeColumna) return p.campo;
    return nullptr;
}

void DialogoProducto::agregarFila(const QString& presentacion, const QString& precio)
{
    const int fila = ui->tablaPrecios->rowCount();
    ui->tablaPrecios->insertRow(fila);
    ui->tablaPrecios->setItem(fila, 0, new QTableWidgetItem(presentacion));
    ui->tablaPrecios->setItem(fila, 1, new QTableWidgetItem(precio));
}

void DialogoProducto::filaNueva()
{
    agregarFila();
    mostrar(ui->tablaPrecios);
    const int fila = ui->tablaPrecios->rowCount() - 1;
    ui->tablaPrecios->setCurrentCell(fila, 0);
    ui->tablaPrecios->editItem(ui->tablaPrecios->item(fila, 0));
}

void DialogoProducto::quitarFila()
{
    if (ui->tablaPrecios->currentRow() >= 0) ui->tablaPrecios->removeRow(ui->tablaPrecios->currentRow());
}

bool DialogoProducto::leerPrecios(QList<Precio>* precios, QString* error) const
{
    precios->clear();
    for (int fila = 0; fila < ui->tablaPrecios->rowCount(); ++fila) {
        const auto* itemPres = ui->tablaPrecios->item(fila, 0);
        const auto* itemPrecio = ui->tablaPrecios->item(fila, 1);
        const QString pres = itemPres ? itemPres->text().trimmed() : QString();
        const QString texto = itemPrecio ? itemPrecio->text().trimmed() : QString();
        if (pres.isEmpty() && texto.isEmpty()) continue;
        double valor = 0;
        if (!parsearPrecio(texto, &valor)) {
            *error = tr("El precio de la fila %1 no es un número válido: «%2».").arg(fila + 1).arg(texto);
            return false;
        }
        precios->append({pres, valor});
    }
    return true;
}

bool DialogoProducto::leerPropias(QHash<QString, QString>* extra, QString* error, QWidget** conError) const
{
    extra->clear();
    for (const CampoPropio& p : propias_) {
        QString guardado;
        const QString escrito = p.campo->text();
        if (!normalizarValorColumna(p.columna.tipo, escrito, &guardado)) {
            *error = p.columna.tipo == TipoColumna::Fecha
                         ? tr("«%1» tiene que ser una fecha, por ejemplo 01/11/2026 (escribiste «%2»).").arg(p.columna.nombre, escrito.trimmed())
                         : tr("«%1» tiene que ser un número, por ejemplo 12,5 (escribiste «%2»).").arg(p.columna.nombre, escrito.trimmed());
            if (conError) *conError = p.campo;
            return false;
        }
        if (!guardado.isEmpty()) extra->insert(p.columna.uuid, guardado);
    }
    return true;
}

void DialogoProducto::accept()
{
    if (ui->inputNombre->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("Falta el nombre"), tr("El producto necesita un nombre."));
        mostrar(ui->inputNombre);
        return;
    }
    QList<Precio> precios;
    QString error;
    if (!leerPrecios(&precios, &error)) {
        QMessageBox::warning(this, tr("Precio inválido"), error);
        mostrar(ui->tablaPrecios);
        return;
    }
    QHash<QString, QString> extra;
    QWidget* conError = nullptr;
    if (!leerPropias(&extra, &error, &conError)) {
        QMessageBox::warning(this, tr("Dato inválido"), error);
        mostrar(conError);
        return;
    }
    QDialog::accept();
}

Producto DialogoProducto::resultado() const
{
    Producto p;
    p.id = idProducto_;
    p.codigo = ui->inputCodigo->text().trimmed();
    p.nombre = ui->inputNombre->text().trimmed();
    p.categoria = ui->comboCategoria->currentText().trimmed();
    p.proveedor = ui->comboProveedor->currentText().trimmed();
    p.cantidad = ui->spinCantidad->value();
    p.stockMinimo = ui->spinStockMinimo->value();
    p.medidaBolsa = ui->inputMedidaBolsa->text().trimmed();
    p.notas = ui->textNotas->toPlainText().trimmed();
    if (ui->checkVence->isChecked()) p.vencimiento = ui->dateVencimiento->date().toString(Qt::ISODate);
    QString error;
    leerPrecios(&p.precios, &error);
    leerPropias(&p.extra, &error);
    return p;
}
