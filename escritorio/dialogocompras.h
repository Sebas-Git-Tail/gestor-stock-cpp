#pragma once
// Qué comprar (botón de arriba): qué conviene pedirle a cada proveedor según lo que se vende y lo que queda (ver
// Stock::queComprar). Las cantidades se pueden corregir y «Copiar pedido» deja el texto listo para pegar en WhatsApp.
// No anota nada: cuando llega la mercadería se carga la compra como siempre. La pantalla está en dialogo_compras.ui.
#include "modelos.h"
#include <QDialog>
#include <QHash>
#include <QSet>

class QListWidget;
class QSettings;
class QSpinBox;
class Stock;
namespace Ui { class DialogoCompras; }

class DialogoCompras : public QDialog
{
    Q_OBJECT
public:
    DialogoCompras(Stock& stock, QSettings* ajustes, QWidget* parent = nullptr);
    ~DialogoCompras() override;

    // Para las pruebas
    QListWidget* proveedores() const;
    QSpinBox* spinPedir(int fila) const;
    QString textoResumen() const;

public slots:
    void copiar();

protected:
    bool eventFilter(QObject* objeto, QEvent* evento) override;

private:
    void cargar();                                       // vuelve a hacer la cuenta (al abrir o al cambiar las semanas)
    void mostrarProveedor();
    void actualizarProveedor(int fila);                  // el número y la tilde de la lista
    void actualizarBoton();
    QString proveedorElegido() const;
    QList<const ProductoAPedir*> productosDe(const QString& proveedor) const;
    int cantidad(const ProductoAPedir& p) const;         // la corregida a mano o, si no, la sugerida

    Ui::DialogoCompras* ui;
    Stock& stock_;
    QSettings* ajustes_;
    QList<ProductoAPedir> productos_;
    QHash<qint64, int> corregidas_;                      // producto -> cantidad escrita a mano
    QSet<QString> copiados_;                             // proveedores con el pedido ya copiado
};
