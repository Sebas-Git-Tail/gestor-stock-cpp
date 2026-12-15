#include "DialogoPistas.h"
#include "ui_DialogoPistas.h"

#include "OpcionesPistas.h"
#include "Tema.h"

#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QScreen>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QStyle>
#include <QTimer>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

#include <QHash>

#include <algorithm>
#include <functional>

// Dato de cada fila: el código de idioma (lo que después recibe Descargar.sh)
constexpr int RolIdioma = Qt::UserRole;
// Subtítulos automáticos que no se ven de entrada (traducciones a otros idiomas)
constexpr int RolSecundario = Qt::UserRole + 1;

namespace {

// Llena la lista con casillas, en el orden que dio OpcionesPistas
void llenar(QListWidget *lista, const QList<OpcionesPistas::FilaIdioma> &filas)
{
    for (const OpcionesPistas::FilaIdioma &fila : filas) {
        auto *item = new QListWidgetItem(fila.texto, lista);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
        item->setData(RolIdioma, fila.idioma);
        item->setData(RolSecundario, fila.secundario);
        item->setToolTip(fila.ayuda);
    }
    // Un clic en cualquier parte de la fila marca o desmarca, no solo en la casilla. Si el
    // clic fue en la casilla, Qt ya la cambió: por eso se compara con el estado que tenía
    // al apretar el botón (guardado en la propia lista).
    QObject::connect(lista, &QListWidget::itemPressed, lista, [lista](QListWidgetItem *item) {
        lista->setProperty("estadoAlApretar", static_cast<int>(item->checkState()));
    });
    QObject::connect(lista, &QListWidget::itemClicked, lista, [lista](QListWidgetItem *item) {
        if (static_cast<int>(item->checkState()) == lista->property("estadoAlApretar").toInt())
            item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
}

QStringList marcados(const QListWidget *lista)
{
    QStringList idiomas;
    for (int i = 0; i < lista->count(); ++i) {
        if (lista->item(i)->checkState() == Qt::Checked)
            idiomas << lista->item(i)->data(RolIdioma).toString();
    }
    return idiomas;
}

} // namespace

DialogoPistas::DialogoPistas(const QList<PistaAudio> &audios, const QList<Subtitulo> &subtitulos,
                             const QList<FormatoVideo> &formatos_, const QStringList &codecsAudio, QWidget *parent)
    : QDialog(parent), ui(new Ui::DialogoPistas), formatos(formatos_)
{
    ui->setupUi(this);
    ui->botones->button(QDialogButtonBox::Ok)->setText(tr("Descargar"));
    ui->botones->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    connect(ui->botones, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->botones, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // ── Calidad y códecs: solo lo que ofrece el video, de mayor a menor calidad. Lo primero
    // de cada lista es «sin preferencia» (lo de siempre: lo mejor que haya) ──
    ui->comboCalidad->addItem(OpcionesPistas::textoCalidad(0), 0);
    for (int alto : OpcionesPistas::calidades(formatos))
        ui->comboCalidad->addItem(OpcionesPistas::textoCalidad(alto), alto);
    ui->comboVcodec->addItem(tr("Cualquiera"), QString());
    for (const QString &familia : OpcionesPistas::familiasVideo(formatos))
        ui->comboVcodec->addItem(nombreCodec(familia), familia);
    ui->comboAcodec->addItem(tr("Cualquiera"), QString());
    for (const QString &familia : OpcionesPistas::familiasAudio(codecsAudio))
        ui->comboAcodec->addItem(nombreCodec(familia), familia);

#ifdef Q_OS_ANDROID
    // En Android la lista de un desplegable es una ventana aparte que no se abre bien sobre el
    // diálogo: cada desplegable se cambia por opciones para tocar, una al lado de la otra
    for (QComboBox *combo : {ui->comboCalidad, ui->comboVcodec, ui->comboAcodec}) {
        auto *opciones = new QListWidget(combo->parentWidget());
        opciones->setObjectName(combo->objectName() + QStringLiteral("Opciones"));
        opciones->setFlow(QListView::LeftToRight);
        opciones->setWrapping(true);
        opciones->setResizeMode(QListView::Adjust);
        opciones->setSpacing(4);
        opciones->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        opciones->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        opciones->setSelectionMode(QAbstractItemView::SingleSelection);
        opciones->setStyleSheet(QStringLiteral("QListWidget::item { padding: 10px 14px; border: 1px solid palette(mid); }"
                                               "QListWidget::item:selected { background: palette(highlight); }"));
        for (int i = 0; i < combo->count(); ++i)
            new QListWidgetItem(combo->itemText(i), opciones);
        opciones->setCurrentRow(combo->currentIndex());
        connect(opciones, &QListWidget::currentRowChanged, combo, [combo](int fila) {
            if (fila >= 0)
                combo->setCurrentIndex(fila);
        });
        // Alto justo para que entren todas las opciones (sin barra para desplazar)
        opciones->setFixedHeight(qMax(56, ((combo->count() + 2) / 3) * 58));
        ui->layoutCalidad->replaceWidget(combo, opciones);
        combo->hide();
    }
#endif
    armarFormatos();
    if (formatos.isEmpty()) {
        ui->grupoCalidad->hide();      // el sitio no informó calidades: se baja la mejor
    } else {
        connect(ui->comboCalidad, &QComboBox::currentIndexChanged, this, &DialogoPistas::marcarCodecsDisponibles);
        connect(ui->comboVcodec, &QComboBox::currentIndexChanged, this, &DialogoPistas::marcarCodecsDisponibles);
    }
    elegirContenedor(QStringLiteral("mkv"));     // MKV de entrada (lo de siempre)

    // ── Pistas de audio y subtítulos, en el orden de OpcionesPistas ──
    const QList<OpcionesPistas::FilaIdioma> filasAudio = OpcionesPistas::filasAudio(audios);
    if (filasAudio.size() > 1) {
        llenar(ui->listaAudios, filasAudio);
        // Marca todas o, si ya lo están, las desmarca
        connect(ui->botonTodosAudios, &QPushButton::clicked, this, [this] {
            const bool marcar = marcados(ui->listaAudios).size() < ui->listaAudios->count();
            for (int i = 0; i < ui->listaAudios->count(); ++i)
                ui->listaAudios->item(i)->setCheckState(marcar ? Qt::Checked : Qt::Unchecked);
        });
    } else {
        // Con una sola pista no hay nada que elegir
        ui->etiquetaAudios->setText(tr("El video tiene una sola pista de audio: no hay otras para elegir."));
        ui->listaAudios->hide();
        ui->botonTodosAudios->hide();
    }

    const QList<OpcionesPistas::FilaIdioma> filasSubtitulos = OpcionesPistas::filasSubtitulos(subtitulos);
    const auto secundarios = std::count_if(filasSubtitulos.cbegin(), filasSubtitulos.cend(),
                                           [](const OpcionesPistas::FilaIdioma &f) { return f.secundario; });
    if (filasSubtitulos.isEmpty()) {
        ui->etiquetaSubtitulos->setText(tr("El video no ofrece subtítulos."));
        ui->editFiltro->hide();
        ui->listaSubtitulos->hide();
        ui->checkAutomaticos->hide();
    } else {
        llenar(ui->listaSubtitulos, filasSubtitulos);
        // El filtro solo hace falta cuando la lista es larga
        ui->editFiltro->setVisible(filasSubtitulos.size() > 8);
        ui->checkAutomaticos->setVisible(secundarios > 0);
        ui->checkAutomaticos->setText(tr("Mostrar todas las traducciones automáticas (%1 más)").arg(secundarios));
        connect(ui->editFiltro, &QLineEdit::textChanged, this, &DialogoPistas::filtrarSubtitulos);
        connect(ui->checkAutomaticos, &QCheckBox::toggled, this, &DialogoPistas::filtrarSubtitulos);
        filtrarSubtitulos();
    }
}

DialogoPistas::~DialogoPistas()
{
    delete ui;
}

// Enter mientras se escribe en el filtro no hace nada: sin esto QDialog lo toma como un
// clic en «Descargar» y la descarga empezaría antes de terminar de elegir
void DialogoPistas::keyPressEvent(QKeyEvent *evento)
{
    const bool enter = evento->key() == Qt::Key_Return || evento->key() == Qt::Key_Enter;
    if (enter && ui->editFiltro->hasFocus())
        return;
    QDialog::keyPressEvent(evento);
}

int DialogoPistas::abrir()
{
#ifdef Q_OS_ANDROID
    setWindowState(Qt::WindowMaximized);   // en el celular, a pantalla completa
    // Cuando ya están acomodadas, cada lista de opciones toma el alto justo para que se vean todas
    QTimer::singleShot(0, this, [this] {
        const QList<QListWidget *> listas = findChildren<QListWidget *>();
        for (QListWidget *opciones : listas) {
            if (!opciones->objectName().endsWith(QLatin1String("Opciones")) || opciones->count() == 0)
                continue;
            const QRect ultima = opciones->visualItemRect(opciones->item(opciones->count() - 1));
            opciones->setFixedHeight(ultima.bottom() + opciones->spacing() + 2 * opciones->frameWidth() + 2);
        }
    });
#endif
    return exec();
}

Eleccion DialogoPistas::eleccion() const
{
    Eleccion e;
    e.audios = marcados(ui->listaAudios);
    e.subtitulos = marcados(ui->listaSubtitulos);
    e.calidad = ui->comboCalidad->currentData().toInt();
    e.vcodec = ui->comboVcodec->currentData().toString();
    e.acodec = ui->comboAcodec->currentData().toString();
    e.contenedor = contenedorElegido;
    return e;
}

// Formato del archivo: una tarjeta por formato, con sus ventajas y desventajas (como las de
// «Elegí un reproductor» de Bodrio). Se elige con el botón o tocando cualquier parte de la tarjeta.
void DialogoPistas::armarFormatos()
{
    auto *grupo = new QGroupBox(tr("Formato del archivo"), this);
    auto *fila = new QBoxLayout(QBoxLayout::LeftToRight, grupo);
#ifdef Q_OS_ANDROID
    fila->setDirection(QBoxLayout::TopToBottom);    // en el celular no entran una al lado de la otra
#endif
    fila->setSpacing(10);
    for (const OpcionesPistas::TarjetaContenedor &t : OpcionesPistas::tarjetasContenedor()) {
        auto *marco = new QFrame(grupo);
        marco->setProperty("tarjeta", true);
        marco->setProperty("contenedor", t.id);
        marco->setMinimumWidth(220);
        // Que nunca se achiquen por debajo de lo que necesitan sus textos (las listas de abajo sí pueden)
        marco->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        marco->setCursor(Qt::PointingHandCursor);
        marco->installEventFilter(this);
        auto *v = new QVBoxLayout(marco);
        v->setContentsMargins(14, 12, 14, 12);
        v->setSpacing(6);

        auto *cabeza = new QHBoxLayout;
        auto *nombre = new QLabel(t.nombre, marco);
        QFont f = nombre->font();
        f.setPointSizeF(f.pointSizeF() * 1.35);
        f.setBold(true);
        nombre->setFont(f);
        cabeza->addWidget(nombre);
        cabeza->addStretch();
        if (t.recomendado) {
            auto *chip = new QLabel(tr("Recomendado"), marco);
            tema::marcarChip(chip, tema::Estado::Acento);
            cabeza->addWidget(chip);
        }
        v->addLayout(cabeza);

        auto *descripcion = new QLabel(t.descripcion, marco);
        descripcion->setWordWrap(true);
        v->addWidget(descripcion);
        v->addSpacing(2);

        for (const OpcionesPistas::Punto &p : t.puntos) {
            auto *h = new QHBoxLayout;
            h->setSpacing(8);
            auto *icono = new QLabel(marco);
            icono->setPixmap(tema::pixmap(p.bueno ? QStringLiteral("listo") : QStringLiteral("aviso"), 16,
                                          tema::color(p.bueno ? tema::Estado::Ok : tema::Estado::Aviso), devicePixelRatioF()));
            icono->setAlignment(Qt::AlignTop);
            icono->setContentsMargins(0, 2, 0, 0);
            h->addWidget(icono);
            auto *etiqueta = new QLabel(p.texto, marco);
            etiqueta->setWordWrap(true);
            h->addWidget(etiqueta, 1);
            v->addLayout(h);
        }
        v->addStretch();

        auto *extension = new QLabel(tr("Archivo .%1").arg(t.id), marco);
        extension->setProperty("secundario", true);
        v->addWidget(extension);

        auto *boton = new QPushButton(marco);
        boton->setAutoDefault(false);       // Enter sigue siendo «Descargar»
        connect(boton, &QPushButton::clicked, this, [this, id = t.id] { elegirContenedor(id); });
        v->addWidget(boton);

        tarjetas << marco;
        botonesFormato << boton;
        fila->addWidget(marco, 1);
    }
    grupo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);

    // Con las tarjetas, todo junto no entra en una pantalla chica (la laptop tiene 768 px de alto):
    // los recuadros van en un área que se desplaza y la ayuda y los botones quedan fijos abajo
    auto *contenido = new QWidget;
    auto *columna = new QVBoxLayout(contenido);
    columna->setContentsMargins(0, 0, 8, 0);
    columna->addWidget(grupo);
    for (QWidget *w : {static_cast<QWidget *>(ui->grupoCalidad), static_cast<QWidget *>(ui->grupoAudios),
                       static_cast<QWidget *>(ui->grupoSubtitulos)}) {
        ui->layoutPrincipal->removeWidget(w);
        columna->addWidget(w);
    }
    ui->listaAudios->setMinimumHeight(90);
    ui->listaSubtitulos->setMinimumHeight(140);
    auto *desplazable = new QScrollArea(this);
    desplazable->setWidgetResizable(true);
    desplazable->setFrameShape(QFrame::NoFrame);
    desplazable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    desplazable->setWidget(contenido);
    desplazable->viewport()->setAutoFillBackground(false);
    contenido->setAutoFillBackground(false);
    ui->layoutPrincipal->insertWidget(0, desplazable, 1);
#ifndef Q_OS_ANDROID
    // Que entren las tres tarjetas una al lado de la otra y, si la pantalla da, todo sin desplazar
    const int altoPantalla = screen() ? screen()->availableGeometry().height() : 900;
    resize(qMax(width(), 880), qMin(1000, altoPantalla - 60));
#endif
}

void DialogoPistas::elegirContenedor(const QString &id)
{
    contenedorElegido = OpcionesPistas::contenedor(id);
    for (int i = 0; i < tarjetas.size(); ++i) {
        const bool elegida = tarjetas.at(i)->property("contenedor").toString() == contenedorElegido;
        tarjetas.at(i)->setProperty("elegida", elegida);
        tarjetas.at(i)->style()->unpolish(tarjetas.at(i));
        tarjetas.at(i)->style()->polish(tarjetas.at(i));
        QPushButton *boton = botonesFormato.at(i);
        boton->setText(elegida ? tr("Elegido") : tr("Usar %1").arg(OpcionesPistas::nombreContenedor(tarjetas.at(i)->property("contenedor").toString())));
        boton->setIcon(elegida ? tema::icono(QStringLiteral("listo")) : QIcon());
        tema::marcarPrimario(boton, elegida);
    }
    marcarCodecsDisponibles();
}

// Un clic en cualquier parte de una tarjeta de formato la elige
bool DialogoPistas::eventFilter(QObject *objeto, QEvent *evento)
{
    // Qt no le da a una ventana el alto que piden los textos con salto de línea según el ancho:
    // cada vez que una tarjeta cambia de ancho se le fija el alto mínimo que necesita con ese ancho
    if (evento->type() == QEvent::Resize) {
        if (auto *marco = qobject_cast<QFrame *>(objeto); marco && tarjetas.contains(marco) && marco->layout()) {
            marco->setMinimumHeight(marco->layout()->totalHeightForWidth(marco->width()));
            // Y el recuadro «Formato del archivo», el alto de la tarjeta más alta (tampoco lo calcula solo)
            QWidget *grupo = marco->parentWidget();
            const auto *fila = qobject_cast<QBoxLayout *>(grupo->layout());
            const bool apiladas = fila && fila->direction() == QBoxLayout::TopToBottom;
            int alto = 0;
            for (const QFrame *t : std::as_const(tarjetas))
                alto = apiladas ? alto + t->minimumHeight() + fila->spacing() : qMax(alto, t->minimumHeight());
            const QMargins m = grupo->layout()->contentsMargins();
            const QMargins g = grupo->contentsMargins();     // el lugar del título
            grupo->setMinimumHeight(alto + m.top() + m.bottom() + g.top() + g.bottom());
        }
    }
    if (evento->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(evento)->button() == Qt::LeftButton) {
        if (auto *marco = qobject_cast<QFrame *>(objeto); marco && tarjetas.contains(marco)) {
            elegirContenedor(marco->property("contenedor").toString());
            return true;
        }
    }
    return QDialog::eventFilter(objeto, evento);
}

QString DialogoPistas::nombreCodec(const QString &familia)
{
    return OpcionesPistas::nombreCodec(familia);
}

// Con una calidad elegida, los códecs de video que no existen en ella se marcan: si se
// eligen igual, se baja ese códec en la calidad más cercana por debajo (o la calidad con
// otro códec), nunca falla. Los que no entran en el formato elegido no se pueden elegir (si
// estaba elegido uno, vuelve a «Cualquiera»). Debajo se explica qué se va a bajar.
void DialogoPistas::marcarCodecsDisponibles()
{
    const int alto = ui->comboCalidad->currentData().toInt();
    for (QComboBox *combo : {ui->comboVcodec, ui->comboAcodec}) {
        auto *modelo = qobject_cast<QStandardItemModel *>(combo->model());
        for (int i = 1; i < combo->count(); ++i) {
            const QString familia = combo->itemData(i).toString();
            combo->setItemText(i, combo == ui->comboVcodec
                                      ? OpcionesPistas::textoCodecVideo(familia, alto, formatos, contenedorElegido)
                                      : OpcionesPistas::textoCodecAudio(familia, contenedorElegido));
            if (modelo)
                modelo->item(i)->setEnabled(OpcionesPistas::entraEn(familia, contenedorElegido));
        }
        if (!OpcionesPistas::entraEn(combo->currentData().toString(), contenedorElegido))
            combo->setCurrentIndex(0);
#ifdef Q_OS_ANDROID
        if (auto *opciones = findChild<QListWidget *>(combo->objectName() + QStringLiteral("Opciones"))) {
            for (int i = 0; i < opciones->count() && i < combo->count(); ++i) {
                opciones->item(i)->setText(combo->itemText(i));
                const bool entra = OpcionesPistas::entraEn(combo->itemData(i).toString(), contenedorElegido);
                opciones->item(i)->setFlags(entra ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags);
            }
            opciones->setCurrentRow(combo->currentIndex());
        }
#endif
    }
    ui->etiquetaCalidad->setText(OpcionesPistas::explicacion(alto, ui->comboVcodec->currentData().toString(), formatos,
                                                            contenedorElegido));
}

// Muestra las filas que coinciden con el filtro. Las traducciones automáticas a otros
// idiomas solo se ven si se pidieron con la casilla, si se las busca por nombre o si ya
// están marcadas (para no perder de vista lo que se va a descargar).
void DialogoPistas::filtrarSubtitulos()
{
    const QString filtro = ui->editFiltro->text().trimmed();
    for (int i = 0; i < ui->listaSubtitulos->count(); ++i) {
        QListWidgetItem *item = ui->listaSubtitulos->item(i);
        const bool coincide = item->text().contains(filtro, Qt::CaseInsensitive);
        const bool oculto = item->data(RolSecundario).toBool() && filtro.isEmpty()
                            && !ui->checkAutomaticos->isChecked() && item->checkState() != Qt::Checked;
        item->setHidden(!coincide || oculto);
    }
}
