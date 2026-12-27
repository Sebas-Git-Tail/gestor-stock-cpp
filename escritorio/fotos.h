#pragma once
#include <QByteArray>
#include <QPixmap>
#include <QString>

class QWidget;

// La foto de un producto en la PC: achicarla para guardarla y mostrarla.

// Lista para guardar: derecha, de 800 px como mucho y sin los datos de la cámara (ni la ubicación). Vacía, con el
// motivo en `error`, si el archivo no es una foto que se pueda leer.
QByteArray achicarFoto(const QString& ruta, QString* error);

QPixmap pixmapDeFoto(const QByteArray& jpg, const QSize& maximo);            // entera, sin agrandarla
QString fotoEnHtml(const QByteArray& jpg, int lado, const QString& texto);   // para un cartelito: la foto y el texto debajo
QString filtroDeFotos();                                                     // para elegir el archivo
void mostrarFotoGrande(const QByteArray& jpg, const QString& titulo, QWidget* padre);
