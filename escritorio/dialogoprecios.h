#pragma once
// Cambiar precios (menú ☰): sube o baja un porcentaje los de un proveedor, una categoría o todos. La tabla muestra cómo
// queda cada uno antes de cambiar nada, y se puede sacar la tilde a los que no van. El último cambio hecho en esta PC se
// puede deshacer. La cuenta es precioNuevo (util.h); la pantalla, dialogo_precios.ui.
#include "modelos.h"
#include <QDialog>
#include <QPair>
#include <QSet>
#include <optional>

class QSettings;
class QTableWidget;
class Stock;
namespace Ui { class DialogoPrecios; }

class DialogoPrecios : public QDialog
{
    Q_OBJECT
public:
    DialogoPrecios(Stock& stock, QSettings* ajustes, QWidget* parent = nullptr);
    ~DialogoPrecios() override;

    bool huboCambios() const { return huboCambios_; }
    QTableWidget* tabla() const;                         // para las pruebas

public slots:
    void cambiar();
    void deshacer();                                     // pregunta antes

private:
    void cargar();                                       // los precios de la base y los filtros
    void cargarCategorias(bool conservar);               // solo las del proveedor elegido (conservar: ver llenar)
    void mostrar();                                      // las filas, según los filtros
    void calcular();                                     // la columna «Nuevo», el resumen y los botones
    void marcarTodos();
    std::optional<double> porcentaje() const;            // negativo si baja; 0 = no se escribió; sin valor = mal escrito
    static QPair<qint64, int> clave(const CambioPrecio& p) { return {p.productoId, p.orden}; }

    Ui::DialogoPrecios* ui;
    Stock& stock_;
    QSettings* ajustes_;
    QList<CambioPrecio> precios_;                        // todos
    QList<int> filas_;                                   // qué precio está en cada fila
    QSet<QPair<qint64, int>> sacados_;                   // sin la tilde
    QString aviso_;                                      // qué pasó al cambiar o deshacer, hasta que se escribe otro porcentaje
    bool cargando_ = false;
    bool huboCambios_ = false;
};
