#include "db.h"
#include "dialogocolumnas.h"
#include "dialogooperacion.h"
#include "dialogoproducto.h"
#include "dialogoreportes.h"
#include "dialogohistorial.h"
#include "dialogocaja.h"
#include "dialogoprecios.h"
#include "dialogorescate.h"
#include "dialogocompras.h"
#include "dialogopendientes.h"
#include "dialogosincronizacion.h"
#include "fotos.h"
#include "portapapeles.h"
#include "sincronizacion.h"
#include "util.h"
#include "ventanaprincipal.h"
#include <QAbstractItemView>
#include <QClipboard>
#include <QCompleter>
#include <QColorSpace>
#include <QImageWriter>
#include <QMimeData>
#include <QPainter>
#include <QRandomGenerator>
#include <QStatusBar>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QDateEdit>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QToolButton>
#include <QToolTip>
#include <QHelpEvent>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>
#include <functional>

namespace {

constexpr int N = 300;   // productos de prueba: "Producto 000" … "Producto 299"; el precio es 1000 + 10 * número

// Maneja las ventanas modales como lo haría una persona (cada 20 ms mira cuál está abierta)
class Conductor : public QObject
{
public:
    explicit Conductor(std::function<void(QWidget*)> alAbrirse) : alAbrirse_(std::move(alAbrirse))
    {
        connect(&timer_, &QTimer::timeout, this, [this] {
            if (QWidget* w = QApplication::activeModalWidget()) alAbrirse_(w);
        });
        timer_.start(20);
    }
private:
    std::function<void(QWidget*)> alAbrirse_;
    QTimer timer_;
};

void cerrarCualquierMensaje(QWidget* w)
{
    if (auto* m = qobject_cast<QMessageBox*>(w)) m->accept();
}

// Un paso de la rueda hacia abajo con el mouse en el medio de un widget. Entra por la ventana, como la de verdad:
// a un QWheelEvent mandado con sendEvent, Qt no lo pasa al widget de atrás cuando el de adelante no lo usa.
void ruedaAbajo(QWidget* w)
{
    QTest::wheelEvent(w->window()->windowHandle(), w->mapTo(w->window(), w->rect().center()), {0, -120});
}

// Si se ve entero dentro del área que se desplaza
bool seVeEntero(const QScrollArea* area, const QWidget* w)
{
    return area->viewport()->rect().contains(QRect(w->mapTo(area->viewport(), QPoint(0, 0)), w->size()));
}

}

class TstVentana : public QObject
{
    Q_OBJECT
    QTemporaryDir dir_;
    std::unique_ptr<Stock> stock_;
    std::unique_ptr<QSettings> ajustes_;

    // Id del producto de la fila r (están ordenados por nombre y se crearon en orden: id = fila + 1)
    static qint64 id(int fila) { return fila + 1; }

    std::unique_ptr<VentanaPrincipal> abrir()
    {
        auto w = std::make_unique<VentanaPrincipal>(stock_.get(), ajustes_.get());
        w->resize(1200, 600);
        w->show();
        QTest::qWait(60);                     // deja pasar el restaurarPosicion() que se dispara solo
        return w;
    }

    static bool esVisible(VentanaPrincipal& w, qint64 idProducto)
    {
        const int f = w.filaDe(idProducto);
        if (f < 0) return false;
        const QRect r = w.tabla()->visualRect(w.tabla()->model()->index(f, 0));
        return r.isValid() && w.tabla()->viewport()->rect().intersects(r);
    }

private slots:
    void init()
    {
        stock_ = std::make_unique<Stock>(":memory:");
        for (int i = 0; i < N; ++i) {
            Producto p;
            p.nombre = QStringLiteral("Producto %1").arg(i, 3, 10, QLatin1Char('0'));
            p.categoria = i % 2 ? "Almacén" : "Limpieza";
            p.cantidad = 10 + i % 5;
            p.precios = {{"500 g", 1000.0 + 10 * i}};
            QVERIFY(stock_->crear(p).ok);
        }
        ajustes_ = std::make_unique<QSettings>(dir_.filePath(QStringLiteral("ajustes_%1.ini").arg(QTest::currentTestFunction())), QSettings::IniFormat);
    }

    // ---------------------------------------------------------------- tabla
    void columnasEnElOrdenDelUsuario()
    {
        auto w = abrir();
        QStringList titulos;
        for (int c = 0; c < w->tabla()->model()->columnCount(); ++c) titulos << w->tabla()->model()->headerData(c, Qt::Horizontal).toString();
        QCOMPARE(titulos, (QStringList{"Código", "Nombre", "Precios", "Categoría", "Proveedor", "Cantidad", "Medida bolsa", "Vencimiento", "Stock mín."}));
        QCOMPARE(w->cantidadDeFilas(), N);
        QCOMPARE(w->tabla()->model()->index(0, 2).data().toString(), QString("500 g: $ 1.000"));
    }

    // ---------------------------------------------------------------- buscador
    void buscarPorPrecio()
    {
        auto w = abrir();
        w->buscador()->setText("1500");
        QCOMPARE(w->cantidadDeFilas(), 1);                                   // el Producto 050 (1000 + 10 * 50)
        QCOMPARE(w->tabla()->model()->index(0, 1).data().toString(), QString("Producto 050"));
        w->buscador()->setText("1500-1520");
        QCOMPARE(w->cantidadDeFilas(), 3);
        w->buscador()->setText("<1030");
        QCOMPARE(w->cantidadDeFilas(), 3);                                   // 1000, 1010 y 1020
        w->buscador()->setText(">=3980");
        QCOMPARE(w->cantidadDeFilas(), 2);
        w->buscador()->setText("$ 1.500");
        QCOMPARE(w->cantidadDeFilas(), 1);
        w->buscador()->setText("producto 050 1500");                         // texto + precio a la vez
        QCOMPARE(w->cantidadDeFilas(), 1);
        w->buscador()->setText("");
        QCOMPARE(w->cantidadDeFilas(), N);
    }

    // ---------------------------------------------------------------- posición
    void refrescarNoMueveLaLista()
    {
        auto w = abrir();
        w->seleccionar({id(130)}, id(130));
        w->tabla()->scrollTo(w->tabla()->model()->index(120, 0), QAbstractItemView::PositionAtTop);
        const qint64 primera = w->idPrimeraFilaVisible();
        QCOMPARE(primera, id(120));
        w->refrescar();                                                      // por ejemplo, después de editar un producto
        QCOMPARE(w->idPrimeraFilaVisible(), primera);
        QCOMPARE(w->idActual(), id(130));
        QCOMPARE(w->idsSeleccionados(), (QList<qint64>{id(130)}));
    }

    void alTerminarLaBusquedaVuelveAdondeEstaba()
    {
        auto w = abrir();
        w->seleccionar({id(130)}, id(130));
        w->tabla()->scrollTo(w->tabla()->model()->index(120, 0), QAbstractItemView::PositionAtTop);
        const qint64 primera = w->idPrimeraFilaVisible();
        QVERIFY(w->tabla()->verticalScrollBar()->value() > 0);

        w->buscador()->setText("1500");                                      // empieza la búsqueda: queda 1 resultado
        QCOMPARE(w->cantidadDeFilas(), 1);
        w->buscador()->setText("");                                          // termina la búsqueda
        QCOMPARE(w->cantidadDeFilas(), N);
        QCOMPARE(w->idPrimeraFilaVisible(), primera);                        // no volvió al principio
        QCOMPARE(w->idActual(), id(130));                                    // y sigue marcado lo que estaba marcado
    }

    void alTerminarLaBusquedaSeQuedaEnLoQueSeEligio()
    {
        auto w = abrir();
        QCOMPARE(w->idPrimeraFilaVisible(), id(0));                          // empieza arriba de todo
        w->buscador()->setText("2500");                                      // el Producto 150
        QCOMPARE(w->cantidadDeFilas(), 1);
        w->seleccionar({id(150)}, id(150));                                  // lo elige entre los resultados
        w->buscador()->setText("");
        QCOMPARE(w->idActual(), id(150));
        QVERIFY(w->tabla()->verticalScrollBar()->value() > 0);               // no volvió al principio
        QVERIFY2(esVisible(*w, id(150)), "el producto elegido tiene que verse en la lista");
    }

    void laBusquedaEscritaPocoAPocoTambienConservaElLugar()
    {
        auto w = abrir();
        w->seleccionar({id(200)}, id(200));
        w->tabla()->scrollTo(w->tabla()->model()->index(190, 0), QAbstractItemView::PositionAtTop);
        const qint64 primera = w->idPrimeraFilaVisible();
        for (const QString& t : {QStringLiteral("p"), QStringLiteral("pr"), QStringLiteral("pro"), QStringLiteral("prod"), QStringLiteral("prodx")})
            w->buscador()->setText(t);                                       // tecla por tecla
        QCOMPARE(w->cantidadDeFilas(), 0);
        w->buscador()->clear();
        QCOMPARE(w->idPrimeraFilaVisible(), primera);
        QCOMPARE(w->idActual(), id(200));
    }

    void laPosicionSeGuardaYSeRestauraAlReabrir()
    {
        qint64 primera = 0;
        {
            auto w = abrir();
            w->seleccionar({id(110)}, id(110));
            w->tabla()->scrollTo(w->tabla()->model()->index(100, 0), QAbstractItemView::PositionAtTop);
            primera = w->idPrimeraFilaVisible();
            QCOMPARE(primera, id(100));
            w->close();                                                      // al cerrar guarda la posición
        }
        auto w2 = abrir();                                                   // programa nuevo, mismos ajustes
        QCOMPARE(w2->idActual(), id(110));
        QCOMPARE(w2->idPrimeraFilaVisible(), primera);                       // no empieza por el principio
    }

    void sePuedeCerrarEnMedioDeUnaBusqueda()
    {
        qint64 primera = 0;
        {
            auto w = abrir();
            w->tabla()->scrollTo(w->tabla()->model()->index(60, 0), QAbstractItemView::PositionAtTop);
            primera = w->idPrimeraFilaVisible();
            w->buscador()->setText("1500");                                  // se cierra con la búsqueda a medias
            w->close();
        }
        auto w2 = abrir();
        QCOMPARE(w2->cantidadDeFilas(), N);                                  // se abre con la lista completa…
        QCOMPARE(w2->idPrimeraFilaVisible(), primera);                       // …en el lugar de antes de buscar
    }

    void ordenYAnchosSeRecuerdan()
    {
        {
            auto w = abrir();
            w->tabla()->horizontalHeader()->setSortIndicator(5, Qt::DescendingOrder);   // por cantidad, de mayor a menor
            w->close();
        }
        auto w2 = abrir();
        QCOMPARE(w2->tabla()->horizontalHeader()->sortIndicatorSection(), 5);
        QVERIFY(w2->tabla()->horizontalHeader()->sortIndicatorOrder() == Qt::DescendingOrder);
        QCOMPARE(w2->tabla()->model()->index(0, 5).data().toString(), QString("14"));
    }

    // ---------------------------------------------------------------- ventas y compras desde la ventana
    void ventaDeVariosProductosDesdeLaVentana()
    {
        auto w = abrir();
        const int antes1 = stock_->obtener(id(0))->cantidad, antes2 = stock_->obtener(id(1))->cantidad;
        w->seleccionar({id(0), id(1)}, id(0));
        int mensajes = 0;
        Conductor c([&](QWidget* ventana) {
            if (auto* d = qobject_cast<DialogoOperacion*>(ventana)) {
                QCOMPARE(d->cantidadDeLineas(), 2);                          // los dos productos elegidos ya están cargados
                d->fijarCantidad(0, 2);
                d->fijarCantidad(1, 3);
                QCOMPARE(d->total(), 2 * 1000.0 + 3 * 1010.0);               // la suma de los importes
                d->fijarDatosVenta({"Efectivo", "", 0});                     // con medio de pago: no pregunta nada
                d->accept();
            } else if (auto* m = qobject_cast<QMessageBox*>(ventana)) {
                QVERIFY(m->text().contains("$ 5.030"));                      // el cartel final muestra el total
                ++mensajes;
                m->accept();
            }
        });
        w->venta();
        QCOMPARE(mensajes, 1);
        QCOMPARE(stock_->obtener(id(0))->cantidad, antes1 - 2);              // baja el stock de cada uno
        QCOMPARE(stock_->obtener(id(1))->cantidad, antes2 - 3);
        const auto ops = stock_->operaciones();
        QCOMPARE(ops.size(), 1);
        QCOMPARE(ops[0].total, 5030.0);
        QCOMPARE(w->tabla()->model()->index(0, 5).data().toString(), QString::number(antes1 - 2));   // y la tabla se actualiza
    }

    void compraSumaStockDesdeLaVentana()
    {
        auto w = abrir();
        const int antes = stock_->obtener(id(5))->cantidad;
        w->seleccionar({id(5)}, id(5));
        Conductor c([&](QWidget* ventana) {
            if (auto* d = qobject_cast<DialogoOperacion*>(ventana)) {
                d->fijarCantidad(0, 10);
                d->accept();
            } else {
                cerrarCualquierMensaje(ventana);
            }
        });
        w->compra();
        QCOMPARE(stock_->obtener(id(5))->cantidad, antes + 10);
        QVERIFY(stock_->operaciones().first().tipo == TipoOperacion::Compra);
    }

    void cancelarLaVentaNoCambiaNada()
    {
        auto w = abrir();
        const int antes = stock_->obtener(id(0))->cantidad;
        w->seleccionar({id(0)}, id(0));
        Conductor c([&](QWidget* ventana) { if (auto* d = qobject_cast<DialogoOperacion*>(ventana)) d->reject(); });
        w->venta();
        QCOMPARE(stock_->obtener(id(0))->cantidad, antes);
        QVERIFY(stock_->operaciones().isEmpty());
    }

    void laVentaMantieneLaPosicionDeLaLista()
    {
        auto w = abrir();
        w->seleccionar({id(160)}, id(160));
        w->tabla()->scrollTo(w->tabla()->model()->index(150, 0), QAbstractItemView::PositionAtTop);
        const qint64 primera = w->idPrimeraFilaVisible();
        Conductor c([&](QWidget* ventana) {
            if (auto* d = qobject_cast<DialogoOperacion*>(ventana)) { d->fijarDatosVenta({"Efectivo", "", 0}); d->accept(); }
            else cerrarCualquierMensaje(ventana);
        });
        w->venta();
        QCOMPARE(w->idPrimeraFilaVisible(), primera);
        QCOMPARE(w->idActual(), id(160));
    }

    // ---------------------------------------------------------------- el diálogo de venta/compra
    void noSePuedeVenderMasQueElStock()
    {
        Producto p; p.nombre = "Poco"; p.cantidad = 3; p.precios = {{"", 100}};
        p.id = stock_->crear(p).id;
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {p.id});
        d.fijarCantidad(0, 99);
        QCOMPARE(d.lineas().first().cantidad, 3);                            // se frena en lo que hay
    }

    void productoSinStockBloqueaLaVenta()
    {
        Producto p; p.nombre = "Agotado"; p.cantidad = 0; p.precios = {{"", 100}};
        p.id = stock_->crear(p).id;
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {p.id});
        QCOMPARE(d.lineas().first().cantidad, 0);
        QVERIFY(!d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        Conductor c(cerrarCualquierMensaje);
        d.accept();                                                          // avisa y no se cierra
        QVERIFY(d.result() != QDialog::Accepted);
    }

    void presentacionYPrecioEnLaVenta()
    {
        Producto p; p.nombre = "Avena"; p.cantidad = 20; p.precios = {{"500 g", 1900}, {"1000 g", 3600}};
        p.id = stock_->crear(p).id;
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {p.id});
        d.fijarCantidad(0, 2);
        QCOMPARE(d.total(), 3800.0);                                         // 2 × 1900
        d.elegirPresentacion(0, 1);                                          // cambia a la de 1000 g
        QCOMPARE(d.total(), 7200.0);                                         // 2 × 3600
        QCOMPARE(d.lineas().first().presentacion, QString("1000 g"));
        d.fijarPrecio(0, 3500);                                              // descuento a mano
        QCOMPARE(d.total(), 7000.0);
        QCOMPARE(d.lineas().first().precioUnitario, 3500.0);
    }

    void unProductoSinPrecioSePuedeVenderConPrecioManual()
    {
        Producto p; p.nombre = "Suelto"; p.cantidad = 5;
        p.id = stock_->crear(p).id;
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {p.id});
        d.fijarPrecio(0, 250);
        d.fijarCantidad(0, 4);
        QCOMPARE(d.total(), 1000.0);
    }

    void agregarProductosConElBuscadorDelDialogo()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        QCOMPARE(d.cantidadDeLineas(), 0);
        d.agregarDesdeTexto("producto 007");                                 // un único resultado: se agrega
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().productoId, id(7));
        d.agregarProducto(id(7));                                            // el mismo otra vez: suma una unidad
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().cantidad, 2);
        d.agregarDesdeTexto("1500");                                         // se puede buscar por precio
        QCOMPARE(d.cantidadDeLineas(), 2);
        d.agregarProducto(id(9));
        QCOMPARE(d.cantidadDeLineas(), 3);
    }

    void laCompraNoPideNiMuestraPrecios()
    {
        DialogoOperacion d(TipoOperacion::Compra, stock_->listar(), {id(1)});
        QCOMPARE(d.total(), 0.0);
        QCOMPARE(d.lineas().first().cantidad, 1);
        QCOMPARE(d.lineas().first().precioUnitario, 0.0);
    }

    // ---------------------------------------------------------------- diálogo de producto
    void dialogoDeProductoDevuelveLoQueSeCargo()
    {
        Producto p;
        p.id = 42; p.codigo = "A1"; p.nombre = "Yerba"; p.categoria = "Almacén"; p.proveedor = "Zucchi";
        p.cantidad = 6; p.stockMinimo = 2; p.medidaBolsa = "10x20"; p.notas = "nota"; p.vencimiento = "2027-01-31";
        p.precios = {{"500 g", 1900}, {"1000 g", 3700.5}};
        DialogoProducto d({"Almacén"}, {"Zucchi"}, &p);
        const Producto r = d.resultado();
        QCOMPARE(r.id, qint64(42));
        QCOMPARE(r.nombre, p.nombre);
        QCOMPARE(r.vencimiento, p.vencimiento);
        QCOMPARE(r.medidaBolsa, p.medidaBolsa);
        QCOMPARE(r.precios.size(), 2);
        QCOMPARE(r.precios[1].precio, 3700.5);
        QCOMPARE(r.cantidad, 6);
    }

    void calendarioDeVencimientoEmpiezaElDomingo()
    {
        Producto p; p.nombre = "Yerba";
        DialogoProducto d({}, {}, &p);
        auto* fecha = d.findChild<QDateEdit*>("dateVencimiento");
        QVERIFY(fecha && fecha->calendarWidget());
        QCOMPARE(fecha->calendarWidget()->firstDayOfWeek(), Qt::Sunday);
    }

    void alEditarApareceGananciaPorcentaje()
    {
        Producto p; p.nombre = "Yerba";
        DialogoProducto d({}, {}, &p, nullptr, stock_->columnas());
        auto* campo = d.findChild<QLineEdit*>(QStringLiteral("campoPropio_") + UUID_COLUMNA_GANANCIA);
        QVERIFY(campo);                                          // aunque esté oculta en la tabla
        QVERIFY(campo->placeholderText().contains("30"));
    }

    void dialogoDeProductoNoAceptaPrecioInvalido()
    {
        Producto p; p.nombre = "Yerba";
        DialogoProducto d({}, {}, &p);
        auto* tabla = d.findChild<QTableWidget*>("tablaPrecios");
        tabla->insertRow(0);
        tabla->setItem(0, 0, new QTableWidgetItem("500 g"));
        tabla->setItem(0, 1, new QTableWidgetItem("mil pesos"));
        int avisos = 0;
        Conductor c([&](QWidget* w) { if (qobject_cast<QMessageBox*>(w)) { ++avisos; cerrarCualquierMensaje(w); } });
        d.accept();
        QCOMPARE(avisos, 1);
        QVERIFY(d.result() != QDialog::Accepted);
        tabla->item(0, 1)->setText("1.900,50");
        d.accept();
        QVERIFY(d.result() == QDialog::Accepted);
        QCOMPARE(d.resultado().precios.first().precio, 1900.5);
    }

    // ---------------------------------------------------------------- columnas: la tabla sigue a la base
    static QStringList titulosDe(VentanaPrincipal& w)
    {
        QStringList l;
        for (int c = 0; c < w.tabla()->model()->columnCount(); ++c) l << w.tabla()->model()->headerData(c, Qt::Horizontal).toString();
        return l;
    }

    static int columnaConTitulo(VentanaPrincipal& w, const QString& titulo) { return titulosDe(w).indexOf(titulo); }

    void laTablaSigueALaEstructuraDeLaBase()
    {
        auto w = abrir();
        QCOMPARE(titulosDe(*w).size(), 9);
        QVERIFY(stock_->agregarColumna("Marca", TipoColumna::Texto).ok);
        w->refrescar();
        QCOMPARE(titulosDe(*w).size(), 10);
        QCOMPARE(titulosDe(*w).last(), QString("Marca"));                          // una columna nueva se ve al final

        QVERIFY(stock_->mostrarColumna(stock_->columnaPorClave("proveedor")->id, false).ok);
        w->refrescar();
        QVERIFY(!titulosDe(*w).contains("Proveedor"));                              // oculta: no se ve (los datos quedan)
        QCOMPARE(w->cantidadDeFilas(), N);

        QVERIFY(stock_->renombrarColumna(stock_->columnaPorClave("categoria")->id, "Rubro").ok);
        w->refrescar();
        QVERIFY(titulosDe(*w).contains("Rubro") && !titulosDe(*w).contains("Categoría"));

        QVERIFY(stock_->moverColumna(stock_->columnaPorClave("cantidad")->id, 0).ok);
        w->refrescar();
        QCOMPARE(titulosDe(*w).first(), QString("Cantidad"));
        QCOMPARE(w->tabla()->model()->index(0, 0).data().toString(), QString("10"));  // y la fila trae el dato de esa columna

        QVERIFY(stock_->eliminarColumna(stock_->columnaPorClave("medida_bolsa")->id).ok);
        QVERIFY(stock_->eliminarColumna(stock_->columnas().last().id).ok);          // «Marca»
        w->refrescar();
        QVERIFY(!titulosDe(*w).contains("Medida bolsa") && !titulosDe(*w).contains("Marca"));
        QCOMPARE(w->cantidadDeFilas(), N);
        QCOMPARE(w->columnasVisibles().size(), 7);
    }

    void losValoresDeLasColumnasPropiasSeVenYSeOrdenan()
    {
        const qint64 peso = stock_->agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        const qint64 compra = stock_->agregarColumna("Última compra", TipoColumna::Fecha).id;
        const QString uPeso = stock_->columna(peso)->uuid, uCompra = stock_->columna(compra)->uuid;
        const QStringList pesos = {"10", "2,5", "1.234,5"};
        for (int i = 0; i < 3; ++i) {
            Producto p = *stock_->obtener(id(i));
            p.extra = {{uPeso, pesos[i]}, {uCompra, "01/11/2026"}};
            QVERIFY(stock_->actualizar(p).ok);
        }
        auto w = abrir();
        const int cPeso = columnaConTitulo(*w, "Peso (kg)"), cCompra = columnaConTitulo(*w, "Última compra");
        QVERIFY(cPeso >= 0 && cCompra >= 0);
        QCOMPARE(w->tabla()->model()->index(w->filaDe(id(1)), cPeso).data().toString(), QString("2,5"));        // se ve formateado
        QCOMPARE(w->tabla()->model()->index(w->filaDe(id(2)), cPeso).data().toString(), QString("1.234,5"));
        QCOMPARE(w->tabla()->model()->index(w->filaDe(id(0)), cCompra).data().toString(), QString("01/11/2026"));
        QCOMPARE(w->tabla()->model()->index(w->filaDe(id(5)), cPeso).data().toString(), QString());              // sin valor, vacío
        // ordena como número (2,5 < 10 < 1234,5) y no como texto, y lo que no tiene valor va al final
        w->tabla()->horizontalHeader()->setSortIndicator(cPeso, Qt::AscendingOrder);
        QCOMPARE(w->tabla()->model()->index(0, cPeso).data().toString(), QString("2,5"));
        QCOMPARE(w->tabla()->model()->index(1, cPeso).data().toString(), QString("10"));
        QCOMPARE(w->tabla()->model()->index(2, cPeso).data().toString(), QString("1.234,5"));
        QCOMPARE(w->tabla()->model()->index(3, cPeso).data().toString(), QString());
        // y se puede buscar por lo que se cargó ahí, escrito como se acostumbra
        w->buscador()->setText("1.234,5");
        QCOMPARE(w->cantidadDeFilas(), 1);
        w->buscador()->setText("1234.5");
        QCOMPARE(w->cantidadDeFilas(), 1);
    }

    void arrastrarUnTituloGuardaElNuevoOrden()
    {
        auto w = abrir();
        auto* cabecera = w->tabla()->horizontalHeader();
        const int cantidad = columnaConTitulo(*w, "Cantidad");
        cabecera->moveSection(cabecera->visualIndex(cantidad), 0);                  // lo mismo que arrastrarla al principio
        QCOMPARE(stock_->columnas().first().clave, QString("cantidad"));            // quedó guardado en la base
        QCOMPARE(titulosDe(*w).first(), QString("Cantidad"));
        QCOMPARE(w->cantidadDeFilas(), N);
        // una columna oculta conserva su lugar
        QVERIFY(stock_->mostrarColumna(stock_->columnaPorClave("proveedor")->id, false).ok);
        w->refrescar();
        cabecera->moveSection(cabecera->visualIndex(columnaConTitulo(*w, "Medida bolsa")), 0);
        QCOMPARE(titulosDe(*w).first(), QString("Medida bolsa"));
        QCOMPARE(titulosDe(*w).at(1), QString("Cantidad"));                          // las demás siguen en su orden
        QVERIFY(!stock_->columnaPorClave("proveedor")->visible);                      // la oculta sigue oculta…
        QCOMPARE(stock_->columnas().size(), 11);                                       // …y no se perdió ninguna
    }

    void elOrdenYElAnchoSeRecuerdanPorColumnaAunqueCambienLasDemas()
    {
        const qint64 peso = stock_->agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        Q_UNUSED(peso);
        {
            auto w = abrir();
            const int c = columnaConTitulo(*w, "Peso (kg)");
            w->tabla()->horizontalHeader()->setSortIndicator(c, Qt::DescendingOrder);
            w->tabla()->setColumnWidth(c, 222);
            w->close();
        }
        QVERIFY(stock_->mostrarColumna(stock_->columnaPorClave("codigo")->id, false).ok);   // cambian los números de columna
        auto w2 = abrir();
        const int c2 = columnaConTitulo(*w2, "Peso (kg)");
        QCOMPARE(c2, 8);                                                             // (era la 9)
        QCOMPARE(w2->tabla()->horizontalHeader()->sortIndicatorSection(), c2);
        QVERIFY(w2->tabla()->horizontalHeader()->sortIndicatorOrder() == Qt::DescendingOrder);
        QCOMPARE(w2->tabla()->columnWidth(c2), 222);
    }

    void sinLaColumnaDeVencimientoNoHayAvisosDeVencimiento()
    {
        Producto p;
        p.nombre = "Vencido";
        p.vencimiento = QDate::currentDate().addDays(-3).toString(Qt::ISODate);
        const qint64 idVencido = stock_->crear(p).id;
        auto w = abrir();
        const QModelIndex celda = w->tabla()->model()->index(w->filaDe(idVencido), 1);
        QVERIFY(celda.data(Qt::BackgroundRole).isValid());                          // fila marcada como vencida
        QVERIFY2(w->textoResumen().contains("1 vencidos"), qPrintable(w->textoResumen()));
        QVERIFY(stock_->eliminarColumna(stock_->columnaPorClave("vencimiento")->id).ok);
        w->refrescar();
        QVERIFY(!w->tabla()->model()->index(w->filaDe(idVencido), 1).data(Qt::BackgroundRole).isValid());
        QVERIFY(!w->textoResumen().contains("vencidos"));
        QVERIFY(stock_->restaurarColumna(stock_->columnasQuitadas().first().id).ok);   // al volver a ponerla, vuelven los avisos
        w->refrescar();
        QVERIFY(w->tabla()->model()->index(w->filaDe(idVencido), 1).data(Qt::BackgroundRole).isValid());
    }

    // ---------------------------------------------------------------- columnas: diálogo de producto
    void elDialogoDeProductoSigueALasColumnas()
    {
        const qint64 marca = stock_->agregarColumna("Marca", TipoColumna::Texto).id;
        const qint64 peso = stock_->agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        QVERIFY(stock_->renombrarColumna(stock_->columnaPorClave("proveedor")->id, "Distribuidor").ok);
        QVERIFY(stock_->eliminarColumna(stock_->columnaPorClave("medida_bolsa")->id).ok);
        QVERIFY(stock_->eliminarColumna(stock_->columnaPorClave("vencimiento")->id).ok);

        Producto p = *stock_->obtener(id(0));
        DialogoProducto d({}, {}, &p, nullptr, stock_->columnas());
        d.show();
        QTest::qWait(20);
        QCOMPARE(d.findChild<QLabel*>("labelProveedor")->text(), QString("Distribuidor:"));        // con el título nuevo
        QVERIFY(d.findChild<QLineEdit*>("inputMedidaBolsa")->isHidden());                        // quitadas: no aparecen
        QVERIFY(d.findChild<QCheckBox*>("checkVence")->isHidden());
        QVERIFY(!d.findChild<QLineEdit*>("inputNombre")->isHidden());
        QVERIFY(d.campoPropio("Marca") && !d.campoPropio("Marca")->isHidden());                   // y las propias, sí
        QVERIFY(d.campoPropio("Peso (kg)"));
        QVERIFY(!d.campoPropio("Peso (kg)")->placeholderText().isEmpty());

        d.campoPropio("Marca")->setText("  Krocante ");
        d.campoPropio("Peso (kg)")->setText("1.234,5");
        QCOMPARE(d.resultado().extra.value(stock_->columna(marca)->uuid), QString("Krocante"));
        QCOMPARE(d.resultado().extra.value(stock_->columna(peso)->uuid), QString("1234.5"));
        // un número que no es número: avisa y no cierra
        d.campoPropio("Peso (kg)")->setText("mucho");
        int avisos = 0;
        Conductor c([&](QWidget* w) { if (qobject_cast<QMessageBox*>(w)) { ++avisos; cerrarCualquierMensaje(w); } });
        d.accept();
        QCOMPARE(avisos, 1);
        QVERIFY(d.result() != QDialog::Accepted);
        d.campoPropio("Peso (kg)")->setText("");                                                  // vacío vale (queda sin dato)
        d.accept();
        QVERIFY(d.result() == QDialog::Accepted);
        QVERIFY(!d.resultado().extra.contains(stock_->columna(peso)->uuid));
    }

    void conMuchasColumnasElDialogoDeProductoEntraEnLaPantalla()
    {
        for (int i = 1; i <= 12; ++i) stock_->agregarColumna(QStringLiteral("Columna %1").arg(i), TipoColumna::Numero);
        DialogoProducto d({}, {}, nullptr, nullptr, stock_->columnas());
        d.show();
        QTest::qWait(20);
        const int pantalla = d.screen()->availableGeometry().height();
        QVERIFY2(d.height() < pantalla, qPrintable(QStringLiteral("%1 de alto en una pantalla de %2").arg(d.height()).arg(pantalla)));
        QVERIFY(d.minimumSizeHint().height() < 768 - 90);                    // y se puede achicar hasta entrar en la de la tía
        d.resize(d.width(), 768 - 90);
        QTest::qWait(20);

        auto* area = d.findChild<QScrollArea*>("areaFormulario");
        auto* botones = d.findChild<QDialogButtonBox*>("buttonBox");
        auto* nombre = d.findChild<QLineEdit*>("inputNombre");
        auto* notas = d.findChild<QWidget*>("textNotas");
        QVERIFY(area && botones && nombre && notas);
        QVERIFY(area->verticalScrollBar()->maximum() > 0);
        QCOMPARE(area->horizontalScrollBar()->maximum(), 0);                 // a lo ancho no se corta nada
        QVERIFY(d.rect().contains(botones->geometry()));                     // Aceptar y Cancelar, siempre a la vista
        QCOMPARE(d.focusWidget(), d.findChild<QLineEdit*>("inputCodigo"));   // el foco arranca donde siempre

        // Con Tab se recorre todo, y el campo donde se escribe siempre se ve
        QVERIFY(!seVeEntero(area, d.campoPropio("Columna 12")));
        for (int i = 0; i < 60 && d.focusWidget() != d.campoPropio("Columna 12"); ++i) QTest::keyClick(d.focusWidget(), Qt::Key_Tab);
        QCOMPARE(d.focusWidget(), d.campoPropio("Columna 12"));
        QVERIFY(seVeEntero(area, d.campoPropio("Columna 12")));
        area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
        QVERIFY(seVeEntero(area, notas));                                    // y se llega hasta lo último

        // Si falta algo o está mal, el aviso lleva hasta ese campo aunque haya quedado fuera de la vista
        Conductor c([&](QWidget* w) { cerrarCualquierMensaje(w); });
        QVERIFY(!seVeEntero(area, nombre));
        d.accept();
        QCOMPARE(d.focusWidget(), nombre);
        QVERIFY(seVeEntero(area, nombre));
        nombre->setText("Yerba");
        d.campoPropio("Columna 12")->setText("mucho");
        QVERIFY(!seVeEntero(area, d.campoPropio("Columna 12")));
        d.accept();
        QCOMPARE(d.focusWidget(), d.campoPropio("Columna 12"));
        QVERIFY(seVeEntero(area, d.campoPropio("Columna 12")));
        QVERIFY(d.result() != QDialog::Accepted);
    }

    void conPocasColumnasElDialogoDeProductoNoSeDesplaza()
    {
        DialogoProducto d({}, {}, nullptr, nullptr, stock_->columnas());
        d.show();
        QTest::qWait(20);
        auto* area = d.findChild<QScrollArea*>("areaFormulario");
        QCOMPARE(area->verticalScrollBar()->maximum(), 0);
        QCOMPARE(area->horizontalScrollBar()->maximum(), 0);
        QCOMPARE(d.width(), 520);                                            // el ancho de siempre
    }

    void laRuedaSobreElDialogoDeProductoNoCambiaLosValores()
    {
        for (int i = 1; i <= 12; ++i) stock_->agregarColumna(QStringLiteral("Columna %1").arg(i), TipoColumna::Texto);
        Producto p;
        p.nombre = "Yerba"; p.categoria = "Almacén"; p.proveedor = "Zucchi"; p.cantidad = 50; p.stockMinimo = 5; p.vencimiento = "2027-01-31";
        DialogoProducto d({"Almacén", "Bebidas"}, {"Zucchi", "Otro"}, &p, nullptr, stock_->columnas());
        d.show();
        d.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&d));
        auto* area = d.findChild<QScrollArea*>("areaFormulario");
        auto* cantidad = d.findChild<QSpinBox*>("spinCantidad");
        for (const char* nombre : {"comboCategoria", "comboProveedor", "spinCantidad", "dateVencimiento", "spinStockMinimo"}) {
            auto* campo = d.findChild<QWidget*>(QLatin1String(nombre));
            QVERIFY2(campo, nombre);
            for (const bool conFoco : {false, true}) {
                (conFoco ? campo : d.findChild<QWidget*>("inputCodigo"))->setFocus();
                area->ensureWidgetVisible(campo);
                area->verticalScrollBar()->setValue(area->verticalScrollBar()->value() - 40);   // que quede lugar para bajar
                const int antes = area->verticalScrollBar()->value();
                ruedaAbajo(campo);
                QVERIFY2(area->verticalScrollBar()->value() > antes, nombre);                    // se movió el formulario
                QCOMPARE(campo->hasFocus(), conFoco);                                            // y el foco quedó donde estaba
            }
        }
        const Producto r = d.resultado();
        QCOMPARE(r.cantidad, 50);
        QCOMPARE(r.stockMinimo, 5);
        QCOMPARE(r.categoria, QString("Almacén"));
        QCOMPARE(r.proveedor, QString("Zucchi"));
        QCOMPARE(r.vencimiento, QString("2027-01-31"));

        // Si entra todo y no hay nada para desplazar, con el campo elegido la rueda sigue cambiando el valor, como antes
        DialogoProducto chico({}, {}, &p);
        chico.show();
        QTest::qWait(20);
        cantidad = chico.findChild<QSpinBox*>("spinCantidad");
        chico.findChild<QWidget*>("inputCodigo")->setFocus();
        ruedaAbajo(cantidad);
        QCOMPARE(cantidad->value(), 50);
        chico.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&chico));
        cantidad->setFocus();
        ruedaAbajo(cantidad);
        QCOMPARE(cantidad->value(), 49);
    }

    void editarUnaFilaDesdeLaVentanaGuardaLasColumnasPropiasYLaCantidad()
    {
        const qint64 marca = stock_->agregarColumna("Marca", TipoColumna::Texto).id;
        auto w = abrir();
        const qint64 elegido = id(3);
        w->seleccionar({elegido}, elegido);
        const int cantidadInicial = stock_->obtener(elegido)->cantidad;
        bool hecho = false;
        Conductor c([&](QWidget* ventana) {
            auto* d = qobject_cast<DialogoProducto*>(ventana);
            if (!d || hecho) return;
            hecho = true;
            d->campoPropio("Marca")->setText("Krocante");
            d->findChild<QSpinBox*>("spinCantidad")->setValue(cantidadInicial + 7);
            d->accept();
        });
        w->editar();
        QVERIFY(hecho);
        const Producto g = *stock_->obtener(elegido);
        QCOMPARE(g.extra.value(stock_->columna(marca)->uuid), QString("Krocante"));
        QCOMPARE(g.cantidad, cantidadInicial + 7);
        const int col = columnaConTitulo(*w, "Marca");
        QCOMPARE(w->tabla()->model()->index(w->filaDe(elegido), col).data().toString(), QString("Krocante"));   // y la tabla se actualizó
    }

    // ---------------------------------------------------------------- la foto (2.20.0)
    void laFotoSeAchicaSeEnderezaYNoLlevaLosDatosDeLaCamara()
    {
        QTemporaryDir dir;
        // Como la del celular: acostada, con el giro anotado aparte. Arriba a la izquierda (derecha ya girada) hay rojo
        QImage grande(3000, 2000, QImage::Format_RGB32);
        grande.fill(Qt::blue);
        QPainter(&grande).fillRect(0, 0, 1500, 1000, Qt::red);
        QImageWriter escribir(dir.filePath("una.jpg"), "jpg");
        escribir.setText("Comment", "dato secreto");
        escribir.setTransformation(QImageIOHandler::TransformationRotate90);
        QVERIFY(escribir.write(grande));
        QString error;
        QByteArray jpg = achicarFoto(dir.filePath("una.jpg"), &error);
        QVERIFY2(!jpg.isEmpty(), qPrintable(error));
        QVERIFY(!jpg.contains("secreto") && !jpg.contains("Exif"));
        QImage foto = QImage::fromData(jpg);
        QCOMPARE(foto.size(), QSize(533, 800));
        QVERIFY(QColor(foto.pixel(500, 40)).red() > 200);                              // el rojo, arriba a la derecha
        QVERIFY(QColor(foto.pixel(30, 40)).blue() > 200);
        // Transparente y chica: en blanco y del mismo tamaño
        QImage transparente(100, 50, QImage::Format_ARGB32);
        transparente.fill(Qt::transparent);
        QVERIFY(transparente.save(dir.filePath("dos.png")));
        foto = QImage::fromData(achicarFoto(dir.filePath("dos.png"), &error));
        QCOMPARE(foto.size(), QSize(100, 50));
        QCOMPARE(QColor(foto.pixel(50, 25)), QColor(Qt::white));
        // Con los colores amplios de los celulares nuevos (Display P3): se pasan a los de siempre
        QImage p3(100, 100, QImage::Format_RGB32);
        p3.fill(QColor(200, 100, 100));
        p3.setColorSpace(QColorSpace::DisplayP3);
        QVERIFY(p3.save(dir.filePath("p3.png")));
        foto = QImage::fromData(achicarFoto(dir.filePath("p3.png"), &error));
        QVERIFY(QColor(foto.pixel(50, 50)).red() > 208);
        // Una con mucho detalle, de lo que más pesa, entra igual
        QImage ruido(1600, 1600, QImage::Format_RGB32);
        QRandomGenerator azar(1);
        for (int y = 0; y < ruido.height(); ++y) azar.fillRange(reinterpret_cast<quint32*>(ruido.scanLine(y)), ruido.width());
        QVERIFY(ruido.save(dir.filePath("ruido.png")));
        jpg = achicarFoto(dir.filePath("ruido.png"), &error);
        QVERIFY(Stock::fotoValida(jpg));
        QVERIFY(!jpg.isEmpty());
        // Lo que no es una foto
        QFile f(dir.filePath("no.jpg"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hola");
        f.close();
        error.clear();
        QVERIFY(achicarFoto(f.fileName(), &error).isEmpty() && !error.isEmpty());
    }

    void laFotoSeEligeSeVeYSeQuitaDesdeElEditor()
    {
        QTemporaryDir dir;
        QImage una(600, 400, QImage::Format_RGB32);
        una.fill(Qt::darkGreen);
        QVERIFY(una.save(dir.filePath("una.png")));
        auto w = abrir();
        const qint64 elegido = id(3);
        w->seleccionar({elegido}, elegido);
        // Una vuelta por el editor; `accion` elige, quita o nada
        const auto editar = [&](const std::function<void(DialogoProducto*)>& accion, bool aceptar = true) {
            bool hecho = false;
            Conductor c([&](QWidget* ventana) {
                auto* d = qobject_cast<DialogoProducto*>(ventana);
                if (!d || hecho) return;
                hecho = true;
                accion(d);
                if (aceptar) d->accept(); else d->reject();
            });
            w->editar();
            QVERIFY(hecho);
        };
        const auto quitar = [](DialogoProducto* d) { return d->findChild<QPushButton*>("btnQuitarFoto"); };
        const auto ver = [](DialogoProducto* d) { return d->findChild<QPushButton*>("btnVerFoto"); };
        editar([&](DialogoProducto* d) {
            QVERIFY(ver(d)->isHidden() && quitar(d)->isHidden());
            d->usarFoto(dir.filePath("una.png"));
            QVERIFY(!ver(d)->isHidden() && !quitar(d)->isHidden());
        }, false);
        QVERIFY(stock_->foto(elegido).isEmpty());                                      // con «Cancelar» no se guarda
        editar([&](DialogoProducto* d) { d->usarFoto(dir.filePath("una.png")); });
        const QByteArray guardada = stock_->foto(elegido);
        QCOMPARE(QImage::fromData(guardada).size(), QSize(600, 400));
        const qint64 cambio = stock_->conFoto().value(elegido);
        editar([&](DialogoProducto* d) {
            QVERIFY(!ver(d)->isHidden());
            QCOMPARE(ver(d)->iconSize(), QSize(96, 64));
        });
        QCOMPARE(stock_->conFoto().value(elegido), cambio);                            // sin tocarla no se vuelve a guardar
        // Al dejar el mouse sobre el nombre, la foto y la nota (con sus signos)
        Producto p = *stock_->obtener(elegido);
        p.notas = "a < b & c";
        QVERIFY(stock_->actualizar(p).ok);
        w->refrescar();
        auto* tabla = w->tabla();
        tabla->scrollTo(tabla->model()->index(w->filaDe(elegido), 0), QAbstractItemView::PositionAtTop);
        const auto cartel = [&](int columna) {
            const QPoint punto = tabla->visualRect(tabla->model()->index(w->filaDe(elegido), columna)).center();
            QToolTip::hideText();
            QHelpEvent e(QEvent::ToolTip, punto, tabla->viewport()->mapToGlobal(punto));
            QApplication::sendEvent(tabla->viewport(), &e);
            return QToolTip::text();
        };
        const QString enNombre = cartel(columnaConTitulo(*w, "Nombre"));
        QVERIFY(enNombre.startsWith("<img src=\"data:image/jpeg;base64,") && enNombre.contains("width=\"260\" height=\"173\""));
        QVERIFY(enNombre.endsWith("a &lt; b &amp; c"));
        QVERIFY(!cartel(columnaConTitulo(*w, "Código")).contains("<img"));
        QToolTip::hideText();
        editar([&](DialogoProducto* d) { quitar(d)->click(); QVERIFY(ver(d)->isHidden()); });
        QVERIFY(stock_->foto(elegido).isEmpty());
        QVERIFY(!cartel(columnaConTitulo(*w, "Nombre")).contains("<img"));
    }

    void guardarOtrosCambiosNoPisaLasVentasHechasMientrasLaVentanaEstabaAbierta()
    {
        auto w = abrir();
        const qint64 elegido = id(3);
        w->seleccionar({elegido}, elegido);
        const int cantidadInicial = stock_->obtener(elegido)->cantidad;
        bool hecho = false;
        Conductor c([&](QWidget* ventana) {
            auto* d = qobject_cast<DialogoProducto*>(ventana);
            if (!d || hecho) return;
            hecho = true;
            // mientras la ventana de edición está abierta, llega una venta (por ejemplo, desde el celular)
            QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{elegido, 2, "", 100}}).ok);
            d->findChild<QLineEdit*>("inputMedidaBolsa")->setText("12x30");           // y la persona guarda otro dato, sin tocar la cantidad
            d->accept();
        });
        w->editar();
        QVERIFY(hecho);
        QCOMPARE(stock_->obtener(elegido)->medidaBolsa, QString("12x30"));
        QCOMPARE(stock_->obtener(elegido)->cantidad, cantidadInicial - 2);              // la venta no se perdió
    }

    void agregarUnaFilaDesdeLaVentanaConUnaColumnaPropia()
    {
        const qint64 marca = stock_->agregarColumna("Marca", TipoColumna::Texto).id;
        auto w = abrir();
        bool hecho = false;
        Conductor c([&](QWidget* ventana) {
            auto* d = qobject_cast<DialogoProducto*>(ventana);
            if (!d || hecho) return;
            hecho = true;
            d->findChild<QLineEdit*>("inputNombre")->setText("Producto nuevo");
            d->findChild<QSpinBox*>("spinCantidad")->setValue(9);
            d->campoPropio("Marca")->setText("Sol");
            d->accept();
        });
        w->agregar();
        QVERIFY(hecho);
        QCOMPARE(w->cantidadDeFilas(), N + 1);
        const Producto nuevo = stock_->listar("producto nuevo").first();
        QCOMPARE(nuevo.cantidad, 9);                                                  // el stock inicial
        QCOMPARE(nuevo.extra.value(stock_->columna(marca)->uuid), QString("Sol"));
    }

    // ---------------------------------------------------------------- columnas: ventana para administrarlas
    void laVentanaDeColumnasAgregaRenombraYOrdena()
    {
        DialogoColumnas d(*stock_);
        d.show();
        auto* lista = d.findChild<QListWidget*>("listaColumnas");
        QCOMPARE(lista->count(), 11);                                                  // las 10 de fábrica y «Ganancia %»
        QVERIFY(lista->item(9)->text().startsWith("Notas"));
        QVERIFY(lista->item(10)->text().startsWith("Ganancia %"));
        QCOMPARE(lista->item(10)->checkState(), Qt::Unchecked);                       // oculta: se carga al editar
        QCOMPARE(lista->item(9)->checkState(), Qt::Unchecked);                        // las notas no se ven en la tabla
        QCOMPARE(lista->item(1)->checkState(), Qt::Checked);

        const Resultado r = d.agregar("Marca", TipoColumna::Texto);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(lista->count(), 12);
        QCOMPARE(d.seleccionada(), r.id);                                              // queda elegida la nueva
        QVERIFY(lista->currentItem()->text().contains("propia"));
        QVERIFY(!d.agregar("marca", TipoColumna::Texto).ok);                           // repetida
        QVERIFY(d.renombrar("Marca comercial").ok);
        QVERIFY(lista->currentItem()->text().startsWith("Marca comercial"));
        QVERIFY(d.cambiarTipo(TipoColumna::Numero).ok);
        QVERIFY(lista->currentItem()->text().contains("número"));
        QVERIFY(d.mover(-1).ok);                                                       // sube un lugar
        QCOMPARE(d.seleccionada(), r.id);
        QCOMPARE(lista->currentRow(), 10);
        QVERIFY(d.mover(+1).ok);
        QCOMPARE(lista->currentRow(), 11);
        // el tilde es «se ve en la tabla»
        lista->item(4)->setCheckState(Qt::Unchecked);                                   // Proveedor
        QVERIFY(!stock_->columnaPorClave("proveedor")->visible);
        QVERIFY(d.huboCambios());
        // el nombre siempre se ve
        const qint64 idNombre = stock_->columnaPorClave("nombre")->id;
        QVERIFY(!d.mostrar(idNombre, false).ok);
        // eliminar: las esenciales no (el botón ni se habilita); las propias, sí
        d.seleccionar(idNombre);
        QVERIFY(!d.findChild<QPushButton*>("btnEliminar")->isEnabled());
        d.seleccionar(stock_->columnaPorClave("cantidad")->id);
        QVERIFY(!d.findChild<QPushButton*>("btnEliminar")->isEnabled());
        QVERIFY(!d.eliminar().ok);
        d.seleccionar(r.id);
        QVERIFY(d.findChild<QPushButton*>("btnEliminar")->isEnabled());
        QVERIFY(d.findChild<QPushButton*>("btnTipo")->isEnabled());
        QVERIFY(d.eliminar().ok);
        QCOMPARE(lista->count(), 11);
        // una del programa se quita y se puede volver a poner
        d.seleccionar(stock_->columnaPorClave("categoria")->id);
        QVERIFY(!d.findChild<QPushButton*>("btnTipo")->isEnabled());                    // las del programa no cambian de tipo
        QVERIFY(!d.findChild<QPushButton*>("btnRestaurar")->isEnabled());
        QVERIFY(d.eliminar().ok);
        QCOMPARE(lista->count(), 10);
        QVERIFY(d.findChild<QPushButton*>("btnRestaurar")->isEnabled());
        QVERIFY(d.restaurar(stock_->columnasQuitadas().first().id).ok);
        QCOMPARE(lista->count(), 11);
        QCOMPARE(lista->item(10)->text().left(9), QString("Categoría"));                // vuelve al final
    }

    void lasPreguntasDeColumnasFuncionanConSusVentanitas()
    {
        // agregar: primero el nombre y después el tipo
        int paso = 0;
        qint64 nueva = 0;
        {
            Conductor c([&](QWidget* w) {
                auto* q = qobject_cast<QInputDialog*>(w);
                if (!q) return;
                if (paso == 0) { q->setTextValue("Origen"); ++paso; q->accept(); }
                else if (paso == 1) { q->setTextValue("Fecha"); ++paso; q->accept(); }
            });
            QVERIFY(DialogoColumnas::pedirAgregar(*stock_, nullptr, &nueva));
            QCOMPARE(stock_->columna(nueva)->nombre, QString("Origen"));
            QVERIFY(stock_->columna(nueva)->tipo == TipoColumna::Fecha);
        }
        // renombrar
        const Columna origen = *stock_->columna(nueva);
        {
            bool hecho = false;
            Conductor c([&](QWidget* w) { if (auto* q = qobject_cast<QInputDialog*>(w); q && !hecho) { hecho = true; q->setTextValue("Procedencia"); q->accept(); } });
            QVERIFY(DialogoColumnas::pedirRenombrar(*stock_, origen, nullptr));
            QCOMPARE(stock_->columna(origen.id)->nombre, QString("Procedencia"));
        }
        // eliminar: pide confirmación; diciendo que no, no pasa nada
        {
            bool hecho = false;
            Conductor c([&](QWidget* w) { if (auto* m = qobject_cast<QMessageBox*>(w); m && !hecho) { hecho = true; m->button(QMessageBox::No)->click(); } });
            QVERIFY(!DialogoColumnas::pedirEliminar(*stock_, origen, nullptr));
            QVERIFY(stock_->columna(origen.id).has_value());
        }
        {
            bool hecho = false;
            Conductor c([&](QWidget* w) { if (auto* m = qobject_cast<QMessageBox*>(w); m && !hecho) { hecho = true; m->button(QMessageBox::Yes)->click(); } });
            QVERIFY(DialogoColumnas::pedirEliminar(*stock_, origen, nullptr));
            QVERIFY(!stock_->columna(origen.id).has_value());
        }
        // una esencial: lo explica y no la elimina
        {
            int avisos = 0;
            Conductor c([&](QWidget* w) { if (qobject_cast<QMessageBox*>(w)) { ++avisos; cerrarCualquierMensaje(w); } });
            QVERIFY(!DialogoColumnas::pedirEliminar(*stock_, *stock_->columnaPorClave("nombre"), nullptr));
            QCOMPARE(avisos, 1);
            QVERIFY(stock_->columnaActiva(CLAVE_NOMBRE));
        }
    }

    // ---------------------------------------------------------------- copiar y pegar con columnas propias
    void copiarYPegarIncluyenLasColumnasPropias()
    {
        const qint64 marca = stock_->agregarColumna("Marca", TipoColumna::Texto).id;
        const qint64 peso = stock_->agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        const QString uMarca = stock_->columna(marca)->uuid, uPeso = stock_->columna(peso)->uuid;
        Producto p = *stock_->obtener(id(2));
        p.extra = {{uMarca, "Krocante"}, {uPeso, "2,5"}};
        QVERIFY(stock_->actualizar(p).ok);
        auto w = abrir();
        w->seleccionar({id(2)}, id(2));
        w->copiar();
        const QMimeData* datos = QApplication::clipboard()->mimeData();
        const QStringList filas = datos->text().split('\n', Qt::SkipEmptyParts);
        QVERIFY(filas.first().endsWith("\tMarca\tPeso (kg)"));                           // los títulos de las propias van al final
        QVERIFY2(filas.at(1).endsWith("\tKrocante\t2,5"), qPrintable(filas.at(1)));
        bool hecho = false;
        Conductor c([&](QWidget* ventana) {
            auto* m = qobject_cast<QMessageBox*>(ventana);
            if (!m || hecho) return;
            hecho = true;
            m->button(QMessageBox::Yes)->click();
        });
        w->pegar();
        QVERIFY(hecho);
        QCOMPARE(w->cantidadDeFilas(), N + 1);
        int copias = 0;
        for (const Producto& q : stock_->listar("Producto 002")) {
            if (q.id == id(2)) continue;
            ++copias;
            QCOMPARE(q.extra.value(uMarca), QString("Krocante"));                       // la copia trae lo cargado en las columnas propias
            QCOMPARE(q.extra.value(uPeso), QString("2.5"));
        }
        QCOMPARE(copias, 1);
    }

    // ---------------------------------------------------------------- sincronización con el celular
    void laVentanaSincronizaConUnCelularYSeActualizaSola()
    {
        ajustes_->setValue("sinc/puerto", 0);                                           // cualquier puerto libre (no choca con el programa real)
        auto w = abrir();
        QString error;
        QVERIFY2(DialogoSincronizacion::activar(w->servidor(), true, ajustes_.get(), &error), qPrintable(error));
        QVERIFY(ajustes_->value("sinc/activa").toBool());

        Stock cel(":memory:");
        Producto nuevo;
        nuevo.nombre = "Cargado en el celular";
        nuevo.cantidad = 7;
        QVERIFY(cel.crear(nuevo).ok);
        const qint64 marcaCel = cel.agregarColumna("Marca", TipoColumna::Texto).id;
        Q_UNUSED(marcaCel);
        ClienteSinc cliente(cel);
        const QString codigo = w->servidor().nuevoCodigo();
        QSignalSpy fin(&cliente, &ClienteSinc::terminado);
        cliente.emparejar("127.0.0.1", w->servidor().puerto(), codigo);
        QVERIFY(fin.wait(15000));
        QVERIFY2(fin.first().at(0).toBool(), qPrintable(fin.first().at(1).toString()));
        QTRY_COMPARE(w->cantidadDeFilas(), N + 1);                                     // la tabla se actualiza sola
        QTRY_VERIFY(titulosDe(*w).contains("Marca"));                                  // y también la estructura
        QCOMPARE(stock_->listar("cargado en el celular").first().cantidad, 7);
        QCOMPARE(cel.listar().size(), N + 1);                                          // y el celular recibió los de la PC

        // apagarla se recuerda
        QVERIFY(DialogoSincronizacion::activar(w->servidor(), false, ajustes_.get()));
        QVERIFY(!w->servidor().activo());
        QVERIFY(!ajustes_->value("sinc/activa").toBool());
    }

    void laVentanaDeSincronizacionMuestraElCodigoYLosCelulares()
    {
        ajustes_->setValue("sinc/puerto", 0);
        auto w = abrir();
        DialogoSincronizacion d(*stock_, w->servidor(), ajustes_.get());
        d.show();
        QVERIFY(!d.findChild<QCheckBox*>("chkActivar")->isChecked());
        QVERIFY(d.findChild<QLabel*>("labelCodigo")->text().isEmpty());
        d.findChild<QPushButton*>("btnEmparejar")->click();                              // activa y muestra el código
        QVERIFY(w->servidor().activo());
        QCOMPARE(d.findChild<QLabel*>("labelCodigo")->text().remove(' ').size(), 6);
        d.findChild<QPushButton*>("btnEmparejar")->click();                              // cancelar el código
        QVERIFY(d.findChild<QLabel*>("labelCodigo")->text().isEmpty());
        QCOMPARE(d.findChild<QListWidget*>("listaPares")->count(), 1);                   // «Ninguno todavía»
        QVERIFY(!d.findChild<QPushButton*>("btnQuitar")->isEnabled());
    }

    // ---------------------------------------------------------------- buscador de la venta (error de la cantidad en 2)
    // Escribe en el buscador como una persona y devuelve el buscador y su lista desplegable
    static QLineEdit* escribirEnBuscador(DialogoOperacion& d, const QString& texto)
    {
        d.show();
        QTest::qWait(30);
        auto* buscador = d.findChild<QLineEdit*>("inputBuscarProducto");
        buscador->setFocus();
        QTest::keyClicks(buscador, texto);
        QTest::qWait(30);
        return buscador;
    }

    void elegirDeLaListaConFlechaYEnterSumaUno()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        auto* buscador = escribirEnBuscador(d, "producto 007");
        auto* lista = buscador->completer()->popup();
        QVERIFY(lista->isVisible());
        QTest::keyClick(lista, Qt::Key_Down);
        QTest::keyClick(lista, Qt::Key_Return);
        QTest::qWait(30);
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().productoId, id(7));
        QCOMPARE(d.lineas().first().cantidad, 1);                         // antes arrancaba en 2
        QVERIFY(buscador->text().isEmpty());
    }

    void elegirLaSegundaOpcionConElMouseAgregaEsa()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        auto* buscador = escribirEnBuscador(d, "producto 01");             // Producto 010 … 019
        auto* lista = buscador->completer()->popup();
        QVERIFY(lista->isVisible());
        const QModelIndex segunda = lista->model()->index(1, 0);
        QVERIFY(segunda.data().toString().startsWith("Producto 011"));
        QTest::mouseClick(lista->viewport(), Qt::LeftButton, {}, lista->visualRect(segunda).center());
        QTest::qWait(30);
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().productoId, id(11));                  // antes entraba otro producto
        QCOMPARE(d.lineas().first().cantidad, 1);
    }

    void elegirElMismoDosVecesSumaDeAUno()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        for (int vez = 0; vez < 2; ++vez) {
            auto* buscador = escribirEnBuscador(d, "producto 007");
            QTest::keyClick(buscador->completer()->popup(), Qt::Key_Down);
            QTest::keyClick(buscador->completer()->popup(), Qt::Key_Return);
            QTest::qWait(30);
        }
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().cantidad, 2);                         // antes llegaba a 4
    }

    void enterSinElegirDeLaListaTambienAgrega()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        d.fijarDatosVenta({"Efectivo", "", 0});
        auto* buscador = escribirEnBuscador(d, "producto 007");
        QTest::keyClick(buscador, Qt::Key_Return);                        // lista abierta pero sin nada marcado
        QTest::qWait(30);
        QVERIFY(d.isVisible());                                           // 2.12.0: el Enter agrega, no confirma la venta
        QVERIFY(d.result() != QDialog::Accepted);
        QCOMPARE(d.cantidadDeLineas(), 1);
        QCOMPARE(d.lineas().first().cantidad, 1);
    }

    void enterConVariosResultadosDejaLaListaAbierta()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {});
        auto* buscador = escribirEnBuscador(d, "producto 01");
        QTest::keyClick(buscador, Qt::Key_Return);
        QTest::qWait(50);
        QCOMPARE(d.cantidadDeLineas(), 0);                                // no adivina cuál
        QVERIFY(buscador->completer()->popup()->isVisible());             // deja elegir de la lista
    }

    // ---------------------------------------------------------------- copiar y pegar renglones
    static void aceptarPegado(QWidget* w)
    {
        if (auto* m = qobject_cast<QMessageBox*>(w)) {
            if (auto* si = m->button(QMessageBox::Yes)) si->click();
            else m->accept();
        }
    }

    void copiarPoneTextoYVersionCompleta()
    {
        auto w = abrir();
        w->seleccionar({id(5), id(3)}, id(3));
        w->copiar();
        const QMimeData* datos = QApplication::clipboard()->mimeData();
        QVERIFY(datos->hasFormat(MIME_PRODUCTOS));
        const QStringList filas = datos->text().trimmed().split('\n');
        QCOMPARE(filas.size(), 3);                                        // títulos + 2 renglones
        QVERIFY(filas[1].contains("Producto 003"));                       // en el orden de la tabla
        QVERIFY(filas[2].contains("Producto 005"));
        QVERIFY(filas[1].contains("500 g: $ 1.030"));
    }

    void pegarLoCopiadoCreaCopiasSinStock()
    {
        Producto conCodigo = *stock_->obtener(id(3));
        conCodigo.codigo = "X-3";
        conCodigo.notas = "nota que solo viaja en la versión completa";
        QVERIFY(stock_->actualizar(conCodigo).ok);
        auto w = abrir();
        w->seleccionar({id(3), id(5)}, id(3));
        w->copiar();
        int preguntas = 0;
        Conductor c([&](QWidget* v) { if (qobject_cast<QMessageBox*>(v)) ++preguntas; aceptarPegado(v); });
        w->pegar();
        QCOMPARE(preguntas, 1);
        const QList<Producto> todos = stock_->listar();
        QCOMPARE(todos.size(), N + 2);
        QList<Producto> copias;
        for (const Producto& p : todos) if (p.id > N) copias << p;
        QCOMPARE(copias.size(), 2);
        for (const Producto& p : copias) {
            QCOMPARE(p.cantidad, 0);                                      // copia nueva: sin stock
            QVERIFY(p.codigo.isEmpty());                                  // el código es único: la copia queda sin código
        }
        const Producto& copia3 = copias[0].nombre == "Producto 003" ? copias[0] : copias[1];
        QCOMPARE(copia3.notas, conCodigo.notas);
        QCOMPARE(copia3.precios.first().precio, 1030.0);
        QCOMPARE(stock_->obtener(id(3))->codigo, QString("X-3"));          // el original no se toca
        QCOMPARE(w->idsSeleccionados().size(), 2);                        // quedan marcadas las copias
        for (qint64 i : w->idsSeleccionados()) QVERIFY(i > N);
    }

    void pegarTextoDeUnaPlanilla()
    {
        auto w = abrir();
        QApplication::clipboard()->setText("Nombre\tCantidad\tPrecios\tCódigo\nChía premium\t5\t100 g: $ 1.600\tC-1\nLino\t\t$ 800\t\n");
        Conductor c(aceptarPegado);
        w->pegar();
        QCOMPARE(stock_->listar().size(), N + 2);
        const auto chia = stock_->listar("chia");
        QCOMPARE(chia.size(), 1);
        QCOMPARE(chia[0].cantidad, 5);                                    // desde una planilla, la cantidad se respeta
        QCOMPARE(chia[0].codigo, QString("C-1"));
        QCOMPARE(chia[0].precios.first().presentacion, QString("100 g"));
    }

    void pegarConCodigoRepetidoLoDejaSinCodigo()
    {
        Producto p = *stock_->obtener(id(0));
        p.codigo = "A1";
        stock_->actualizar(p);
        auto w = abrir();
        QApplication::clipboard()->setText("Código\tNombre\nA1\tOtro producto\n");
        Conductor c(aceptarPegado);
        w->pegar();
        const auto otro = stock_->listar("otro producto");
        QCOMPARE(otro.size(), 1);
        QVERIFY(otro[0].codigo.isEmpty());
        QVERIFY(w->statusBar()->currentMessage().contains("sin código"));
    }

    void cancelarElPegadoNoAgregaNada()
    {
        auto w = abrir();
        QApplication::clipboard()->setText("Nombre\nYerba\n");
        Conductor c([](QWidget* v) { if (auto* m = qobject_cast<QMessageBox*>(v)) m->button(QMessageBox::No)->click(); });
        w->pegar();
        QCOMPARE(stock_->listar().size(), N);
    }

    void pegarSinNadaUtilAvisa()
    {
        auto w = abrir();
        QApplication::clipboard()->setText("Nombre\tCantidad\n\t3\n");     // sin nombre
        int avisos = 0;
        Conductor c([&](QWidget* v) { if (qobject_cast<QMessageBox*>(v)) { ++avisos; cerrarCualquierMensaje(v); } });
        w->pegar();
        QCOMPARE(avisos, 1);
        QCOMPARE(stock_->listar().size(), N);
    }

    void atajosCtrlCYCtrlVEnLaTabla()
    {
        auto w = abrir();
        w->tabla()->setFocus();
        w->seleccionar({id(8)}, id(8));
        QApplication::clipboard()->clear();
        QTest::keyClick(w->tabla(), Qt::Key_C, Qt::ControlModifier);
        QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(MIME_PRODUCTOS));
        QVERIFY(QApplication::clipboard()->text().contains("Producto 008"));
        Conductor c(aceptarPegado);
        QTest::keyClick(w->tabla(), Qt::Key_V, Qt::ControlModifier);
        QTest::qWait(30);
        QCOMPARE(stock_->listar("producto 008").size(), 2);
    }

    void ctrlCEnElBuscadorSigueCopiandoTexto()
    {
        auto w = abrir();
        w->buscador()->setText("yerba");
        w->buscador()->selectAll();
        w->buscador()->setFocus();
        QTest::keyClick(w->buscador(), Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(), QString("yerba"));    // no copia renglones
        QVERIFY(!QApplication::clipboard()->mimeData()->hasFormat(MIME_PRODUCTOS));
    }

    void pegarConservaLaPosicionDeLaLista()
    {
        auto w = abrir();
        w->tabla()->scrollTo(w->tabla()->model()->index(150, 0), QAbstractItemView::PositionAtTop);
        w->seleccionar({id(155)}, id(155));
        w->copiar();
        Conductor c(aceptarPegado);
        w->pegar();
        // la copia se llama igual y queda al lado del original: tiene que verse sin saltar al principio
        const qint64 copia = w->idsSeleccionados().first();
        QVERIFY(copia > N);
        QVERIFY(esVisible(*w, copia));
        QVERIFY(w->tabla()->verticalScrollBar()->value() > 0);
    }

    // ---------------------------------------------------------------- 2.3.0: reportes, avisos y costo
    void compraConCostoYReporte()
    {
        DialogoOperacion compra(TipoOperacion::Compra, stock_->listar(), {id(0)});
        compra.fijarCantidad(0, 4);
        compra.fijarPrecio(0, 600);                               // en la compra, el costo de cada uno
        QCOMPARE(compra.total(), 2400.0);
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Compra, compra.lineas()).ok);
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{id(0), 2, "500 g", 1000}}).ok);

        DialogoReportes r(*stock_, DialogoReportes::Pestana::Reportes);
        r.elegirPeriodo(0);                                        // hoy
        QCOMPARE(r.textoVentas(), formatearPrecio(2000));
        QCOMPARE(r.textoGanancia(), formatearPrecio(2000 - 2 * 600));
    }

    void avisoArribaDeLaTabla()
    {
        auto w = abrir();
        auto* aviso = w->findChild<QLabel*>("labelAvisos");
        QVERIFY(aviso);
        QVERIFY(aviso->isHidden());                                // ninguno tiene mínimo ni vencimiento
        Producto p = *stock_->obtener(id(3));
        p.stockMinimo = 50;
        QVERIFY(stock_->actualizar(p).ok);
        w->refrescar();
        QVERIFY(!aviso->isHidden());
        QVERIFY(aviso->text().contains("poco stock"));
        DialogoReportes r(*stock_, DialogoReportes::Pestana::Avisos);
        QCOMPARE(r.cantidadAvisos(), 1);
    }

    // ---------------------------------------------------------------- 2.10.0: historial, deshacer, lector y datos de la venta
    void elHistorialMuestraYAnulaUnaVenta()
    {
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Compra, {{id(1), 5, QString(), 0}}).ok);
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{id(0), 3, "500 g", 1000}}, {"Efectivo", "Ana", 0}).ok);
        const int antes = stock_->obtener(id(0))->cantidad;
        DialogoHistorial d(*stock_);
        QCOMPARE(d.arbol()->topLevelItemCount(), 2);
        QCOMPARE(d.arbol()->topLevelItem(0)->text(1), QString("Venta"));               // la más nueva arriba
        QCOMPARE(d.arbol()->topLevelItem(0)->text(2), QString("Efectivo"));            // el medio de pago, en su columna
        QVERIFY(d.arbol()->topLevelItem(0)->text(3).contains("Ana"));
        QVERIFY(d.arbol()->topLevelItem(1)->text(2).isEmpty());                       // la compra no lleva
        QCOMPARE(d.arbol()->topLevelItem(0)->childCount(), 1);                        // el detalle
        d.elegirTipo(2);
        QCOMPARE(d.arbol()->topLevelItemCount(), 1);
        d.elegirTipo(0);
        d.fijarFechas(QDate::currentDate().addDays(1), QDate::currentDate().addDays(2));
        QCOMPARE(d.arbol()->topLevelItemCount(), 0);
        d.fijarFechas(QDate::currentDate().addDays(-3), QDate::currentDate());
        QCOMPARE(d.arbol()->topLevelItemCount(), 2);

        d.elegir(0);
        int preguntas = 0;
        Conductor c([&](QWidget* v) {
            auto* m = qobject_cast<QMessageBox*>(v);
            if (!m) return;
            ++preguntas;
            for (QAbstractButton* b : m->buttons()) if (b->text() == "Anular") { b->click(); return; }
        });
        d.anularElegida();
        QCOMPARE(preguntas, 1);
        QVERIFY(d.huboCambios());
        QCOMPARE(stock_->obtener(id(0))->cantidad, antes + 3);                        // volvió al stock
        QVERIFY(d.arbol()->topLevelItem(0)->text(5).startsWith("Anulada"));
        QVERIFY(d.textoResumen().contains("1 anulada"));
        d.elegir(0);
        QVERIFY(!d.findChild<QPushButton*>("btnAnular")->isEnabled());               // ya está anulada
    }

    void eliminarBorraYaYDeshacerLoTraeDeVuelta()
    {
        auto w = abrir();
        const Producto antes = *stock_->obtener(id(3));
        w->seleccionar({id(3)}, id(3));
        w->eliminar();
        QVERIFY(!stock_->obtener(id(3)));                                             // borrado de verdad (le llega al celular)
        QCOMPARE(w->cantidadDeFilas(), N - 1);
        w->deshacerEliminar({antes});
        QCOMPARE(w->cantidadDeFilas(), N);
        QCOMPARE(stock_->obtener(id(3))->cantidad, antes.cantidad);
        QCOMPARE(w->idsSeleccionados(), QList<qint64>{id(3)});
    }

    void unCodigoNuevoDelLectorOfreceCrearElProducto()
    {
        auto w = abrir();
        int preguntas = 0;
        bool creado = false;
        Conductor c([&](QWidget* v) {
            if (auto* m = qobject_cast<QMessageBox*>(v)) {
                ++preguntas;
                for (QAbstractButton* b : m->buttons()) if (b->text() == "Crear producto con este código") { b->click(); return; }
            } else if (auto* d = qobject_cast<DialogoProducto*>(v); d && !creado) {
                creado = true;
                QCOMPARE(d->findChild<QLineEdit*>("inputCodigo")->text(), QString("7791234567890"));
                d->findChild<QLineEdit*>("inputNombre")->setText("Galletitas");
                d->accept();
            }
        });
        w->buscador()->setText("7791234567890");                                      // lo que escribe el lector USB…
        QTest::keyClick(w->buscador(), Qt::Key_Return);                              // …y el Enter
        QCOMPARE(preguntas, 1);
        QVERIFY(creado);
        QCOMPARE(stock_->obtenerPorCodigo("7791234567890")->nombre, QString("Galletitas"));
        QVERIFY(w->buscador()->text().isEmpty());
        // Un código que ya existe (o un texto que encuentra productos) no pregunta nada
        w->buscador()->setText("7791234567890");
        QTest::keyClick(w->buscador(), Qt::Key_Return);
        w->buscador()->setText("1050");
        QTest::keyClick(w->buscador(), Qt::Key_Return);
        QCOMPARE(preguntas, 1);
    }

    void ventaConMedioDePagoClienteYDescuento()
    {
        DialogoOperacion venta(TipoOperacion::Venta, stock_->listar(), {id(0)});
        venta.fijarPrecio(0, 1000);
        venta.fijarCantidad(0, 2);
        venta.fijarDatosVenta({"Débito", "Ana", 300});
        QCOMPARE(venta.total(), 1700.0);
        QCOMPARE(venta.datosVenta().medioPago, QString("Débito"));
        QCOMPARE(venta.datosVenta().cliente, QString("Ana"));
        const ResultadoOperacion r = stock_->registrarOperacion(TipoOperacion::Venta, venta.lineas(), venta.datosVenta());
        QVERIFY(r.ok);
        QCOMPARE(r.total, 1700.0);
        venta.fijarDatosVenta({"", "", 5000});                                       // más que el total: no deja confirmar
        QVERIFY(!venta.findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->isEnabled());
        DialogoOperacion compra(TipoOperacion::Compra, stock_->listar(), {id(0)});
        QVERIFY(compra.findChild<QWidget*>("comboMedioPago")->isHidden());           // la compra no los muestra
        QCOMPARE(compra.datosVenta().descuento, 0.0);
        QVERIFY(compra.findChild<QWidget*>("spinRecargo")->isHidden());
    }

    void ventaConRecargoYPorcentaje()
    {
        DialogoOperacion venta(TipoOperacion::Venta, stock_->listar(), {id(0)});
        venta.fijarPrecio(0, 1000);
        venta.fijarCantidad(0, 2);
        DatosVenta d;
        d.descuento = 10; d.descuentoEnPorcentaje = true;                          // − 200
        d.recargo = 150;                                                             // + 150
        venta.fijarDatosVenta(d);
        QCOMPARE(venta.total(), 1950.0);
        QVERIFY(venta.datosVenta().descuentoEnPorcentaje);
        QVERIFY(!venta.datosVenta().recargoEnPorcentaje);
        QCOMPARE(venta.findChild<QDoubleSpinBox*>("spinDescuento")->suffix(), QString(" %"));
        QVERIFY(venta.findChild<QLabel*>("labelTotal")->text().contains("recargo"));
        const ResultadoOperacion r = stock_->registrarOperacion(TipoOperacion::Venta, venta.lineas(), venta.datosVenta());
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 1950.0);
        // En % el descuento no pasa de 100
        d.descuento = 300;
        venta.fijarDatosVenta(d);
        QCOMPARE(venta.datosVenta().descuento, 100.0);
        // Pasar $ 500 a «en %» no lo deja en 100 % sin avisar (la venta quedaba en $ 0): se vacía
        d.descuento = 500; d.descuentoEnPorcentaje = false;
        venta.fijarDatosVenta(d);
        venta.findChild<QComboBox*>("comboTipoDescuento")->setCurrentIndex(1);
        QCOMPARE(venta.datosVenta().descuento, 0.0);
    }

    // ---------------------------------------------------------------- 2.12.0: pedidos de la tía (27/11 y 30/11)
    void elHistorialEscribeLosDiasEnElIdiomaDelSistemaYMarcaLasVentasSinMedio()
    {
        const QLocale antes;
        QLocale::setDefault(QLocale(QLocale::Spanish, QLocale::Argentina));
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{id(0), 1, QString(), 1000}}).ok);   // sin medio de pago
        DialogoHistorial d(*stock_);
        QLocale::setDefault(antes);
        const QString dia = QLocale(QLocale::Spanish, QLocale::Argentina).toString(QDate::currentDate(), "ddd");
        QVERIFY2(d.arbol()->topLevelItem(0)->text(0).startsWith(dia), qPrintable(d.arbol()->topLevelItem(0)->text(0)));
        QCOMPARE(d.arbol()->topLevelItem(0)->text(2), QString("Sin indicar"));
    }

    void confirmarUnaVentaSinMedioDePagoLoRecuerda()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {id(0)});
        QString boton = "Elegirlo";
        int avisos = 0;
        Conductor c([&](QWidget* w) {
            auto* m = qobject_cast<QMessageBox*>(w);
            if (!m) return;
            ++avisos;
            for (QAbstractButton* b : m->buttons()) if (b->text() == boton) { b->click(); return; }
        });
        d.accept();                                                                  // «Elegirlo»: vuelve a la venta
        QCOMPARE(avisos, 1);
        QVERIFY(d.result() != QDialog::Accepted);
        boton = "Confirmar sin medio de pago";
        d.accept();                                                                  // sigue siendo opcional
        QCOMPARE(avisos, 2);
        QVERIFY(d.result() == QDialog::Accepted);
        DialogoOperacion conMedio(TipoOperacion::Venta, stock_->listar(), {id(0)});
        conMedio.fijarDatosVenta({"Transferencia", "", 0});
        conMedio.accept();                                                           // con medio de pago no pregunta
        QCOMPARE(avisos, 2);
        QVERIFY(conMedio.result() == QDialog::Accepted);
        DialogoOperacion compra(TipoOperacion::Compra, stock_->listar(), {id(0)});
        compra.accept();                                                             // la compra tampoco
        QCOMPARE(avisos, 2);
        QVERIFY(compra.result() == QDialog::Accepted);
    }

    void lasNotasDelProductoSeVenEnLaVenta()
    {
        Producto p = *stock_->obtener(id(0));
        p.notas = "En consignación";
        QVERIFY(stock_->actualizar(p).ok);
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {id(0)});
        auto* tabla = d.findChild<QTableWidget*>("tablaLineas");
        for (int c = 0; c < tabla->columnCount(); ++c) {                             // en todo el renglón
            QWidget* w = tabla->cellWidget(0, c);
            QVERIFY2((w ? w->toolTip() : tabla->item(0, c)->toolTip()).contains("En consignación"), qPrintable(QString::number(c)));
        }
    }

    // 2.14.0: vender y cobrar después
    void laVentaPendientePideElClienteYNoElMedioDePago()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {id(0)});
        d.ofrecerClientes({"Juana Pérez"});
        QStringList avisos;
        Conductor c([&](QWidget* w) {
            if (auto* m = qobject_cast<QMessageBox*>(w)) { avisos << m->text(); m->accept(); }
        });
        auto* medio = d.findChild<QComboBox*>("comboMedioPago");
        d.fijarDatosVenta({"Efectivo", "", 0});
        auto* pendiente = d.findChild<QCheckBox*>("checkPendiente");
        pendiente->setChecked(true);
        QVERIFY(!medio->isEnabled());
        QVERIFY(medio->currentText().isEmpty());
        QVERIFY(d.datosVenta().pendiente);
        d.accept();
        QCOMPARE(avisos.size(), 1);
        QVERIFY(avisos.first().contains("cliente"));
        QVERIFY(d.result() != QDialog::Accepted);
        d.findChild<QLineEdit*>("inputCliente")->setText("Juana Pérez");
        pendiente->setChecked(false);                                                // se arrepiente: vuelve a ser común
        QVERIFY(medio->isEnabled());
        pendiente->setChecked(true);
        d.accept();
        QCOMPARE(avisos.size(), 1);                                                  // sin preguntar el medio de pago
        QVERIFY(d.result() == QDialog::Accepted);
        DialogoOperacion compra(TipoOperacion::Compra, stock_->listar(), {id(0)});
        QVERIFY(compra.findChild<QCheckBox*>("checkPendiente")->isHidden());
    }

    void pendientesPorClienteSeCobranYSeAnulan()
    {
        const auto fiar = [this](int n, int cantidad, const QString& cliente) {
            DatosVenta d;
            d.pendiente = true;
            d.cliente = cliente;
            QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{id(n), cantidad, "500 g", 1000}}, d).ok);
        };
        fiar(0, 1, "Juana Pérez");
        fiar(1, 2, "juana perez");
        fiar(2, 1, "Beto");
        const QDate hoy = QDate::currentDate();
        auto w = abrir();
        const auto textoBoton = [&w] {
            for (const QToolButton* b : w->findChildren<QToolButton*>()) if (b->text().startsWith("Pendientes")) return b->text();
            return QString();
        };
        QCOMPARE(textoBoton(), QString("Pendientes (3)"));

        DialogoHistorial h(*stock_);
        QCOMPARE(h.arbol()->topLevelItem(0)->text(5), QString("Pendiente de cobro"));
        QVERIFY(h.textoResumen().startsWith("0 ventas por"));
        QVERIFY(h.textoResumen().contains("3 sin cobrar"));

        DialogoPendientes d(*stock_);
        QCOMPARE(d.arbol()->topLevelItemCount(), 2);                                 // Beto y Juana, aunque la escribió distinto
        QCOMPARE(d.arbol()->topLevelItem(0)->text(0), QString("Beto"));
        QCOMPARE(d.arbol()->topLevelItem(1)->childCount(), 2);
        QCOMPARE(d.arbol()->topLevelItem(1)->text(2), formatearPrecio(3000));
        QVERIFY(d.textoResumen().contains(formatearPrecio(4000)));
        auto* cobrar = d.findChild<QPushButton*>("btnCobrar");
        auto* anular = d.findChild<QPushButton*>("btnAnular");
        QVERIFY(!cobrar->isEnabled() && !anular->isEnabled());
        d.elegir(1);
        QVERIFY(cobrar->isEnabled() && !anular->isEnabled());                        // anular, de a una

        QString medio = "";
        int preguntas = 0;
        Conductor c([&](QWidget* v) {
            if (auto* m = qobject_cast<QMessageBox*>(v)) {
                for (QAbstractButton* b : m->buttons()) if (b->text() == "Anular") { b->click(); return; }
            }
            if (v->objectName() != "dialogoCobrar") return;
            ++preguntas;
            auto* botones = v->findChild<QDialogButtonBox*>();
            auto* ok = botones->button(QDialogButtonBox::Ok);
            v->findChild<QComboBox*>("comboMedioCobro")->setCurrentText(medio);
            if (medio.isEmpty()) { QVERIFY(!ok->isEnabled()); botones->button(QDialogButtonBox::Cancel)->click(); }
            else ok->click();
        });
        d.cobrarElegidas();                                                          // cancelar no cobra
        QCOMPARE(preguntas, 1);
        QVERIFY(!d.huboCambios());
        QCOMPARE(stock_->pendientesDeCobro().size(), 3);
        medio = "Transferencia";
        d.elegir(1);
        d.cobrarElegidas();                                                          // las dos de Juana juntas
        QVERIFY(d.huboCambios());
        QCOMPARE(d.arbol()->topLevelItemCount(), 1);
        QCOMPARE(stock_->reporte(hoy, hoy).ventas, 3000.0);

        const int antes = stock_->obtener(id(2))->cantidad;
        d.elegir(0, 0);
        QVERIFY(anular->isEnabled());
        d.show();                                                                    // Enter cobra, nunca anula
        medio.clear();
        const int preguntasAntes = preguntas;
        QTest::keyClick(d.arbol(), Qt::Key_Return);
        QCOMPARE(preguntas, preguntasAntes + 1);
        QCOMPARE(stock_->obtener(id(2))->cantidad, antes);
        QCOMPARE(d.arbol()->topLevelItemCount(), 1);
        d.anularElegida();                                                           // Beto devolvió
        QCOMPARE(stock_->obtener(id(2))->cantidad, antes + 1);
        QCOMPARE(d.arbol()->topLevelItemCount(), 0);
        QVERIFY(d.textoResumen().startsWith("No hay ventas pendientes"));
        w->refrescar();
        QCOMPARE(textoBoton(), QString("Pendientes"));
        DialogoHistorial despues(*stock_);
        QVERIFY(despues.textoResumen().startsWith("2 ventas por"));
    }

    // 2.15.0: ver cada producto, cobrar uno solo y sumar un recargo
    void pendientesSeCobraUnSoloProductoConRecargo()
    {
        const auto fiar = [this](const QList<LineaOperacion>& lineas, const QString& cliente) {
            DatosVenta d;
            d.pendiente = true;
            d.cliente = cliente;
            QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, lineas, d).ok);
        };
        fiar({{id(0), 2, "500 g", 1000}, {id(1), 1, QString(), 3000}, {id(2), 1, QString(), 500}}, "Juana");
        fiar({{id(1), 1, QString(), 3000}}, "Beto");
        DialogoPendientes d(*stock_);
        QTreeWidgetItem* venta = d.arbol()->topLevelItem(1)->child(0);
        QCOMPARE(venta->childCount(), 3);                                            // un renglón por producto, a la vista
        QVERIFY(venta->isExpanded());
        QVERIFY(venta->child(0)->text(1).contains("500 g") && venta->child(0)->text(1).contains("2 × " + formatearPrecio(1000)));
        QCOMPARE(venta->child(1)->text(2), formatearPrecio(3000));

        auto* cobrar = d.findChild<QPushButton*>("btnCobrar");
        auto* anular = d.findChild<QPushButton*>("btnAnular");
        d.elegir(1, 0, 1);
        QCOMPARE(cobrar->text(), QString("Cobrar solo este producto…"));
        QVERIFY(cobrar->isEnabled() && !anular->isEnabled());                        // anular es para toda la venta
        d.arbol()->topLevelItem(0)->child(0)->child(0)->setSelected(true);           // de dos clientes a la vez, no
        QVERIFY(!cobrar->isEnabled());
        d.elegir(0, 0, 0);                                                           // el único que llevó: es la venta entera
        QVERIFY(cobrar->isEnabled() && anular->isEnabled());
        // Con el cliente elegido (así queda después de cobrar), sumar productos con Ctrl cobra solo esos
        d.elegir(1);
        venta->child(0)->setSelected(true);
        QCOMPARE(cobrar->text(), QString("Cobrar solo este producto…"));
        venta->child(2)->setSelected(true);
        QCOMPARE(cobrar->text(), QString("Cobrar lo elegido…"));
        QVERIFY(!anular->isEnabled());

        QString pregunta, total;
        double recargo = 10;
        Conductor c([&](QWidget* v) {
            if (v->objectName() != "dialogoCobrar") return;
            pregunta = v->findChild<QLabel*>()->text();
            auto* tipo = v->findChild<QComboBox*>("comboTipoRecargoCobro");
            auto* spin = v->findChild<QDoubleSpinBox*>("spinRecargoCobro");
            spin->setValue(99);
            tipo->setCurrentIndex(1);
            QCOMPARE(spin->value(), 0.0);                                            // al cambiar de % a pesos se vacía
            tipo->setCurrentIndex(0);
            spin->setValue(recargo);
            total = v->findChild<QLabel*>("labelTotalCobro")->text();
            v->findChild<QComboBox*>("comboMedioCobro")->setCurrentText("Crédito");
            v->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        d.elegir(1, 0, 1);
        d.cobrarElegidas();
        QVERIFY2(pregunta.contains("El resto queda pendiente"), qPrintable(pregunta));
        QVERIFY2(total.contains(formatearPrecio(3300)), qPrintable(total));
        const QDate hoy = QDate::currentDate();
        QCOMPARE(stock_->reporte(hoy, hoy).ventas, 3300.0);
        QCOMPARE(d.arbol()->topLevelItem(1)->child(0)->childCount(), 2);             // quedan los otros dos
        QCOMPARE(d.arbol()->topLevelItem(1)->text(2), formatearPrecio(2500));

        DialogoHistorial h(*stock_);
        QStringList estados;
        for (int i = 0; i < h.arbol()->topLevelItemCount(); ++i) estados << h.arbol()->topLevelItem(i)->text(5);
        QCOMPARE(estados.filter("Dividida al cobrar").size(), 1);
        QVERIFY(!h.textoResumen().contains("anulada"));                              // no fue una devolución
        recargo = 0;
        d.elegir(1);
        d.cobrarElegidas();
        QCOMPARE(stock_->reporte(hoy, hoy).ventas, 5800.0);
        QCOMPARE(d.arbol()->topLevelItemCount(), 1);
    }

    void laVentaNoTieneVencimientoPeroAvisaEnElNombre()
    {
        const auto conVencimiento = [this](int n, int dias) {
            Producto p = *stock_->obtener(id(n));
            p.vencimiento = QDate::currentDate().addDays(dias).toString(Qt::ISODate);
            QVERIFY(stock_->actualizar(p).ok);
        };
        conVencimiento(0, -3);
        conVencimiento(1, 2);
        conVencimiento(2, 900);
        const QList<qint64> ids{id(0), id(1), id(2), id(3)};
        DialogoOperacion venta(TipoOperacion::Venta, stock_->listar(), ids);
        auto* tabla = venta.findChild<QTableWidget*>("tablaLineas");
        QVERIFY(tabla->isColumnHidden(2));
        QCOMPARE(tabla->item(0, 0)->text(), QString("¡Vencido! Producto 000"));
        QCOMPARE(tabla->item(1, 0)->text(),
                 QString("(vence %1) Producto 001").arg(QDate::currentDate().addDays(2).toString("dd/MM")));
        QVERIFY(tabla->item(0, 0)->toolTip().startsWith("Venció el " + QDate::currentDate().addDays(-3).toString("dd/MM/yyyy")));
        QCOMPARE(tabla->item(2, 0)->text(), QString("Producto 002"));                // falta mucho: no se avisa
        QCOMPARE(tabla->item(3, 0)->text(), QString("Producto 003"));                // sin vencimiento
        QVERIFY(tabla->item(0, 0)->foreground().style() != Qt::NoBrush);             // y el color queda después de recalcular
        QVERIFY(tabla->item(1, 0)->foreground().color() != tabla->item(0, 0)->foreground().color());
        QVERIFY(tabla->item(2, 0)->foreground().style() == Qt::NoBrush);
        QCOMPARE(venta.lineas().first().productoId, id(0));

        DialogoOperacion compra(TipoOperacion::Compra, stock_->listar(), ids);       // en la compra sigue igual
        auto* deCompra = compra.findChild<QTableWidget*>("tablaLineas");
        QCOMPARE(venta.size(), compra.size());                                       // más lugar para el nombre, misma ventana
        venta.show();
        QTest::qWait(30);
        QVERIFY2(tabla->columnWidth(0) >= 440, qPrintable(QString::number(tabla->columnWidth(0))));
        QVERIFY(!deCompra->isColumnHidden(2));
        QCOMPARE(deCompra->item(0, 0)->text(), QString("Producto 000"));
    }

    void lasNotasSeVenEnTodaLaFila()
    {
        Producto p = *stock_->obtener(id(0));
        p.notas = "Para armar";
        p.vencimiento = QDate::currentDate().addDays(-3).toString(Qt::ISODate);
        QVERIFY(stock_->actualizar(p).ok);
        auto w = abrir();
        const auto* modelo = w->tabla()->model();
        const int fila = w->filaDe(id(0));
        int avisos = 0;
        for (int c = 0; c < modelo->columnCount(); ++c) {
            const QString ayuda = modelo->index(fila, c).data(Qt::ToolTipRole).toString();
            QVERIFY2(ayuda.contains("Para armar"), qPrintable(ayuda));
            if (ayuda.contains("Vencido hace 3 días")) ++avisos;                     // el aviso de vencimiento sigue estando
        }
        QCOMPARE(avisos, 1);
        QVERIFY(modelo->index(w->filaDe(id(1)), 0).data(Qt::ToolTipRole).toString().isEmpty());
        // Y se muestra de verdad al dejar el mouse quieto sobre una columna que no es el nombre
        const QPoint punto = w->tabla()->visualRect(modelo->index(fila, 3)).center();
        QHelpEvent mouse(QEvent::ToolTip, punto, w->tabla()->viewport()->mapToGlobal(punto));
        QApplication::sendEvent(w->tabla()->viewport(), &mouse);
        QVERIFY(QToolTip::text().contains("Para armar"));
        QToolTip::hideText();
    }

    void elPrecioDeLaVentaSeEscribeSinFlechitas()
    {
        DialogoOperacion d(TipoOperacion::Venta, stock_->listar(), {id(0)});
        QDoubleSpinBox* precio = nullptr;
        for (auto* s : d.findChild<QTableWidget*>("tablaLineas")->findChildren<QDoubleSpinBox*>()) precio = s;
        QVERIFY(precio);
        QCOMPARE(precio->buttonSymbols(), QAbstractSpinBox::NoButtons);
        precio->selectAll();
        QTest::keyClicks(precio, "1500");                                            // se sigue pudiendo cambiar
        QCOMPARE(precio->value(), 1500.0);
    }

    // 2.16.0: el pedido de cada proveedor, para copiar
    void queComprarPorProveedor()
    {
        const auto poner = [this](int n, const QString& proveedor, int minimo) {
            Producto p = *stock_->obtener(id(n));
            p.proveedor = proveedor;
            p.stockMinimo = minimo;
            QVERIFY(stock_->actualizar(p).ok);
        };
        {
            DialogoCompras d(*stock_, ajustes_.get());
            QCOMPARE(d.proveedores()->count(), 0);
            QVERIFY(d.textoResumen().contains("no hace falta pedir nada") && d.textoResumen().contains("2 semanas"));
            QVERIFY(!d.findChild<QPushButton*>("btnCopiar")->isEnabled());
        }
        poner(0, "Titán", 11);                                                       // hay 10: pide 2
        poner(1, "Titán", 0);
        poner(2, "", 12);                                                            // hay 12: pide 1
        QVERIFY(stock_->registrarOperacion(TipoOperacion::Venta, {{id(1), 11, QString(), 100}}).ok);   // se llevaron todo: pide 11
        QCOMPARE(stock_->queComprar(2).size(), 3);

        // Se abre con el botón de arriba
        auto w = abrir();
        QToolButton* boton = nullptr;
        for (QToolButton* b : w->findChildren<QToolButton*>()) if (b->text() == "Qué comprar") boton = b;
        QVERIFY(boton);
        bool abierto = false;
        {
            Conductor c([&](QWidget* v) { if (auto* d = qobject_cast<DialogoCompras*>(v)) { abierto = true; d->reject(); } });
            boton->click();
        }
        QVERIFY(abierto);

        DialogoCompras d(*stock_, ajustes_.get());
        d.show();
        auto* copiar = d.findChild<QPushButton*>("btnCopiar");
        auto* estado = d.findChild<QLabel*>("labelEstado");
        auto* tabla = d.findChild<QTableWidget*>("tablaProductos");
        QCOMPARE(d.proveedores()->count(), 2);
        QCOMPARE(d.proveedores()->item(0)->text(), QString("Titán (2)"));
        QCOMPARE(d.proveedores()->item(1)->text(), QString("Sin proveedor (1)"));
        QCOMPARE(tabla->item(0, 2)->text(), QString("10 (mín. 11)"));
        QCOMPARE(tabla->item(1, 1)->text(), QString("6 por semana"));                // 11 en 14 días
        QCOMPARE(d.spinPedir(0)->value(), 2);
        QCOMPARE(d.spinPedir(1)->value(), 11);

        d.spinPedir(1)->setValue(24);                                                // un cajón
        copiar->click();
        QCOMPARE(QApplication::clipboard()->text(), QString("Hola, te paso el pedido:\n• 2 × Producto 000\n• 24 × Producto 001"));
        QVERIFY(estado->text().contains("WhatsApp") && !d.proveedores()->item(0)->icon().isNull());
        d.proveedores()->setCurrentRow(1);
        QCOMPARE(tabla->rowCount(), 1);
        QVERIFY(estado->text().isEmpty());
        d.spinPedir(0)->setValue(0);                                                 // esto no: no queda nada para copiar
        QCOMPARE(d.proveedores()->item(1)->text(), QString("Sin proveedor (0)"));
        QVERIFY(!copiar->isEnabled());
        auto* campo = d.spinPedir(0)->findChild<QLineEdit*>();
        QTest::mouseClick(campo, Qt::LeftButton, {}, QPoint(campo->width() - 4, campo->height() / 2));
        QTest::keyClicks(campo, "24");                                               // con un clic se escribe encima del 0
        QCOMPARE(d.spinPedir(0)->value(), 24);
        QVERIFY(copiar->isEnabled());
        d.proveedores()->setCurrentRow(0);
        QCOMPARE(d.spinPedir(1)->value(), 24);                                       // lo corregido queda
        d.spinPedir(0)->setValue(3);
        QVERIFY(estado->text().isEmpty() && d.proveedores()->item(0)->icon().isNull());   // lo copiado ya no es esto

        // La rueda no cambia una cantidad sin querer
        ruedaAbajo(d.spinPedir(0));
        QCOMPARE(d.spinPedir(0)->value(), 3);

        // Para más tiempo: vuelve a hacer la cuenta, respeta lo corregido y lo recuerda
        auto* semanas = d.findChild<QComboBox*>("comboSemanas");
        QCOMPARE(semanas->currentText(), QString("2 semanas"));
        semanas->setCurrentIndex(semanas->findText("1 mes"));
        QCOMPARE(d.proveedores()->currentRow(), 0);
        QCOMPARE(d.spinPedir(1)->value(), 24);
        DialogoCompras otra(*stock_, ajustes_.get());
        QCOMPARE(otra.findChild<QComboBox*>("comboSemanas")->currentText(), QString("1 mes"));
        QCOMPARE(otra.spinPedir(1)->value(), 22);
    }

    void cierreDeCaja()
    {
        const auto vender = [&](double precio, const QString& medio) {
            DatosVenta d;
            d.medioPago = medio;
            const auto r = stock_->registrarOperacion(TipoOperacion::Venta, {{id(0), 1, QString(), precio}}, d);
            QVERIFY2(r.ok, qPrintable(r.error));
        };
        // Se abre con el botón de arriba
        auto w = abrir();
        QToolButton* boton = nullptr;
        for (QToolButton* b : w->findChildren<QToolButton*>()) if (b->text().startsWith("Cierre de caja")) boton = b;
        QVERIFY(boton);
        bool abierto = false;
        {
            Conductor c([&](QWidget* v) { if (auto* d = qobject_cast<DialogoCaja*>(v)) { abierto = true; d->reject(); } });
            boton->click();
        }
        QVERIFY(abierto);

        vender(20000, "Efectivo");
        vender(4500.5, "Efectivo");
        vender(9000, "Débito");
        vender(100, "");
        DialogoCaja d(*stock_);
        d.show();
        QVERIFY(d.minimumSizeHint().width() < 1366 && d.minimumSizeHint().height() < 768 - 90);
        const auto campo = [&d](const char* n) { return d.findChild<QLineEdit*>(n); };
        const auto texto = [&d](const char* n) { return d.findChild<QLabel*>(n)->text(); };
        const auto escribir = [&](const char* n, const QString& t) {         // viniendo de otro campo, con un clic al final
            QLineEdit* c = campo(n);
            campo("editNota")->setFocus();
            QTest::mouseClick(c, Qt::LeftButton, {}, QPoint(c->width() - 4, c->height() / 2));
            QCoreApplication::processEvents();
            QTest::keyClicks(c, t);
        };
        auto* cerrar = d.findChild<QPushButton*>("btnCerrarCaja");
        auto* desde = d.findChild<QComboBox*>("comboDesde");
        QCOMPARE(desde->count(), 1);                                                 // sin cierres: lo de hoy
        QCOMPARE(d.tabla()->rowCount(), 0);
        QCOMPARE(texto("labelCobradoTexto"), QString("Se cobró en efectivo (2 ventas)"));
        QCOMPARE(texto("labelEsperado"), formatearPrecio(24500.5));
        QVERIFY(texto("labelAviso").contains("1 venta sin medio de pago"));
        QVERIFY(d.findChild<QLabel*>("labelDevuelto")->isHidden());
        QVERIFY(!cerrar->isEnabled());                                               // falta contar

        escribir("editInicial", "5000");
        escribir("editSalidas", "1500,50");
        QCOMPARE(campo("editInicial")->text(), formatearPrecio(5000));               // al salir del campo queda con formato
        QCOMPARE(texto("labelEsperado"), formatearPrecio(28000));
        escribir("editContado", "0");
        QVERIFY(cerrar->isEnabled());                                                // no hay nada: también vale
        QCOMPARE(texto("labelDiferencia"), QString("Faltan $ 28.000"));
        QTest::keyClick(campo("editContado"), Qt::Key_Backspace);
        QVERIFY(!cerrar->isEnabled() && texto("labelDiferencia").isEmpty());
        QTest::keyClicks(campo("editContado"), "27.900");
        QCOMPARE(texto("labelDiferencia"), QString("Faltan $ 100"));
        QCOMPARE(campo("editQueda")->text(), formatearPrecio(5000));                 // si no la tocan, lo mismo que al empezar
        QTest::keyClick(campo("editContado"), Qt::Key_Return);                       // Enter no cierra nada
        QVERIFY(d.isVisible() && stock_->cierresDeCaja().isEmpty());
        escribir("editQueda", "90000");
        QVERIFY(!cerrar->isEnabled() && texto("labelDiferencia").contains("No puede quedar"));
        escribir("editQueda", "3x");
        QVERIFY(!cerrar->isEnabled() && texto("labelDiferencia").contains("mal escrito"));
        escribir("editQueda", "3000");
        campo("editNota")->setText("Pagué la luz");
        QVERIFY(cerrar->isEnabled());

        // Llega una venta del celular mientras cuenta: no cierra con una cuenta vieja
        vender(100, "Efectivo");
        int avisos = 0;
        {
            Conductor c([&](QWidget* v) { if (auto* m = qobject_cast<QMessageBox*>(v)) { ++avisos; m->accept(); } });
            cerrar->click();
        }
        QCOMPARE(avisos, 1);
        QVERIFY(stock_->cierresDeCaja().isEmpty());
        QCOMPARE(texto("labelDiferencia"), QString("Faltan $ 200"));
        cerrar->click();
        QCOMPARE(stock_->cierresDeCaja().size(), 1);
        const CierreCaja g = stock_->cierresDeCaja().first();
        QCOMPARE(g.contado, 27900.0);
        QCOMPARE(g.queda, 3000.0);
        QCOMPARE(g.salidas, 1500.5);
        QCOMPARE(g.nota, QString("Pagué la luz"));
        QCOMPARE(d.tabla()->rowCount(), 1);
        QVERIFY(texto("labelDiferencia").startsWith("Caja cerrada. Faltan"));
        QVERIFY(texto("labelDetalle").contains("Quedó en la caja " + formatearPrecio(3000)) && texto("labelDetalle").endsWith("Pagué la luz"));
        // Queda listo para el próximo: empieza con lo que se dejó
        QCOMPARE(campo("editInicial")->text(), formatearPrecio(3000));
        QVERIFY(campo("editContado")->text().isEmpty() && !cerrar->isEnabled());
        QCOMPARE(desde->count(), 1);                                                 // ya se cerró hoy: solo desde ahí
        QVERIFY(desde->currentText().startsWith("Desde el último cierre"));

        // Cierran en el celular con esta ventana abierta: no se repite el período, se vuelve a cargar
        escribir("editContado", "3000");
        CierreCaja otro;
        otro.desde = g.fecha;
        otro.fecha = QDateTime::currentDateTime().addSecs(1).toString(Qt::ISODate);
        otro.inicial = 3000;
        otro.contado = 3000;
        otro.queda = 1000;
        const Resultado delCelular = stock_->cerrarCaja(otro);
        QVERIFY(delCelular.ok);
        avisos = 0;
        {
            Conductor c([&](QWidget* v) { if (auto* m = qobject_cast<QMessageBox*>(v)) { ++avisos; m->accept(); } });
            cerrar->click();
        }
        QCOMPARE(avisos, 1);
        QCOMPARE(stock_->cierresDeCaja().size(), 2);
        QCOMPARE(d.tabla()->rowCount(), 2);
        QCOMPARE(campo("editInicial")->text(), formatearPrecio(1000));
        QVERIFY(stock_->borrarCierre(delCelular.id).ok);
        escribir("editContado", "1000");
        {
            Conductor c([&](QWidget* v) { if (auto* m = qobject_cast<QMessageBox*>(v)) { ++avisos; m->accept(); } });
            cerrar->click();                                                         // y si lo borraron, también
        }
        QCOMPARE(avisos, 2);
        QCOMPARE(d.tabla()->rowCount(), 1);
        d.elegir(0);

        // Borrar pregunta, y con Cancelar no borra
        auto* borrar = d.findChild<QPushButton*>("btnBorrar");
        QString elegir = "Cancelar";
        Conductor c([&](QWidget* v) {
            if (auto* m = qobject_cast<QMessageBox*>(v))
                for (QAbstractButton* b : m->buttons()) if (b->text() == elegir) { b->click(); return; }
        });
        QVERIFY(borrar->isEnabled());
        borrar->click();
        QCOMPARE(d.tabla()->rowCount(), 1);
        elegir = "Borrar";
        borrar->click();
        QCOMPARE(d.tabla()->rowCount(), 0);
        QVERIFY(stock_->cierresDeCaja().isEmpty() && !borrar->isEnabled());
        QVERIFY(campo("editInicial")->text().isEmpty());
    }

    void rescatarLoQueVence()
    {
        const QDate hoy = QDate::currentDate();
        const auto poner = [&](int i, int faltan, double precio) {
            Producto p = *stock_->obtener(id(i));
            p.vencimiento = hoy.addDays(faltan).toString(Qt::ISODate);
            p.precios = {{"", precio}};
            QVERIFY(stock_->actualizar(p).ok);
            QVERIFY(stock_->fijarCantidad(id(i), 3).ok);
        };
        for (const Producto& p : stock_->listar()) {
            Producto sin = p;
            sin.vencimiento.clear();
            QVERIFY(stock_->actualizar(sin).ok);
        }
        // Se abre desde el menú ☰, y desde los avisos solo si hay algo que venza
        auto w = abrir();
        QAction* accion = w->findChild<QAction*>("actionRescate");
        QVERIFY(accion && w->findChild<QToolButton*>("btnMenu")->menu()->actions().contains(accion));
        int abiertos = 0;
        {
            Conductor c([&](QWidget* v) { if (auto* d = qobject_cast<DialogoRescate*>(v)) { ++abiertos; d->reject(); } });
            accion->trigger();
        }
        QCOMPARE(abiertos, 1);
        QVERIFY(DialogoReportes(*stock_, DialogoReportes::Pestana::Avisos).findChild<QPushButton*>("btnRescatar")->isHidden());
        poner(0, 5, 1300);
        poner(1, 45, 2000);
        {
            DialogoReportes avisos(*stock_, DialogoReportes::Pestana::Avisos);
            auto* boton = avisos.findChild<QPushButton*>("btnRescatar");
            QVERIFY(!boton->isHidden());
            Conductor c([&](QWidget* v) { if (auto* d = qobject_cast<DialogoRescate*>(v)) { ++abiertos; d->reject(); } });
            boton->click();
        }
        QCOMPARE(abiertos, 2);

        DialogoRescate d(*stock_);
        d.show();
        QVERIFY(d.minimumSizeHint().width() < 1366 && d.minimumSizeHint().height() < 768 - 90);
        auto* plazo = d.findChild<QComboBox*>("comboPlazo");
        auto* ganancia = d.findChild<QLineEdit*>("editGanancia");
        const auto celda = [&d](int f, int c) { return d.tabla()->item(f, c)->text(); };
        QCOMPARE(d.tabla()->rowCount(), 1);
        QCOMPARE(celda(0, 7), QString("Falta saber el costo"));
        QVERIFY2(d.textoResumen().contains("$\u00A0""3.900 en juego"), qPrintable(d.textoResumen()));
        QVERIFY(d.textoAyuda().startsWith("De 1 producto no se sabe el costo."));
        ganancia->setFocus();
        QTest::keyClicks(ganancia, "30");
        QCOMPARE(stock_->gananciaHabitual(), 30.0);
        QCOMPARE(celda(0, 5), QString("$ 1.000 aprox."));
        QCOMPARE(celda(0, 7), QString("$ 1.000 (23 % menos)"));
        QVERIFY(d.textoResumen().endsWith("Con las ofertas se pueden rescatar $\u00A0""3.000."));
        QTest::keyClick(ganancia, Qt::Key_Return);
        QVERIFY(d.isVisible());
        QTest::keyClicks(ganancia, "x");                                            // mal escrita: avisa y queda la de antes
        QVERIFY(d.textoAyuda().startsWith("Ese porcentaje no se puede"));
        QCOMPARE(stock_->gananciaHabitual(), 30.0);
        plazo->setCurrentIndex(plazo->findText("2 meses"));
        QCOMPARE(d.tabla()->rowCount(), 2);
        QCOMPARE(stock_->obtener(id(0))->precios.first().precio, 1300.0);           // no cambia ningún precio
        QCOMPARE(DialogoRescate(*stock_).findChild<QLineEdit*>("editGanancia")->text(), QString("30"));
    }

    void cambiarPrecios()
    {
        const auto poner = [&](int i, const QString& proveedor, const QString& categoria, QList<Precio> precios) {
            Producto p = *stock_->obtener(id(i));
            p.proveedor = proveedor;
            p.categoria = categoria;
            p.precios = precios;
            QVERIFY(stock_->actualizar(p).ok);
        };
        const int cuantos = int(stock_->listar().size());
        QVERIFY(cuantos >= 3);
        for (int i = 0; i < cuantos; ++i) poner(i, "Luna", "Almacén", {{"", 1000}});
        poner(0, "Sol", "Harinas", {{"500 g", 3200}, {"1 kg", 6000}});
        poner(1, "Sol", "Almacén", {{"", 300}});
        const auto precio = [&](int i, int cual = 0) { return stock_->obtener(id(i))->precios.at(cual).precio; };

        // Se abre desde el menú ☰, y al cerrar la tabla de atrás queda al día
        auto w = abrir();
        QAction* accion = w->findChild<QAction*>("actionPrecios");
        QVERIFY(accion && w->findChild<QToolButton*>("btnMenu")->menu()->actions().contains(accion));
        bool abierto = false;
        {
            Conductor c([&](QWidget* v) { if (auto* d = qobject_cast<DialogoPrecios*>(v)) { abierto = true; d->reject(); } });
            accion->trigger();
        }
        QVERIFY(abierto);

        QTemporaryDir dir;
        QSettings ajustes(dir.filePath("a.ini"), QSettings::IniFormat);
        DialogoPrecios d(*stock_, &ajustes);
        d.show();
        QVERIFY(d.minimumSizeHint().width() < 1366 && d.minimumSizeHint().height() < 768 - 90);
        auto* proveedor = d.findChild<QComboBox*>("comboProveedor");
        auto* categoria = d.findChild<QComboBox*>("comboCategoria");
        auto* sentido = d.findChild<QComboBox*>("comboSentido");
        auto* redondeo = d.findChild<QComboBox*>("comboRedondeo");
        auto* porcentaje = d.findChild<QLineEdit*>("editPorcentaje");
        auto* cambiar = d.findChild<QPushButton*>("btnCambiar");
        auto* deshacer = d.findChild<QPushButton*>("btnDeshacer");
        const auto estado = [&d] { return d.findChild<QLabel*>("labelEstado")->text(); };
        const auto celda = [&d](int f, int c) { return d.tabla()->item(f, c)->text(); };
        const auto escribir = [&](const QString& t) { porcentaje->setFocus(); porcentaje->selectAll(); QTest::keyClicks(porcentaje, t); };
        QCOMPARE(d.tabla()->rowCount(), cuantos + 1);                                // un renglón por precio
        QCOMPARE(redondeo->currentData().toInt(), 100);
        QVERIFY(!cambiar->isEnabled() && !deshacer->isEnabled());

        // Las categorías son las del proveedor elegido
        QCOMPARE(categoria->count(), 3);
        proveedor->setCurrentIndex(proveedor->findText("Luna"));
        QCOMPARE(categoria->count(), 2);
        proveedor->setCurrentIndex(proveedor->findText("Sol"));
        QCOMPARE(categoria->count(), 3);
        QCOMPARE(d.tabla()->rowCount(), 3);
        categoria->setCurrentIndex(categoria->findText("Harinas"));
        QCOMPARE(d.tabla()->rowCount(), 2);
        QVERIFY(celda(0, 0).endsWith("· 500 g"));
        categoria->setCurrentIndex(0);

        // El antes y el después, y el que queda igual por el redondeo
        escribir("10");
        int f500 = -1, f300 = -1;
        for (int f = 0; f < 3; ++f) { if (celda(f, 1) == formatearPrecio(3200)) f500 = f; if (celda(f, 1) == formatearPrecio(300)) f300 = f; }
        QVERIFY(f500 >= 0 && f300 >= 0);
        QCOMPARE(celda(f500, 2), formatearPrecio(3500));
        QCOMPARE(celda(f300, 2), QString("Queda igual"));
        QCOMPARE(cambiar->text(), QString("Cambiar 2 precios"));
        QVERIFY(estado().startsWith("Van a cambiar 2 precios. Hay 1 que queda igual"));
        QCOMPARE(precio(0), 3200.0);                                                 // todavía no cambió nada
        redondeo->setCurrentIndex(redondeo->findData(0));
        QCOMPARE(celda(f300, 2), formatearPrecio(330));
        QCOMPARE(ajustes.value("precios/redondeo").toInt(), 0);                      // se acuerda para la próxima
        redondeo->setCurrentIndex(redondeo->findData(100));

        // Lo que no se puede
        escribir("10x");
        QVERIFY(!cambiar->isEnabled() && estado().startsWith("Ese porcentaje no se puede"));
        escribir("100");
        QVERIFY(cambiar->isEnabled());
        sentido->setCurrentIndex(1);
        QVERIFY(!cambiar->isEnabled() && estado().contains("menos de 100"));
        escribir("10");
        QCOMPARE(celda(f500, 2), formatearPrecio(2900));
        sentido->setCurrentIndex(0);

        // Sin la tilde no cambia; el botón marca y desmarca todos
        auto* marcar = d.findChild<QPushButton*>("btnMarcar");
        marcar->click();
        QVERIFY(!cambiar->isEnabled() && marcar->text() == "Marcar todos");
        QCOMPARE(estado(), QString("No hay ningún precio marcado."));
        d.tabla()->item(f300, 0)->setCheckState(Qt::Checked);
        QVERIFY(!cambiar->isEnabled() && estado().startsWith("Con ese redondeo no cambia ninguno"));
        d.tabla()->item(f300, 0)->setCheckState(Qt::Unchecked);
        QCOMPARE(d.tabla()->item(f500, 0)->checkState(), Qt::Unchecked);
        d.tabla()->item(f500, 0)->setCheckState(Qt::Checked);
        QCOMPARE(cambiar->text(), QString("Cambiar 1 precio"));
        QTest::keyClick(porcentaje, Qt::Key_Return);                                 // Enter no cambia ni cierra
        QVERIFY(d.isVisible() && precio(0) == 3200.0);
        cambiar->click();
        QCOMPARE(precio(0), 3500.0);
        QCOMPARE(precio(0, 1), 6000.0);
        QCOMPARE(precio(1), 300.0);
        QVERIFY(d.huboCambios() && deshacer->isEnabled());
        QCOMPARE(estado(), QString("Listo: se cambió 1 precio (10 % más · Sol)."));
        QCOMPARE(celda(f500, 1), formatearPrecio(3500));                             // la lista queda con los nuevos
        QCOMPARE(proveedor->currentText(), QString("Sol"));
        QVERIFY(porcentaje->text().isEmpty() && !cambiar->isEnabled());              // y no se repite sin querer
        QCOMPARE(d.tabla()->item(f300, 0)->checkState(), Qt::Checked);

        // Si el precio cambió mientras miraba (llegó del celular), avisa y muestra el de ahora
        QString elegir, mensaje;
        Conductor c([&](QWidget* v) {
            auto* m = qobject_cast<QMessageBox*>(v);
            if (!m) return;
            mensaje = m->text() + m->informativeText();
            for (QAbstractButton* b : m->buttons()) if (elegir.isEmpty() || b->text() == elegir) { b->click(); return; }
        });
        escribir("10");
        poner(0, "Sol", "Harinas", {{"500 g", 3500}, {"1 kg", 7000}});
        cambiar->click();
        QVERIFY(mensaje.contains("No se cambió ninguno"));
        QCOMPARE(precio(0), 3500.0);
        QCOMPARE(precio(0, 1), 7000.0);
        QCOMPARE(celda(f500 + 1, 1), formatearPrecio(7000));
        QCOMPARE(celda(f500 + 1, 2), formatearPrecio(7700));

        // Deshacer pregunta, y dice cuál fue
        elegir = "Cancelar";
        deshacer->click();
        QVERIFY(mensaje.contains("10 % más · Sol: 1 precio."));
        QCOMPARE(precio(0), 3500.0);
        elegir = "Volver a los de antes";
        deshacer->click();
        QCOMPARE(precio(0), 3200.0);
        QCOMPARE(precio(0, 1), 7000.0);
        QCOMPARE(estado(), QString("Volvió 1 precio al de antes."));
        QVERIFY(!deshacer->isEnabled());

        // Si al recargar el proveedor se escribe distinto o ya no está, el filtro no pasa solo a «todos»
        elegir.clear();
        escribir("10");
        poner(0, "SOL", "Harinas", {{"500 g", 3300}});
        cambiar->click();
        QCOMPARE(proveedor->currentText(), QString("SOL"));
        QCOMPARE(d.tabla()->rowCount(), 2);
        poner(0, "Luna", "Harinas", {{"500 g", 3400}});
        poner(1, "Luna", "Almacén", {{"", 300}});
        cambiar->click();
        QCOMPARE(proveedor->currentText(), QString("SOL"));
        QCOMPARE(d.tabla()->rowCount(), 0);
        QVERIFY(!cambiar->isEnabled());
        QCOMPARE(precio(0), 3400.0);
    }
};

QTEST_MAIN(TstVentana)
#include "tst_ventana.moc"
