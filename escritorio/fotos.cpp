#include "fotos.h"
#include "db.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QDialog>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QScreen>
#include <QStringList>
#include <QVBoxLayout>

namespace {
constexpr int LADO = 800;           // igual que en el celular: alcanza para verla en grande y para la web

QString tr(const char* texto) { return QCoreApplication::translate("Fotos", texto); }
}

QByteArray achicarFoto(const QString& ruta, QString* error)
{
    QImageReader lector(ruta);
    lector.setDecideFormatFromContent(true);          // hay fotos .jpg que por dentro son otra cosa
    lector.setAutoTransform(true);                    // la del celular viene acostada, con el giro anotado aparte
    const QSize tamano = lector.size();
    if (tamano.isValid() && qMax(tamano.width(), tamano.height()) > LADO)
        lector.setScaledSize(tamano.scaled(LADO, LADO, Qt::KeepAspectRatio).expandedTo({1, 1}));
    QImage leida = lector.read();
    if (leida.isNull()) {
        *error = tr("No se pudo leer esa foto. Probá con un archivo JPG o PNG.");
        return {};
    }
    if (qMax(leida.width(), leida.height()) > LADO) leida = leida.scaled(LADO, LADO, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (leida.colorSpace().isValid()) leida.convertToColorSpace(QColorSpace::SRgb);     // si no, las de celulares nuevos quedan apagadas
    QImage foto(leida.size(), QImage::Format_RGB32);  // también deja afuera los textos que traiga el archivo
    foto.fill(Qt::white);                             // lo transparente, en blanco
    QPainter(&foto).drawImage(0, 0, leida);
    QByteArray jpg;
    for (const int calidad : {80, 65, 45, 25}) {
        jpg.clear();
        QBuffer destino(&jpg);
        destino.open(QIODevice::WriteOnly);
        foto.save(&destino, "JPG", calidad);
        if (jpg.size() <= Stock::MAX_FOTO / 2) break;
    }
    if (Stock::fotoValida(jpg)) return jpg;
    *error = tr("No se pudo guardar esa foto.");
    return {};
}

QPixmap pixmapDeFoto(const QByteArray& jpg, const QSize& maximo)
{
    QPixmap p;
    if (!p.loadFromData(jpg)) return {};
    if (p.width() <= maximo.width() && p.height() <= maximo.height()) return p;
    return p.scaled(maximo, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QString fotoEnHtml(const QByteArray& jpg, int lado, const QString& texto)
{
    QByteArray datos = jpg;
    QBuffer origen(&datos);
    const QSize s = QImageReader(&origen).size().scaled(lado, lado, Qt::KeepAspectRatio);
    if (s.isEmpty()) return {};
    QString html = QStringLiteral("<img src=\"data:image/jpeg;base64,%1\" width=\"%2\" height=\"%3\">")
                       .arg(QString::fromLatin1(jpg.toBase64())).arg(s.width()).arg(s.height());
    if (!texto.isEmpty()) html += QStringLiteral("<br>") + texto.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    return html;
}

QString filtroDeFotos()
{
    QStringList tipos;
    for (const QByteArray& f : QImageReader::supportedImageFormats())
        for (const char* conocida : {"jpg", "jpeg", "png", "webp", "heic", "heif", "avif", "bmp"})
            if (f == conocida) tipos << QStringLiteral("*.") + QString::fromLatin1(f) << QStringLiteral("*.") + QString::fromLatin1(f).toUpper();
    return tr("Fotos (%1)").arg(tipos.join(QLatin1Char(' ')));
}

void mostrarFotoGrande(const QByteArray& jpg, const QString& titulo, QWidget* padre)
{
    const QSize pantalla = padre->screen()->availableGeometry().size() - QSize(80, 120);     // el título y los márgenes
    const QPixmap foto = pixmapDeFoto(jpg, pantalla.boundedTo({LADO, LADO}));
    if (foto.isNull()) return;
    QDialog d(padre);
    d.setWindowTitle(titulo.isEmpty() ? tr("Foto") : titulo);
    auto* caja = new QVBoxLayout(&d);
    auto* etiqueta = new QLabel(&d);
    etiqueta->setObjectName(QStringLiteral("fotoGrande"));
    etiqueta->setPixmap(foto);
    etiqueta->setAlignment(Qt::AlignCenter);
    caja->addWidget(etiqueta);
    caja->setSizeConstraint(QLayout::SetFixedSize);
    d.exec();
}
