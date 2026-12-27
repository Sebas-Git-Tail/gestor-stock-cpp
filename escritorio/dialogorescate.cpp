#include "Tema.h"
#include "dialogorescate.h"
#include "ui_dialogo_rescate.h"

#include "db.h"
#include "util.h"

#include <QHeaderView>
#include <QPushButton>

namespace {
enum ColumnaTabla { ColProducto, ColVence, ColQuedan, ColSobran, ColPrecio, ColCosto, ColEnJuego, ColOferta };
constexpr double GANANCIA_MAXIMA = 1000;
}

DialogoRescate::DialogoRescate(Stock& stock, QWidget* parent) : QDialog(parent), ui(new Ui::DialogoRescate), stock_(stock)
{
    ui->setupUi(this);
    for (const auto& [texto, dias] : {std::pair{tr("15 días"), 15}, {tr("30 días"), 30}, {tr("2 meses"), 60}, {tr("3 meses"), 90}})
        ui->comboPlazo->addItem(texto, dias);
    ui->comboPlazo->setCurrentIndex(ui->comboPlazo->findData(DIAS_AVISO_VENCIMIENTO));      // lo mismo que los avisos
    if (const double ganancia = stock_.gananciaHabitual(); ganancia > 0) ui->editGanancia->setText(formatearNumero(ganancia));

    auto* tabla = ui->tablaVencen;
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(ColProducto, QHeaderView::Stretch);
    for (int c = ColVence; c <= ColOferta; ++c) tabla->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    QFont negrita = ui->labelResumen->font();
    negrita.setBold(true);
    ui->labelResumen->setFont(negrita);
    QPushButton* cerrar = ui->buttonBox->button(QDialogButtonBox::Close);
    cerrar->setText(tr("Cerrar"));
    cerrar->setAutoDefault(false);                       // un Enter después de escribir la ganancia no cierra

    connect(ui->comboPlazo, &QComboBox::currentIndexChanged, this, [this] { cargar(); });
    connect(ui->editGanancia, &QLineEdit::textChanged, this, [this] { leerGanancia(); cargar(); });
    cargar();
}

DialogoRescate::~DialogoRescate()
{
    delete ui;
}

QTableWidget* DialogoRescate::tabla() const { return ui->tablaVencen; }
QString DialogoRescate::textoResumen() const { return ui->labelResumen->text(); }
QString DialogoRescate::textoAyuda() const { return ui->labelAyuda->text(); }

void DialogoRescate::leerGanancia()
{
    const QString t = ui->editGanancia->text().remove(QLatin1Char('%')).trimmed();
    double valor = 0;
    gananciaMal_ = !t.isEmpty() && (!parsearPrecio(t, &valor) || valor > GANANCIA_MAXIMA);
    if (!gananciaMal_) stock_.fijarGananciaHabitual(valor);
}

void DialogoRescate::cargar()
{
    const QList<ProductoPorVencer> lista = stock_.porVencer(ui->comboPlazo->currentData().toInt());
    auto* tabla = ui->tablaVencen;
    tabla->setRowCount(0);
    tabla->setRowCount(int(lista.size()));
    int sinCosto = 0;
    bool estimados = false, ofertas = false;
    for (int f = 0; f < lista.size(); ++f) {
        const ProductoPorVencer& p = lista.at(f);
        const auto poner = [&](int columna, const QString& texto) {
            auto* item = new QTableWidgetItem(texto);
            if (columna >= ColQuedan && columna <= ColEnJuego) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            tabla->setItem(f, columna, item);
            return item;
        };
        poner(ColProducto, p.presentacion.isEmpty() ? p.nombre : p.nombre + QStringLiteral(" · ") + p.presentacion);
        tabla->item(f, ColProducto)->setToolTip(tabla->item(f, ColProducto)->text());
        QTableWidgetItem* vence = poner(ColVence, textoVence(p));
        if (p.dias <= 7) vence->setForeground(tema::color(p.dias < 0 ? tema::Estado::Error : tema::Estado::Aviso));
        poner(ColQuedan, QString::number(p.quedan));
        poner(ColSobran, QString::number(p.sobran));
        poner(ColPrecio, p.precio > 0 ? formatearPrecio(p.precio) : QString());
        poner(ColCosto, textoCosto(p));
        poner(ColEnJuego, p.enJuego() > 0 ? formatearPrecio(p.enJuego()) : QString());
        QTableWidgetItem* oferta = poner(ColOferta, textoOferta(p));
        QFont letra = tabla->font();
        letra.setBold(p.oferta > 0);
        oferta->setFont(letra);
        oferta->setForeground(p.oferta > 0 ? tema::colores().texto : tema::colores().texto3);

        sinCosto += p.dias >= 0 && p.sobran > 0 && p.precio > 0 && !(p.costo > 0);
        estimados = estimados || p.costoEstimado;
        ofertas = ofertas || p.oferta > 0;
    }
    ui->labelResumen->setText(lista.isEmpty() ? tr("Nada de lo que tiene cargado el vencimiento vence en ese tiempo.") : textoRescate(lista));

    QStringList ayuda;
    if (gananciaMal_) ayuda << tr("Ese porcentaje no se puede: escribí un número, por ejemplo 30.");
    else {
        if (sinCosto)
            ayuda << (sinCosto == 1 ? tr("De 1 producto no se sabe el costo.") : tr("De %1 productos no se sabe el costo.").arg(sinCosto))
                  << tr("Escribí arriba cuánto le sumás en general a lo que te cuesta (por ejemplo, 30) y aparece la oferta.");
        if (estimados) ayuda << tr("Los costos «aprox.» salen de ese porcentaje, porque esos productos no tienen cargado el suyo.");
        if (ofertas) ayuda << tr("Para hacer la oferta, corregí el precio al cargar la venta: así el del producto queda como está.");
    }
    ui->labelAyuda->setText(ayuda.join(QLatin1Char(' ')));
    QPalette paleta = this->palette();
    if (gananciaMal_) paleta.setColor(QPalette::WindowText, tema::color(tema::Estado::Error));
    ui->labelAyuda->setPalette(paleta);
}
