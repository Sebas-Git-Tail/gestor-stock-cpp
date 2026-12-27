// La PC del gestor (Stock + ServidorSinc reales) manejada por la entrada estándar, una orden por renglón:
//   codigo | resumen | lista | cambios | pares | olvidar | salir
//   crear {json producto} | actualizar {json producto} | eliminar id | fijar id n | ajustar id d
//   operar venta|compra [{"id":..,"c":..,"pr":..,"p":..}] {json datos} | anular id | cobrar id medio | cobrarparte id 0,2 recargo medio
//   reporte desde hasta | quecomprar semanas AAAA-MM-DD | caja desde hasta (con hora) | cerrarcaja {json} | borrarcierre id
//   porvencer dias AAAA-MM-DD | ganancia porcentaje
//   precios porcentaje redondeo | cambiarprecios porcentaje redondeo (todos) | deshacerprecios
//   foto id base64 (sin nada = quitarla) | fotos (nombre|md5 de cada una)
//   columna nombre tipo | renombrar id nombre | quitarColumna id | moverColumna id pos
// Respuestas: PUERTO n | CODIGO n | OK [id] | NO texto | RESUMEN json | LISTA json | CAMBIOS json | PARES n | REPORTE ventas cantidad unidades
//             EMPAREJADO nombre | SINCRONIZADO r e | FALLO texto
#include "db.h"
#include "sincronizacion.h"
#include "util.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

namespace {
void decir(const QString& s)
{
    std::printf("%s\n", s.toUtf8().constData());
    std::fflush(stdout);
}

QString json(const QJsonArray& a) { return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)); }

// Lo que importa de la base, ordenado (igual que resumen() de tests/tst_sinc.cpp)
QJsonArray resumen(Stock& s)
{
    QStringList l;
    QHash<QString, QString> nombreDeColumna;
    for (const Columna& c : s.columnas()) {
        nombreDeColumna.insert(c.uuid, c.nombre);
        l << QStringLiteral("col|%1|%2|%3|%4|%5").arg(c.clave, c.nombre, textoTipoColumna(c.tipo)).arg(c.orden).arg(c.visible ? 1 : 0);
    }
    for (const Producto& p : s.listar()) {
        QStringList extras;
        for (auto it = p.extra.constBegin(); it != p.extra.constEnd(); ++it)
            extras << nombreDeColumna.value(it.key()) + QLatin1Char('=') + it.value();
        extras.sort();
        l << QStringLiteral("prod|%1|%2|%3|%4|%5|%6").arg(p.nombre, p.codigo).arg(p.cantidad).arg(textoPrecios(p.precios), p.vencimiento, extras.join(','));
    }
    for (const Operacion& o : s.operaciones(1000)) {
        QStringList items;
        for (const ItemOperacion& i : o.items)
            items << QStringLiteral("%1x%2@%3").arg(i.nombre).arg(i.cantidad).arg(QString::number(i.precioUnitario, 'f', 2));
        l << QStringLiteral("op|%1|%2|%3|%4|%5|%6|%7|%8|%9").arg(o.tipo == TipoOperacion::Venta ? "venta" : "compra")
                 .arg(QString::number(o.total, 'f', 2)).arg(o.estaAnulada() ? 1 : 0).arg(o.medioPago, o.cliente)
                 .arg(QString::number(o.descuento, 'f', 2), QString::number(o.recargo, 'f', 2))
                 .arg(o.fecha.left(10), items.join(','))
             + QStringLiteral("|%1|%2").arg(o.pendiente ? 1 : 0).arg(o.cobrada);
    }
    const auto f2 = [](double x) { return QString::number(x, 'f', 2); };
    for (const CierreCaja& x : s.cierresDeCaja())
        l << QStringList{"caja", x.uuid, x.desde, x.fecha, f2(x.inicial), f2(x.efectivo), f2(x.salidas), f2(x.contado), f2(x.queda), x.nota,
                         f2(x.efectivoAhora), f2(x.esperado()), textoDiferencia(x.diferencia())}.join(u'|');
    l.sort();
    QJsonArray a;
    for (const QString& x : l) a << x;
    return a;
}

Producto productoDe(const QJsonObject& o)
{
    Producto p;
    p.id = o.value("id").toInteger();
    p.uuid = o.value("uuid").toString();
    p.codigo = o.value("codigo").toString();
    p.nombre = o.value("nombre").toString();
    p.categoria = o.value("categoria").toString();
    p.cantidad = o.value("cantidad").toInt();
    p.stockMinimo = o.value("stockMinimo").toInt();
    p.proveedor = o.value("proveedor").toString();
    p.vencimiento = o.value("vencimiento").toString();
    p.medidaBolsa = o.value("medidaBolsa").toString();
    p.notas = o.value("notas").toString();
    for (const QJsonValue& v : o.value("precios").toArray())
        p.precios.append({v.toObject().value("p").toString(), v.toObject().value("v").toDouble()});
    const QJsonObject x = o.value("extra").toObject();
    for (auto it = x.begin(); it != x.end(); ++it) p.extra.insert(it.key(), it.value().toString());
    return p;
}

QJsonObject jsonDe(const Producto& p)
{
    QJsonArray precios;
    for (const Precio& pr : p.precios) precios << QJsonObject{{"p", pr.presentacion}, {"v", pr.precio}};
    QJsonObject x;
    for (auto it = p.extra.constBegin(); it != p.extra.constEnd(); ++it) x.insert(it.key(), it.value());
    return {{"id", p.id}, {"uuid", p.uuid}, {"codigo", p.codigo}, {"nombre", p.nombre}, {"categoria", p.categoria},
            {"cantidad", p.cantidad}, {"stockMinimo", p.stockMinimo}, {"proveedor", p.proveedor}, {"vencimiento", p.vencimiento},
            {"medidaBolsa", p.medidaBolsa}, {"notas", p.notas}, {"precios", precios}, {"extra", x}};
}

void responder(const Resultado& r) { decir(r.ok ? QStringLiteral("OK %1").arg(r.id) : "NO " + r.error); }
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    const QString ruta = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(":memory:");
    Stock stock(ruta);
    if (!stock.abierta()) { decir("FALLO " + stock.errorApertura()); return 1; }
    stock.setNombreDispositivo(QStringLiteral("PC de prueba"));
    ServidorSinc servidor(stock);
    const bool conServidor = argc <= 2 || QString::fromLatin1(argv[2]) != QLatin1String("sin-servidor");
    if (conServidor) {
        if (!servidor.iniciar(0, false)) { decir("FALLO " + servidor.error()); return 1; }
        QObject::connect(&servidor, &ServidorSinc::emparejado, [](const QString& n) { decir("EMPAREJADO " + n); });
        QObject::connect(&servidor, &ServidorSinc::sincronizado, [](const QString&, int r, int e) {
            decir(QStringLiteral("SINCRONIZADO %1 %2").arg(r).arg(e));
        });
        QObject::connect(&servidor, &ServidorSinc::fallo, [](const QString& t) { decir("FALLO " + t); });
    }
    decir(QStringLiteral("PUERTO %1").arg(conServidor ? servidor.puerto() : 0));

    auto ejecutar = [&](const QString& linea) {
        const int esp = linea.indexOf(u' ');
        const QString c = esp < 0 ? linea : linea.left(esp);
        const QString resto = esp < 0 ? QString() : linea.mid(esp + 1);
        const QStringList p = resto.split(u' ');
        if (c == u"codigo") decir("CODIGO " + servidor.nuevoCodigo());
        else if (c == u"resumen") decir("RESUMEN " + json(resumen(stock)));
        else if (c == u"lista") {
            QJsonArray a;
            for (const Producto& x : stock.listar()) a << jsonDe(x);
            decir("LISTA " + json(a));
        } else if (c == u"columnas") {
            QJsonArray a;
            for (const Columna& x : stock.columnas()) a << QJsonObject{{"id", x.id}, {"uuid", x.uuid}, {"clave", x.clave}, {"nombre", x.nombre}};
            decir("COLUMNAS " + json(a));
        } else if (c == u"cambios") decir("CAMBIOS " + json(stock.cambiosDesde(p.value(0).toLongLong())));
        else if (c == u"aplicar") {
            const ResultadoAplicar r = stock.aplicarCambios(QJsonDocument::fromJson(resto.toUtf8()).array());
            decir(r.ok ? QStringLiteral("OK %1 %2").arg(r.aplicadas).arg(r.ignoradas) : "NO " + r.error);
        }
        else if (c == u"pares") decir(QStringLiteral("PARES %1").arg(stock.pares().size()));
        else if (c == u"olvidar") { for (const Par& x : stock.pares()) stock.eliminarPar(x.dispositivo); decir("OK"); }
        else if (c == u"crear") responder(stock.crear(productoDe(QJsonDocument::fromJson(resto.toUtf8()).object())));
        else if (c == u"actualizar") responder(stock.actualizar(productoDe(QJsonDocument::fromJson(resto.toUtf8()).object())));
        else if (c == u"eliminar") responder(stock.eliminar(p.value(0).toLongLong()));
        else if (c == u"fijar") responder(stock.fijarCantidad(p.value(0).toLongLong(), p.value(1).toInt()));
        else if (c == u"ajustar") responder(stock.ajustar(p.value(0).toLongLong(), p.value(1).toInt()));
        else if (c == u"anular") responder(stock.anularOperacion(p.value(0).toLongLong()));
        else if (c == u"cobrarparte") {              // id renglones(0,2) recargo% medio
            QList<int> renglones;
            for (const QString& i : p.value(1).split(u',')) renglones << i.toInt();
            responder(stock.cobrar({{p.value(0).toLongLong(), renglones}}, p.mid(3).join(u' '), p.value(2).toDouble(), true));
        }
        else if (c == u"cobrar") responder(stock.cobrarOperaciones({p.value(0).toLongLong()}, resto.mid(p.value(0).size() + 1)));
        else if (c == u"reporte") {
            const Reporte r = stock.reporte(QDate::fromString(p.value(0), Qt::ISODate), QDate::fromString(p.value(1), Qt::ISODate));
            decir(QStringLiteral("REPORTE %1 %2 %3").arg(QString::number(r.ventas, 'f', 2)).arg(r.cantidadVentas).arg(r.unidadesVendidas));
        }
        else if (c == u"caja") {
            const MovimientoCaja m = stock.movimientoCaja(p.value(0), p.value(1));
            decir(QStringLiteral("CAJA %1|%2|%3|%4|%5|%6").arg(m.ventas).arg(QString::number(m.cobrado, 'f', 2)).arg(m.devoluciones)
                      .arg(QString::number(m.devuelto, 'f', 2)).arg(m.ventasSinMedio).arg(QString::number(m.sinMedio, 'f', 2)));
        }
        else if (c == u"cerrarcaja") {
            const QJsonObject o = QJsonDocument::fromJson(resto.toUtf8()).object();
            CierreCaja x;
            x.desde = o.value("desde").toString();
            x.inicial = o.value("inicial").toDouble();
            x.salidas = o.value("salidas").toDouble();
            x.contado = o.value("contado").toDouble();
            x.queda = o.value("queda").toDouble();
            x.nota = o.value("nota").toString();
            responder(stock.cerrarCaja(x));
        }
        else if (c == u"borrarcierre") responder(stock.borrarCierre(p.value(0).toLongLong()));
        else if (c == u"precios" || c == u"cambiarprecios") {      // proveedor|otro|categoría|producto|presentación|antes|después
            QList<CambioPrecio> cambios = stock.preciosActuales();
            for (CambioPrecio& x : cambios) x.despues = precioNuevo(x.antes, p.value(0).toDouble(), p.value(1).toDouble());
            if (c == u"cambiarprecios") responder(stock.cambiarPrecios(cambios, textoCambioPrecios(p.value(0).toDouble(), {}, {})));
            else {
                QJsonArray a;
                for (const CambioPrecio& x : cambios)
                    a << QStringList{x.proveedor, x.otroProveedor, x.categoria, x.producto, x.presentacion, QString::number(x.antes, 'f', 2),
                                     QString::number(x.despues, 'f', 2)}.join(u'|');
                decir("PRECIOS " + json(a));
            }
        }
        else if (c == u"deshacerprecios") {
            const PreciosDeshechos r = stock.deshacerCambioPrecios();
            decir(r.ok ? QStringLiteral("OK %1 %2").arg(r.vueltos).arg(r.distintos) : "NO " + r.error);
        }
        else if (c == u"ganancia") responder(stock.fijarGananciaHabitual(p.value(0).toDouble()));
        else if (c == u"foto") responder(stock.fijarFoto(p.value(0).toLongLong(), QByteArray::fromBase64(p.value(1).toLatin1())));
        else if (c == u"fotos") {
            QStringList l;
            const auto con = stock.conFoto();
            for (const Producto& x : stock.listar())
                if (con.contains(x.id)) l << x.nombre + u'|' + QString::fromLatin1(QCryptographicHash::hash(stock.foto(x.id), QCryptographicHash::Md5).toHex());
            l.sort();
            decir("FOTOS " + json(QJsonArray::fromStringList(l)));
        }
        else if (c == u"porvencer") {                              // el resumen y nombre|presentación|vence|quedan|sobran|en juego|costo|oferta
            const QList<ProductoPorVencer> lista = stock.porVencer(p.value(0).toInt(), QDate::fromString(p.value(1), Qt::ISODate));
            QJsonArray a{textoRescate(lista)};
            for (const ProductoPorVencer& x : lista)
                a << QStringList{x.nombre, x.presentacion, textoVence(x), QString::number(x.quedan), QString::number(x.sobran), formatearPrecio(x.enJuego()),
                                 QString::number(x.costo, 'f', 2), textoCosto(x), textoOferta(x)}.join(u'|');
            decir("PORVENCER " + json(a));
        }
        else if (c == u"quecomprar") {
            QJsonArray a;
            for (const ProductoAPedir& x : stock.queComprar(p.value(0).toInt(), QDate::fromString(p.value(1), Qt::ISODate)))
                a << QStringList{x.proveedor, x.nombre, textoRitmo(x.vendidas, x.dias), QString::number(x.vendidas), QString::number(x.dias),
                                 QString::number(x.quedan), QString::number(x.minimo), QString::number(x.pedir), x.otroProveedor}.join(u'|');
            decir("QUECOMPRAR " + json(a));
        }
        else if (c == u"columna") {
            const QString tipo = p.value(0);
            responder(stock.agregarColumna(resto.mid(tipo.size() + 1), tipoColumnaDeTexto(tipo)));
        } else if (c == u"renombrar") responder(stock.renombrarColumna(p.value(0).toLongLong(), resto.mid(p.value(0).size() + 1)));
        else if (c == u"quitarColumna") responder(stock.eliminarColumna(p.value(0).toLongLong()));
        else if (c == u"moverColumna") responder(stock.moverColumna(p.value(0).toLongLong(), p.value(1).toInt()));
        else if (c == u"operar") {
            // operar venta {"lineas":[{"id":1,"c":2,"p":"500 g","pr":100}],"mp":"..","cli":"..","desc":0,"descPct":false,"rec":0,"recPct":false}
            const QJsonObject o = QJsonDocument::fromJson(resto.mid(p.value(0).size() + 1).toUtf8()).object();
            QList<LineaOperacion> lineas;
            for (const QJsonValue& v : o.value("lineas").toArray()) {
                const QJsonObject l = v.toObject();
                lineas.append({l.value("id").toInteger(), l.value("c").toInt(), l.value("p").toString(), l.value("pr").toDouble()});
            }
            DatosVenta d;
            d.medioPago = o.value("mp").toString();
            d.cliente = o.value("cli").toString();
            d.descuento = o.value("desc").toDouble();
            d.descuentoEnPorcentaje = o.value("descPct").toBool();
            d.recargo = o.value("rec").toDouble();
            d.recargoEnPorcentaje = o.value("recPct").toBool();
            d.pendiente = o.value("pend").toBool();
            const ResultadoOperacion r = stock.registrarOperacion(p.value(0) == u"compra" ? TipoOperacion::Compra : TipoOperacion::Venta, lineas, d);
            decir(r.ok ? QStringLiteral("OK %1").arg(r.id) : "NO " + r.error);
        } else if (c == u"operaciones") {
            QJsonArray a;
            for (const Operacion& o : stock.operaciones(1000)) a << QJsonObject{{"id", o.id}, {"uuid", o.uuid}};
            decir("OPERACIONES " + json(a));
        }
        else if (c == u"salir") app.quit();
        else decir("NO orden desconocida: " + c);
    };
    std::thread lector([&] {
        std::string l;
        while (std::getline(std::cin, l)) {
            const QString linea = QString::fromStdString(l).trimmed();
            QMetaObject::invokeMethod(&app, [&ejecutar, linea] { ejecutar(linea); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(&app, [&app] { app.quit(); }, Qt::QueuedConnection);
    });
    lector.detach();
    return app.exec();
}
