#pragma once
// Cierre de caja (botón de arriba): cuánto efectivo tendría que haber según lo cobrado, cuánto hay y la diferencia. A la
// derecha, los cierres anteriores. Lo que queda en la caja es con lo que empieza el siguiente. La cuenta está en
// Stock::movimientoCaja; la pantalla, en dialogo_caja.ui.
#include "modelos.h"
#include <QDialog>
#include <optional>

class QLineEdit;
class QTableWidget;
class Stock;
namespace Ui { class DialogoCaja; }

class DialogoCaja : public QDialog
{
    Q_OBJECT
public:
    explicit DialogoCaja(Stock& stock, QWidget* parent = nullptr);
    ~DialogoCaja() override;

    // Para las pruebas
    QTableWidget* tabla() const;
    void elegir(int fila);

public slots:
    void cerrarCaja();
    void borrarElegido();                                // pregunta antes

protected:
    bool eventFilter(QObject* objeto, QEvent* evento) override;

private:
    void cargar();                                       // los cierres, desde cuándo contar y lo cobrado hasta ahora
    void contar();                                       // lo cobrado, al elegir desde cuándo
    void actualizar();                                   // las cuentas, al escribir
    static std::optional<double> plata(const QLineEdit* campo);     // vacío = 0; sin valor = no es un número
    const CierreCaja* elegido() const;
    void mostrarElegido();                               // el detalle, abajo de la tabla

    Ui::DialogoCaja* ui;
    Stock& stock_;
    QList<CierreCaja> cierres_;
    MovimientoCaja movimiento_;
    QString hasta_;                                      // hasta cuándo se contó: al cerrar se vuelve a mirar
    bool quedaEscrita_ = false;                          // si no la tocaron, se deja lo mismo que había al empezar
    bool cargando_ = false;
};
