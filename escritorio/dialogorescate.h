#pragma once
// ☰ → Rescatar lo que vence (también desde los avisos): lo que está por vencer, cuánta plata hay en juego y a cuánto
// ofrecerlo sin bajar del costo (ver Stock::porVencer). No cambia ningún precio: la oferta se hace corrigiendo el
// precio al cargar la venta. La pantalla está en dialogo_rescate.ui.
#include <QDialog>

class QTableWidget;
class Stock;
namespace Ui { class DialogoRescate; }

class DialogoRescate : public QDialog
{
    Q_OBJECT
public:
    explicit DialogoRescate(Stock& stock, QWidget* parent = nullptr);
    ~DialogoRescate() override;

    // Para las pruebas
    QTableWidget* tabla() const;
    QString textoResumen() const;
    QString textoAyuda() const;

private:
    void cargar();
    void leerGanancia();                                 // la guarda si se entiende

    Ui::DialogoRescate* ui;
    Stock& stock_;
    bool gananciaMal_ = false;
};
