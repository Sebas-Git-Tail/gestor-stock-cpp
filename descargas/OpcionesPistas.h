// Qué se muestra en el diálogo «Calidad, códecs, audio y subtítulos» y en qué orden, sin la
// interfaz: lo usan DialogoPistas (Widgets) y la página equivalente de las apps en QML, para
// que las dos listen, ordenen y expliquen lo mismo.

#pragma once

#include "Pistas.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace OpcionesPistas {

// Una fila con casilla de las listas de audio o subtítulos, ya en el orden en que se muestra
struct FilaIdioma
{
    QString texto;              // «Spanish (Latin America) [es-419] — automático»
    QString idioma;             // el código, que es lo que recibe yt-dlp
    QString ayuda;              // cómo lo llama el sitio (para un tooltip)
    bool secundario = false;    // traducción automática a otro idioma: oculta de entrada
};

// Nombre para mostrar de un código de idioma («Spanish (Latin America)» para es-419). Qt solo
// trae los nombres en inglés (los mismos que usa yt-dlp). Vacío si no conoce el código.
QString nombreIdioma(const QString &codigo);

// Nombre para mostrar de una familia de códec («h264» -> «H.264 (AVC)»)
QString nombreCodec(const QString &familia);

// Pistas de audio: primero la original, después las del idioma del sistema y después el resto
// por nombre. En ese orden quedan en el archivo (la primera marcada es la que suena por defecto).
QList<FilaIdioma> filasAudio(const QList<PistaAudio> &audios);

// Subtítulos: primero los que subió el autor; después los automáticos, empezando por los del
// idioma original y los traducidos al idioma del sistema. Las demás traducciones automáticas
// (YouTube ofrece más de cien) quedan marcadas como secundarias.
QList<FilaIdioma> filasSubtitulos(const QList<Subtitulo> &subtitulos);

// Calidades que ofrecen los videos, de mayor a menor (sin repetir)
QList<int> calidades(const QList<FormatoVideo> &formatos);
QString textoCalidad(int alto);     // «1080p», «2160p (4K)»; 0 = «La mejor»

// Códecs que ofrecen, de más eficiente a más compatible
QStringList familiasVideo(const QList<FormatoVideo> &formatos);
QStringList familiasAudio(const QStringList &codecsAudio);

// Nombre de un códec de video en la lista, avisando si no está en la calidad elegida (alto 0 = la mejor)
// o si no entra en el formato de archivo elegido
QString textoCodecVideo(const QString &familia, int alto, const QList<FormatoVideo> &formatos,
                        const QString &contenedor = QString());
// Lo mismo para un códec de audio (solo avisa si no entra en el formato elegido)
QString textoCodecAudio(const QString &familia, const QString &contenedor);

// Lo que se va a bajar con esa calidad, ese códec y ese formato (texto de debajo de las opciones)
QString explicacion(int alto, const QString &vcodec, const QList<FormatoVideo> &formatos,
                    const QString &contenedor = QString());

// ── Formato del archivo (contenedor) ──
// mkv (lo de siempre: entra todo), mp4 (se ve en Discord, WhatsApp y cualquier aparato) o webm.
// Vacío o desconocido cuenta como mkv.
QString contenedor(const QString &pedido);
QString nombreContenedor(const QString &pedido);    // «MKV», «MP4», «WebM»
QStringList contenedores();                // en el orden de las tarjetas: mkv, mp4, webm
// Si un códec (de video o de audio) puede ir dentro de ese formato sin convertirlo
bool entraEn(const QString &familia, const QString &contenedor);

// Una tarjeta para elegir el formato, como las de «Elegí un reproductor» de Bodrio
struct Punto
{
    bool bueno;                 // ventaja (tilde verde) o desventaja (aviso amarillo)
    QString texto;
};
struct TarjetaContenedor
{
    QString id;                 // mkv, mp4 o webm
    QString nombre;             // «MKV»
    QString descripcion;        // una línea
    QList<Punto> puntos;
    bool recomendado = false;   // lleva la pastilla «Recomendado» (es el predeterminado)
};
QList<TarjetaContenedor> tarjetasContenedor();

} // namespace OpcionesPistas
