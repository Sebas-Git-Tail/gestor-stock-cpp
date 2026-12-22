#pragma once
// Ventas pendientes de cobro (botón «Pendientes»): los productos ya salieron del stock y falta que los paguen.
// Agrupadas por cliente, con lo que debe cada uno. «Cobrar…» cobra todo lo del cliente o solo la venta elegida; ahí
// empiezan a sumar en los reportes. «Anular…» es para cuando devuelven todo. La pantalla está en dialogo_pendientes.ui.
#include "modelos.h"
#include <QDialog>

class QTreeWidget;
class QTreeWidgetItem;
class Stock;
namespace Ui { class DialogoPendientes; }

class DialogoPendientes : public QDialog
{
    Q_OBJECT
public:
    explicit DialogoPendientes(Stock& stock, QWidget* parent = nullptr);
    ~DialogoPendientes() override;

    bool huboCambios() const { return huboCambios_; }   // se cobró o se anuló algo

    // Para las pruebas
    QTreeWidget* arbol() const;
    void elegir(int cliente, int venta = -1);            // venta -1 = el cliente entero
    QString textoResumen() const;

public slots:
    void cobrarElegidas();                               // pregunta el medio de pago
    void anularElegida();                                // pregunta antes

private:
    void cargar();
    void actualizarBotones();
    QList<qint64> idsElegidos() const;                   // la venta elegida o todas las del cliente
    const Operacion* operacion(qint64 id) const;

    Ui::DialogoPendientes* ui;
    Stock& stock_;
    QList<Operacion> pendientes_;
    bool huboCambios_ = false;
};
