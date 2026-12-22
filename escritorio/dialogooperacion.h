#pragma once
#include "modelos.h"
#include <QDialog>
#include <QHash>
#include <memory>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
namespace Ui { class DialogoOperacion; }

/**
 * Ventana de venta o compra (dialogo_operacion.ui).
 *  - Venta: cada producto lleva presentación/precio y cantidad; muestra el subtotal de cada uno y el TOTAL.
 *    La cantidad no puede pasar del stock.
 *    Opcionales: medio de pago, cliente, descuento (se resta del total) y recargo (se suma), los dos en pesos o
 *    en porcentaje del subtotal.
 *    Con «Queda pendiente de cobro» baja el stock pero se cobra después (DialogoPendientes): ahí hace falta el cliente.
 *  - Compra: solo cantidades (suma stock).
 * Los productos se cargan con los que estaban seleccionados en la tabla y se pueden agregar más con el buscador.
 */
class DialogoOperacion : public QDialog
{
    Q_OBJECT
public:
    DialogoOperacion(TipoOperacion tipo, const QList<Producto>& productos, const QList<qint64>& preseleccion,
                     QWidget* parent = nullptr);
    ~DialogoOperacion() override;

    QList<LineaOperacion> lineas() const;
    double total() const;                        // en la venta, ya con el descuento y el recargo
    DatosVenta datosVenta() const;               // medio de pago, cliente, descuento y recargo (vacío en la compra)

    void accept() override;

    // Para las pruebas
    int cantidadDeLineas() const;
    void agregarProducto(qint64 id);             // si ya está, suma 1 a la cantidad
    void fijarCantidad(int fila, int cantidad);
    void fijarPrecio(int fila, double precio);
    void elegirPresentacion(int fila, int indice);
    void agregarDesdeTexto(const QString& texto);
    void fijarDatosVenta(const DatosVenta& d);

    void ofrecerClientes(const QStringList& clientes);   // los que ya compraron, para completar el nombre

protected:
    void keyPressEvent(QKeyEvent* e) override;   // el Enter del buscador no confirma

private:
    int filaDe(qint64 id) const;
    QSpinBox* spinCantidad(int fila) const;
    QDoubleSpinBox* spinPrecio(int fila) const;
    QComboBox* comboPresentacion(int fila) const;
    void quitarLinea();
    void recalcular();
    void alCambiarPendiente(bool pendiente);
    void agregarDesdeBuscador();

    std::unique_ptr<Ui::DialogoOperacion> ui;
    bool venta_ = true;
    bool recienElegido_ = false;      // true entre que se elige de la lista y el Enter que llega después
    QList<Producto> productos_;
    QHash<qint64, int> posicion_;     // id -> índice en productos_
};
