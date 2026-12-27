// Ventas, compras, reportes y alertas (parte de la clase Stock; ver db.h)
#include "db_interno.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <tuple>

using namespace dbi;

// Al cobrar una parte (o con recargo) la venta U se anula y la reemplazan «div-U-<clave>-c» (lo cobrado) y
// «div-U-<clave>-p» (lo que falta). La clave sale de qué se cobró: si en la PC y en el celular se cobra lo mismo antes
// de sincronizar, las dos divisiones son la misma. Si se cobró distinto, ver resolverDivisiones.
namespace {
constexpr int LARGO_CLAVE = 8;
constexpr int LARGO_FINAL = LARGO_CLAVE + 3;                 // «-<clave>-c»
const QLatin1String PREFIJO_DIVISION("div-");

QString claveDivision(const QList<int>& renglones, double recargo)
{
    QStringList partes;
    for (int i : renglones) partes << QString::number(i);
    const QString texto = partes.join(QLatin1Char(',')) + QLatin1Char('|') + QString::number(std::llround(recargo * 100.0));
    return QString::fromLatin1(QCryptographicHash::hash(texto.toUtf8(), QCryptographicHash::Sha1).toHex().left(LARGO_CLAVE));
}

// De «div-U-<clave>-c»: U y la clave. Vacíos si la venta no salió de dividir otra
struct Division { QString origen, clave; };
Division divisionDe(const QString& uuid)
{
    if (!uuid.startsWith(PREFIJO_DIVISION) || uuid.size() <= PREFIJO_DIVISION.size() + LARGO_FINAL) return {};
    const QString cuerpo = uuid.mid(PREFIJO_DIVISION.size());
    return {cuerpo.left(cuerpo.size() - LARGO_FINAL), cuerpo.mid(cuerpo.size() - LARGO_FINAL + 1, LARGO_CLAVE)};
}
}

// ====================================================================== ventas y compras

ResultadoOperacion Stock::registrarOperacion(TipoOperacion tipo, const QList<LineaOperacion>& lineas, const DatosVenta& datos)
{
    ResultadoOperacion r;
    if (lineas.isEmpty()) {
        r.error = QStringLiteral("No hay productos en la operación.");
        return r;
    }
    for (const LineaOperacion& l : lineas) {
        if (l.cantidad <= 0) {
            r.error = QStringLiteral("Las cantidades tienen que ser mayores que cero.");
            return r;
        }
    }
    const bool venta = tipo == TipoOperacion::Venta;
    const DatosVenta extra = venta ? datos : DatosVenta{};     // las compras no llevan medio de pago, cliente, descuento ni recargo
    if (extra.descuento < 0 || extra.recargo < 0) {
        r.error = extra.descuento < 0 ? QStringLiteral("El descuento no puede ser negativo.") : QStringLiteral("El recargo no puede ser negativo.");
        return r;
    }
    if (extra.descuentoEnPorcentaje && extra.descuento > 100) {
        r.error = QStringLiteral("El descuento no puede ser de más del 100 %.");
        return r;
    }
    if (extra.pendiente && extra.cliente.simplified().isEmpty()) {
        r.error = QStringLiteral("Para dejar la venta pendiente de cobro hace falta el cliente.");
        return r;
    }
    try {
        Transaccion t(db_);                        // si algo falla, no se toca el stock de ningún producto
        double total = 0;
        struct Anotada { LineaOperacion linea; QString uuid, nombre; };
        QList<Anotada> anotadas;
        QHash<qint64, int> pedido;                 // lo que ya se pidió de cada producto en esta misma operación

        for (const LineaOperacion& l : lineas) {
            QSqlQuery q = consulta(db_, "SELECT uuid, nombre, cantidad FROM productos WHERE id = ? AND borrado = 0", {l.productoId});
            if (!q.next()) {
                r.error = QStringLiteral("Uno de los productos ya no existe.");
                return r;
            }
            const QString nombre = q.value(1).toString();
            const int hay = q.value(2).toInt();
            pedido[l.productoId] += l.cantidad;
            if (venta && pedido[l.productoId] > hay) {
                r.error = QStringLiteral("No hay stock suficiente de «%1» (hay %2, se piden %3).").arg(nombre).arg(hay).arg(pedido[l.productoId]);
                return r;
            }
            total += l.cantidad * l.precioUnitario;   // compra: el costo, si se cargó
            anotadas.append({l, q.value(0).toString(), nombre});
        }
        total = aCentavos(total);
        // Los porcentajes, sobre el subtotal; se guardan en pesos
        const double descuento = montoEnPesos(extra.descuento, extra.descuentoEnPorcentaje, total);
        const double recargo = montoEnPesos(extra.recargo, extra.recargoEnPorcentaje, total);
        if (descuento > total + recargo) {
            r.error = QStringLiteral("El descuento (%1) no puede ser mayor que el total (%2).")
                          .arg(formatearPrecio(descuento), formatearPrecio(aCentavos(total + recargo)));
            return r;
        }
        total = aCentavos(total - descuento + recargo);

        // Pendiente de cobro: cómo pagó se anota recién al cobrarla
        const QString medioPago = extra.pendiente ? QString() : extra.medioPago.simplified();
        QSqlQuery op = consulta(db_, "INSERT INTO operaciones (uuid, tipo, fecha, total, medio_pago, cliente, descuento, recargo, pendiente) "
                                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                                {uuidNuevo(), venta ? "venta" : "compra", QDateTime::currentDateTime().toString(Qt::ISODate), total,
                                 texto(medioPago), texto(extra.cliente.simplified()), descuento, recargo, extra.pendiente ? 1 : 0});
        const qint64 idOperacion = op.lastInsertId().toLongLong();
        marcar("operaciones", idOperacion);
        QSet<QString> tocados;
        for (const Anotada& a : anotadas) {
            consulta(db_,
                "INSERT INTO operacion_items (operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, precio_unitario) "
                "VALUES (?, ?, ?, ?, ?, ?, ?)",
                {idOperacion, a.linea.productoId, a.uuid, texto(a.nombre), texto(a.linea.presentacion), a.linea.cantidad,
                 qMax(0.0, a.linea.precioUnitario)});
            tocados.insert(a.uuid);
        }
        for (const QString& u : tocados) recalcularCantidad(u);
        t.confirmar();
        r.ok = true;
        r.id = idOperacion;
        r.total = total;
        return r;
    } catch (const std::exception& e) {
        r.error = QString::fromUtf8(e.what());
        return r;
    }
}

QList<Operacion> Stock::operaciones(int limite) const
{
    FiltroOperaciones f;
    f.limite = limite;
    return operaciones(f);
}

QList<Operacion> Stock::operaciones(const FiltroOperaciones& f) const
{
    QList<Operacion> lista;
    try {
        QString sql = QStringLiteral("SELECT id, uuid, tipo, fecha, total, anulada, medio_pago, cliente, descuento, recargo, pendiente, cobrada "
                                     "FROM operaciones WHERE 1 = 1 ");
        QVariantList params;
        if (f.tipo) {
            sql += QStringLiteral("AND tipo = ? ");
            params << (*f.tipo == TipoOperacion::Venta ? QStringLiteral("venta") : QStringLiteral("compra"));
        }
        // fecha es «2026-11-13T17:05:00»: los primeros 10 caracteres son el día
        if (f.desde.isValid()) { sql += QStringLiteral("AND substr(fecha, 1, 10) >= ? "); params << f.desde.toString(Qt::ISODate); }
        if (f.hasta.isValid()) { sql += QStringLiteral("AND substr(fecha, 1, 10) <= ? "); params << f.hasta.toString(Qt::ISODate); }
        if (!f.conAnuladas) sql += QStringLiteral("AND anulada = '' ");
        if (f.soloSinCobrar) sql += QStringLiteral("AND pendiente = 1 AND cobrada = '' AND anulada = '' ");
        sql += QStringLiteral("ORDER BY fecha DESC, id DESC LIMIT ?");
        params << f.limite;
        QSqlQuery q = consulta(db_, sql, params);
        while (q.next()) {
            Operacion o;
            o.id = q.value(0).toLongLong();
            o.uuid = q.value(1).toString();
            o.tipo = q.value(2).toString() == QLatin1String("venta") ? TipoOperacion::Venta : TipoOperacion::Compra;
            o.fecha = q.value(3).toString();
            o.total = q.value(4).toDouble();
            o.anulada = q.value(5).toString();
            o.medioPago = q.value(6).toString();
            o.cliente = q.value(7).toString();
            o.descuento = q.value(8).toDouble();
            o.recargo = q.value(9).toDouble();
            o.pendiente = q.value(10).toInt() != 0;
            o.cobrada = q.value(11).toString();
            lista.append(o);
        }
        // Las que se reemplazaron al cobrarlas (ver cobrar): sus partes llevan el uuid de la original
        QHash<QString, bool> reemplazadas;   // uuid de la original -> ¿quedó una parte sin cobrar?
        QSqlQuery partes = consulta(db_, "SELECT uuid FROM operaciones WHERE uuid LIKE 'div-%'");
        while (partes.next()) {
            const QString uuid = partes.value(0).toString();
            bool& dividida = reemplazadas[divisionDe(uuid).origen];
            dividida = dividida || uuid.endsWith(QLatin1String("-p"));
        }
        for (Operacion& o : lista) {
            o.reemplazada = o.estaAnulada() && reemplazadas.contains(o.uuid);
            o.dividida = o.reemplazada && reemplazadas.value(o.uuid);
            QSqlQuery i = consulta(db_,
                "SELECT producto_id, nombre, presentacion, cantidad, precio_unitario, producto_uuid FROM operacion_items "
                "WHERE operacion_id = ? ORDER BY id", {o.id});
            while (i.next()) {
                o.items.append({i.value(0).toLongLong(), i.value(1).toString(), i.value(2).toString(),
                                i.value(3).toInt(), i.value(4).toDouble(), i.value(5).toString()});
            }
        }
    } catch (const std::exception&) {
    }
    return lista;
}

// La venta/compra no se borra (así se sabe que existió, y la anulación llega al otro dispositivo): queda marcada
// y el stock vuelve con un ajuste por producto («Anulación de venta»). Las versiones anteriores, que no conocen
// la marca, reciben igual esos ajustes: el stock queda bien en las dos; solo sus reportes la siguen contando.
Resultado Stock::anularOperacion(qint64 id)
{
    try {
        Transaccion t(db_);
        const QString error = anularSinConfirmar(id);
        if (!error.isEmpty()) return {false, error, id};
        t.confirmar();
        return {true, QString(), id};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), id};
    }
}

QString Stock::anularSinConfirmar(qint64 id, QStringList* ajustes)
{
    QSqlQuery q = consulta(db_, "SELECT uuid, tipo, anulada FROM operaciones WHERE id = ?", {id});
    if (!q.next()) return QStringLiteral("Esa venta o compra ya no existe.");
    const QString uuidOperacion = q.value(0).toString();
    const bool venta = q.value(1).toString() == QLatin1String("venta");
    if (!q.value(2).toString().isEmpty())
        return venta ? QStringLiteral("Esa venta ya estaba anulada.") : QStringLiteral("Esa compra ya estaba anulada.");

    struct Movido { QString uuid, nombre; qint64 cantidad = 0; };
    QList<Movido> movidos;               // cuánto se movió de cada producto
    QSqlQuery i = consulta(db_, "SELECT producto_uuid, MAX(nombre), SUM(cantidad) FROM operacion_items "
                                "WHERE operacion_id = ? AND producto_uuid != '' GROUP BY producto_uuid", {id});
    while (i.next()) movidos.append({i.value(0).toString(), i.value(1).toString(), i.value(2).toLongLong()});

    const QString ahoraTexto = QDateTime::currentDateTime().toString(Qt::ISODate);
    for (const Movido& m : movidos) {
        if (!venta) {                    // lo comprado ya se pudo haber vendido: el stock no puede quedar negativo
            const bool existe = valor(db_, "SELECT COUNT(*) FROM productos WHERE uuid = ? AND borrado = 0", {m.uuid}).toInt() > 0;
            const qint64 hay = sumaMovimientos(m.uuid);
            if (existe && hay < m.cantidad)
                return QStringLiteral("No se puede anular la compra: de «%1» quedan %2 y se habían comprado %3 (ya se vendió una parte). "
                                      "Si hace falta, corregí la cantidad a mano.").arg(m.nombre).arg(hay).arg(m.cantidad);
        }
        // uuid fijo (la venta/compra + el producto): si se anula en la PC y en el celular antes de sincronizar,
        // al juntarse queda un solo ajuste y el stock se devuelve una sola vez
        const QString uuidAjuste = QStringLiteral("anul-%1-%2").arg(uuidOperacion, m.uuid);
        if (ajustes) *ajustes << uuidAjuste;
        if (valor(db_, "SELECT id FROM ajustes_stock WHERE uuid = ?", {uuidAjuste}).isValid()) continue;
        QSqlQuery a = consulta(db_, "INSERT INTO ajustes_stock (uuid, producto_uuid, delta, fecha, motivo) VALUES (?, ?, ?, ?, ?)",
                               {uuidAjuste, m.uuid, venta ? m.cantidad : -m.cantidad, ahoraTexto,
                                venta ? QStringLiteral("Anulación de venta") : QStringLiteral("Anulación de compra")});
        marcar("ajustes_stock", a.lastInsertId().toLongLong());
    }
    consulta(db_, "UPDATE operaciones SET anulada = ? WHERE id = ?", {ahoraTexto, id});
    marcar("operaciones", id);
    for (const Movido& m : movidos) recalcularCantidad(m.uuid);
    return QString();
}

// ====================================================================== ventas pendientes de cobro

QList<Operacion> Stock::pendientesDeCobro() const
{
    FiltroOperaciones f;
    f.soloSinCobrar = true;
    f.limite = -1;                           // todas: es plata que falta cobrar
    QList<Operacion> lista = operaciones(f);
    std::reverse(lista.begin(), lista.end());
    return lista;
}

int Stock::cantidadSinCobrar() const
{
    try {
        return valor(db_, "SELECT COUNT(*) FROM operaciones WHERE pendiente = 1 AND cobrada = '' AND anulada = ''").toInt();
    } catch (const std::exception&) {
        return 0;
    }
}

Resultado Stock::cobrarOperaciones(const QList<qint64>& ids, const QString& medioPago)
{
    QList<CobroVenta> cobros;
    for (qint64 id : ids) cobros.append(CobroVenta{id, {}});
    return cobrar(cobros, medioPago);
}

Resultado Stock::cobrar(const QList<CobroVenta>& cobros, const QString& medioPago, double recargo, bool recargoEnPorcentaje)
{
    if (cobros.isEmpty()) return {false, QStringLiteral("No hay ventas para cobrar."), 0};
    if (recargo < 0) return {false, QStringLiteral("El recargo no puede ser negativo."), 0};
    const QList<Operacion> pendientes = pendientesDeCobro();
    try {
        Transaccion t(db_);                  // si una no se puede cobrar, no se cobra ninguna
        const QString ahoraTexto = QDateTime::currentDateTime().toString(Qt::ISODate);
        const QString medio = texto(medioPago.simplified());

        struct Parte { const Operacion* venta; QList<int> renglones; ParteVenta monto; };
        QList<Parte> partes;
        double total = 0;
        QSet<qint64> vistas;
        for (const CobroVenta& c : cobros) {
            QSqlQuery q = consulta(db_, "SELECT pendiente, cobrada, anulada FROM operaciones WHERE id = ?", {c.id});
            if (!q.next()) return {false, QStringLiteral("Esa venta ya no existe."), c.id};
            if (!q.value(2).toString().isEmpty()) return {false, QStringLiteral("Esa venta está anulada."), c.id};
            const Operacion* venta = nullptr;
            for (const Operacion& o : pendientes) if (o.id == c.id) venta = &o;
            if (!venta || vistas.contains(c.id)) return {false, QStringLiteral("Esa venta ya estaba cobrada."), c.id};
            vistas.insert(c.id);
            QList<int> renglones;            // en orden y sin repetir
            for (int i = 0; i < venta->items.size(); ++i) if (c.renglones.isEmpty() || c.renglones.contains(i)) renglones << i;
            for (int i : c.renglones)
                if (i < 0 || i >= venta->items.size()) return {false, QStringLiteral("Ese producto no está en la venta."), c.id};
            partes.append({venta, renglones, parteDeVenta(*venta, renglones)});
            total = aCentavos(total + partes.last().monto.total);
        }

        // Un recargo en pesos se reparte entre las ventas según lo que se paga de cada una; el resto va a la última
        const double recargoTotal = montoEnPesos(recargo, recargoEnPorcentaje, total);
        double repartido = 0;
        for (int n = 0; n < partes.size(); ++n) {
            const Parte& p = partes.at(n);
            const Operacion& o = *p.venta;
            const double suRecargo = n == partes.size() - 1 ? aCentavos(recargoTotal - repartido)
                                                            : (total > 0 ? aCentavos(recargoTotal * p.monto.total / total) : 0);
            repartido = aCentavos(repartido + suRecargo);
            const bool entera = p.renglones.size() == o.items.size();
            if (entera && suRecargo <= 0) {
                consulta(db_, "UPDATE operaciones SET cobrada = ?, medio_pago = ? WHERE id = ?", {ahoraTexto, medio, o.id});
                marcar("operaciones", o.id);
                continue;
            }
            const QString error = anularSinConfirmar(o.id);
            if (!error.isEmpty()) return {false, error, o.id};
            const QString base = PREFIJO_DIVISION + o.uuid + QLatin1Char('-') + claveDivision(p.renglones, suRecargo);
            QSet<QString> tocados;
            for (const bool cobrada : {true, false}) {
                if (!cobrada && entera) continue;
                const double descuento = cobrada ? p.monto.descuento : aCentavos(o.descuento - p.monto.descuento);
                const double recargoParte = cobrada ? aCentavos(p.monto.recargo + suRecargo) : aCentavos(o.recargo - p.monto.recargo);
                const double totalParte = cobrada ? aCentavos(p.monto.total + suRecargo) : aCentavos(o.total - p.monto.total);
                QSqlQuery op = consulta(db_, "INSERT INTO operaciones (uuid, tipo, fecha, total, medio_pago, cliente, descuento, recargo, pendiente, cobrada) "
                                             "VALUES (?, 'venta', ?, ?, ?, ?, ?, ?, 1, ?)",
                                        {base + (cobrada ? QStringLiteral("-c") : QStringLiteral("-p")), o.fecha, totalParte,
                                         cobrada ? medio : QStringLiteral(""), texto(o.cliente), descuento, recargoParte,
                                         cobrada ? ahoraTexto : QStringLiteral("")});
                const qint64 nueva = op.lastInsertId().toLongLong();
                marcar("operaciones", nueva);
                for (int i = 0; i < o.items.size(); ++i) {
                    if (p.renglones.contains(i) != cobrada) continue;
                    const ItemOperacion& it = o.items.at(i);
                    consulta(db_, "INSERT INTO operacion_items (operacion_id, producto_id, producto_uuid, nombre, presentacion, cantidad, precio_unitario) "
                                  "VALUES (?, ?, ?, ?, ?, ?, ?)",
                             {nueva, it.productoId ? QVariant(it.productoId) : QVariant(QMetaType(QMetaType::LongLong)), texto(it.productoUuid),
                              texto(it.nombre), texto(it.presentacion), it.cantidad, it.precioUnitario});
                    if (!it.productoUuid.isEmpty()) tocados.insert(it.productoUuid);
                }
            }
            for (const QString& u : tocados) recalcularCantidad(u);
        }
        t.confirmar();
        return {true, QString(), cobros.first().id};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), 0};
    }
}

// Una misma venta dividida de dos formas distintas (en la PC y en el celular, sin sincronizar en el medio): los
// productos quedarían vendidos dos veces. Vale una sola división, la de clave más chica (los dos equipos eligen la
// misma), y las ventas de la otra, o las que salieron de dividirlas, se anulan. «divididas»: las que llegaron.
void Stock::resolverDivisiones(const QStringList& divididas, ResultadoAplicar* r)
{
    QSet<QString> raices;
    for (const QString& uuid : divididas) {
        QString raiz = uuid;
        for (Division d = divisionDe(raiz); !d.origen.isEmpty(); d = divisionDe(raiz)) raiz = d.origen;
        if (raiz != uuid) raices.insert(raiz);
    }
    for (const QString& raiz : raices) {
        struct Venta { qint64 id; QString uuid; bool anulada; };
        QList<Venta> familia;
        QHash<QString, QString> gana;        // de cada venta dividida, la clave de la división que vale
        QSqlQuery q = consulta(db_, "SELECT id, uuid, anulada FROM operaciones WHERE uuid LIKE 'div-%' AND instr(uuid, ?) > 0", {raiz});
        while (q.next()) {
            familia.append({q.value(0).toLongLong(), q.value(1).toString(), !q.value(2).toString().isEmpty()});
            const Division d = divisionDe(familia.last().uuid);
            QString& clave = gana[d.origen];
            if (clave.isEmpty() || d.clave < clave) clave = d.clave;
        }
        for (const Venta& v : familia) {
            if (v.anulada) continue;
            bool vale = true;
            for (Division d = divisionDe(v.uuid); vale && !d.origen.isEmpty(); d = divisionDe(d.origen)) vale = gana.value(d.origen) == d.clave;
            if (vale) continue;
            QStringList ajustes;
            const QString error = anularSinConfirmar(v.id, &ajustes);
            if (!error.isEmpty()) throw ErrorBD(error.toStdString());
            r->aceptadas.removeAll(v.uuid);  // quedó distinta de como llegó: hay que devolverla
            r->ganadorasLocales << v.uuid << ajustes;
        }
    }
}

QStringList Stock::clientes() const
{
    QStringList lista;
    try {
        QSet<QString> vistos;                // «Juana Pérez» y «juana perez» son la misma: queda la última escrita
        QSqlQuery q = consulta(db_, "SELECT cliente FROM operaciones WHERE cliente != '' ORDER BY fecha DESC, id DESC");
        while (q.next()) {
            const QString nombre = q.value(0).toString(), clave = normalizarBusqueda(nombre);
            if (vistos.contains(clave)) continue;
            vistos.insert(clave);
            lista << nombre;
        }
        std::sort(lista.begin(), lista.end(), [](const QString& a, const QString& b) { return normalizarBusqueda(a) < normalizarBusqueda(b); });
    } catch (const std::exception&) {
    }
    return lista;
}

// ====================================================================== reportes y avisos

namespace {
// El día en que una operación cuenta: el suyo o, si fue una venta que se cobró después, el del cobro. Sin cobrar
// queda vacío y no entra en ningún período.
#define DIA_QUE_CUENTA "substr(CASE WHEN o.pendiente = 1 THEN o.cobrada ELSE o.fecha END, 1, 10)"

// Costo promedio (ponderado por cantidad) de cada producto, según las compras con costo cargado
QHash<QString, double> costosPromedio(const QSqlDatabase& db)
{
    QHash<QString, double> costos;
    QSqlQuery q = consulta(db,
        "SELECT i.producto_uuid, SUM(i.cantidad * i.precio_unitario) / SUM(i.cantidad) FROM operacion_items i "
        "JOIN operaciones o ON o.id = i.operacion_id "
        "WHERE o.tipo = 'compra' AND o.anulada = '' AND i.precio_unitario > 0 AND i.cantidad > 0 GROUP BY i.producto_uuid");
    while (q.next()) costos.insert(q.value(0).toString(), q.value(1).toDouble());
    return costos;
}

// Lo que costó en la última compra con el costo cargado (con dos de la misma hora, el más caro)
QHash<QString, double> ultimosCostos(const QSqlDatabase& db)
{
    QHash<QString, double> costos;
    QSqlQuery q = consulta(db,
        "SELECT i.producto_uuid, i.precio_unitario FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id "
        "WHERE o.tipo = 'compra' AND o.anulada = '' AND i.precio_unitario > 0 AND i.cantidad > 0 ORDER BY o.fecha, i.precio_unitario");
    while (q.next()) costos.insert(q.value(0).toString(), q.value(1).toDouble());
    return costos;
}

// «Ganancia %» cargada en cada producto (uuid del producto -> porcentaje sobre el costo). Solo si la columna
// sigue siendo de números y no se quitó; los valores negativos no cuentan.
QHash<QString, double> porcentajesGanancia(const QSqlDatabase& db)
{
    QHash<QString, double> porcentajes;
    QSqlQuery q = consulta(db,
        "SELECT p.uuid, v.valor FROM valores_extra v JOIN columnas c ON c.id = v.columna_id JOIN productos p ON p.id = v.producto_id "
        "WHERE c.uuid = ? AND c.borrado = 0 AND c.tipo = 'numero'", {QString::fromLatin1(UUID_COLUMNA_GANANCIA)});
    while (q.next()) {
        bool ok = false;
        const double pct = q.value(1).toString().toDouble(&ok);
        if (ok && pct >= 0) porcentajes.insert(q.value(0).toString(), pct);
    }
    return porcentajes;
}
}

double Stock::costoPromedio(qint64 productoId) const
{
    try {
        const QString uuid = valor(db_, "SELECT uuid FROM productos WHERE id = ?", {productoId}).toString();
        return costosPromedio(db_).value(uuid, 0.0);
    } catch (const std::exception&) {
        return 0;
    }
}

Reporte Stock::reporte(const QDate& desde, const QDate& hasta) const
{
    Reporte r;
    r.desde = desde;
    r.hasta = hasta;
    const QString d = desde.toString(Qt::ISODate), h = hasta.toString(Qt::ISODate);
    try {
        // fecha es «2026-11-13T17:05:00»: los primeros 10 caracteres son el día
        QSqlQuery q = consulta(db_,
            "SELECT o.tipo, COUNT(*), COALESCE(SUM(o.total), 0) FROM operaciones o "
            "WHERE " DIA_QUE_CUENTA " BETWEEN ? AND ? AND o.anulada = '' GROUP BY o.tipo", {d, h});
        while (q.next()) {
            if (q.value(0).toString() == QLatin1String("venta")) {
                r.cantidadVentas = q.value(1).toInt();
                r.ventas = aCentavos(q.value(2).toDouble());
            } else {
                r.compras = aCentavos(q.value(2).toDouble());
            }
        }

        QSqlQuery dias = consulta(db_,
            "SELECT " DIA_QUE_CUENTA ", SUM(o.total) FROM operaciones o WHERE o.tipo = 'venta' AND o.anulada = '' "
            "AND " DIA_QUE_CUENTA " BETWEEN ? AND ? GROUP BY 1 ORDER BY 1", {d, h});
        QMap<QString, double> meses;
        while (dias.next()) {
            const QString dia = dias.value(0).toString();
            const double importe = aCentavos(dias.value(1).toDouble());
            r.ventasPorDia.append({QDate::fromString(dia, Qt::ISODate), importe});
            meses[dia.left(7)] += importe;
        }
        for (auto it = meses.cbegin(); it != meses.cend(); ++it) r.ventasPorMes.append({it.key(), aCentavos(it.value())});

        // Lo vendido, producto por producto: para lo más vendido y la ganancia
        // El costo sale de la «Ganancia %» del producto si la tiene (precio = costo + %), si no del promedio de las compras
        const QHash<QString, double> costos = costosPromedio(db_);
        const QHash<QString, double> porcentajes = porcentajesGanancia(db_);
        // Si la venta tuvo descuento o recargo, el importe de cada producto se achica o se agranda en la misma
        // proporción (total / subtotal, con subtotal = total + descuento − recargo)
        QSqlQuery items = consulta(db_,
            "SELECT i.producto_uuid, MAX(i.nombre), SUM(i.cantidad), "
            "SUM(i.cantidad * i.precio_unitario * CASE WHEN (o.descuento > 0 OR o.recargo > 0) AND o.total + o.descuento - o.recargo > 0 "
            "THEN o.total / (o.total + o.descuento - o.recargo) ELSE 1 END) FROM operacion_items i "
            "JOIN operaciones o ON o.id = i.operacion_id WHERE o.tipo = 'venta' AND o.anulada = '' "
            "AND " DIA_QUE_CUENTA " BETWEEN ? AND ? GROUP BY i.producto_uuid", {d, h});
        while (items.next()) {
            const QString uuid = items.value(0).toString();
            ProductoVendido pv{items.value(1).toString(), items.value(2).toInt(), aCentavos(items.value(3).toDouble())};
            // El nombre de ahora, si el producto sigue existiendo (en la venta quedó el de ese momento)
            const QString actual = valor(db_, "SELECT nombre FROM productos WHERE uuid = ? AND borrado = 0", {uuid}).toString();
            if (!actual.isEmpty()) pv.nombre = actual;
            r.unidadesVendidas += pv.cantidad;
            if (porcentajes.contains(uuid)) {
                r.ventasConCosto += pv.importe;
                r.costoDeLoVendido += pv.importe * 100.0 / (100.0 + porcentajes.value(uuid));
            } else if (costos.contains(uuid)) {
                r.ventasConCosto += pv.importe;
                r.costoDeLoVendido += pv.cantidad * costos.value(uuid);
            } else {
                r.unidadesSinCosto += pv.cantidad;
            }
            r.masVendidos.append(pv);
        }
        std::sort(r.masVendidos.begin(), r.masVendidos.end(), [](const ProductoVendido& a, const ProductoVendido& b) {
            return a.cantidad != b.cantidad ? a.cantidad > b.cantidad : a.importe > b.importe;
        });
        if (r.masVendidos.size() > 10) r.masVendidos.resize(10);
        r.ventasConCosto = aCentavos(r.ventasConCosto);
        r.costoDeLoVendido = aCentavos(r.costoDeLoVendido);
        r.ganancia = aCentavos(r.ventasConCosto - r.costoDeLoVendido);
    } catch (const std::exception&) {
    }
    return r;
}

QList<Alerta> Stock::alertas(int diasVencimiento, const QDate& hoy) const
{
    QList<Alerta> lista;
    try {
        // Poco stock: solo los que tienen un mínimo cargado (y la columna sigue puesta)
        if (columnaActiva(CLAVE_STOCK_MIN)) {
            QSqlQuery q = consulta(db_,
                "SELECT id, nombre, cantidad, stock_minimo FROM productos WHERE borrado = 0 AND stock_minimo > 0 "
                "AND cantidad <= stock_minimo ORDER BY cantidad, nombre COLLATE NOCASE");
            while (q.next()) {
                const int cantidad = q.value(2).toInt();
                lista.append({Alerta::Tipo::StockBajo, q.value(0).toLongLong(), q.value(1).toString(),
                              cantidad == 0 ? QStringLiteral("sin stock (mínimo %1)").arg(q.value(3).toInt())
                                            : QStringLiteral("quedan %1 (mínimo %2)").arg(cantidad).arg(q.value(3).toInt())});
            }
        }
        // Vencidos y por vencer: solo si queda algo de ese producto
        if (columnaActiva(CLAVE_VENCIMIENTO)) {
            QSqlQuery q = consulta(db_,
                "SELECT id, nombre, vencimiento FROM productos WHERE borrado = 0 AND cantidad > 0 "
                "AND vencimiento IS NOT NULL AND vencimiento <> '' AND vencimiento <= ? ORDER BY vencimiento",
                {hoy.addDays(diasVencimiento).toString(Qt::ISODate)});
            while (q.next()) {
                const QDate vence = QDate::fromString(q.value(2).toString(), Qt::ISODate);
                if (!vence.isValid()) continue;
                const qint64 dias = hoy.daysTo(vence);
                if (dias < 0)
                    lista.append({Alerta::Tipo::Vencido, q.value(0).toLongLong(), q.value(1).toString(),
                                  QStringLiteral("venció el %1").arg(vence.toString(QStringLiteral("dd/MM/yyyy")))});
                else
                    lista.append({Alerta::Tipo::PorVencer, q.value(0).toLongLong(), q.value(1).toString(),
                                  dias == 0 ? QStringLiteral("vence hoy")
                                  : dias == 1 ? QStringLiteral("vence mañana")
                                              : QStringLiteral("vence en %1 días").arg(dias)});
            }
        }
    } catch (const std::exception&) {
    }
    return lista;
}

// ====================================================================== proveedores

namespace {
// «Molinos» y «MOLINOS» son el mismo proveedor: se escribe de una sola forma, siempre la misma
class Proveedores
{
public:
    void anotar(const QString& proveedor)
    {
        QString& nombre = escrito_[normalizarBusqueda(proveedor)];
        if (nombre.isEmpty() || proveedor < nombre) nombre = proveedor;
    }

    // Los que se consiguen en dos lados («SOL/LUNA», «SOL - LUNA», «SOL o LUNA») van con el primero, pero
    // solo si ese también está escrito solo en otro producto. Con el guion pegado tienen que existir los dos:
    // «SOL-LUNA» son dos, «Juan-Carlos» es uno aunque haya un «Juan»
    QString principal(const QString& entero, QString* otroProveedor = nullptr) const
    {
        static const QRegularExpression separador(QStringLiteral(" ?[/-] ?| [oO] "));
        for (auto cortes = separador.globalMatch(entero); cortes.hasNext();) {
            const auto corte = cortes.next();
            const QString primero = normalizarBusqueda(entero.left(corte.capturedStart())), otro = entero.mid(corte.capturedEnd());
            if (primero.isEmpty() || !escrito_.contains(primero)) continue;
            if (corte.capturedView() == u"-" && !escrito_.contains(normalizarBusqueda(otro))) continue;
            if (otroProveedor) *otroProveedor = otro;
            return escrito_.value(primero);
        }
        return escrito_.value(normalizarBusqueda(entero));
    }

private:
    QHash<QString, QString> escrito_;
};
}

// ====================================================================== qué comprar

namespace {
// Cuánto se vende sale de los últimos DIAS_VENTAS_PEDIDO días, pero contando solo los que el producto tuvo stock (o
// se vendió): si estuvo tres semanas agotado, esas semanas no dicen que no se venda. Para saberlo se deshacen los
// movimientos día por día desde hoy. Lo anulado no cuenta para nada, como si no hubiera pasado.
// Todo con enteros: el celular (Stock.kt) tiene que dar lo mismo.
class RitmoVentas
{
public:
    struct Ritmo { int vendidas = 0, dias = 0; };            // sin ventas, los dos en 0

    RitmoVentas(const QSqlDatabase& db, const QDate& hoy) : hoy_(hoy)
    {
        const QString desde = hoy.addDays(1 - Stock::DIAS_VENTAS_PEDIDO).toString(Qt::ISODate), hasta = hoy.toString(Qt::ISODate);
        // Se cuenta el día en que salió del stock, también si quedó pendiente de cobro
        QSqlQuery v = consulta(db,
            "SELECT i.producto_uuid, substr(o.fecha, 1, 10), SUM(i.cantidad) FROM operacion_items i "
            "JOIN operaciones o ON o.id = i.operacion_id WHERE o.tipo = 'venta' AND o.anulada = '' "
            "AND substr(o.fecha, 1, 10) BETWEEN ? AND ? GROUP BY 1, 2", {desde, hasta});
        while (v.next()) ventas_[v.value(0).toString()].insert(v.value(1).toString(), v.value(2).toInt());
        QSqlQuery m = consulta(db,
            "SELECT producto_uuid, substr(fecha, 1, 10), SUM(n) FROM ("
            "SELECT producto_uuid, fecha, delta AS n FROM ajustes_stock WHERE uuid NOT LIKE 'anul-%' "
            "UNION ALL SELECT i.producto_uuid, o.fecha, CASE o.tipo WHEN 'compra' THEN i.cantidad ELSE -i.cantidad END "
            "FROM operacion_items i JOIN operaciones o ON o.id = i.operacion_id WHERE o.anulada = '') GROUP BY 1, 2");
        while (m.next()) movimientos_[m.value(0).toString()].insert(m.value(1).toString(), m.value(2).toLongLong());
    }

    Ritmo de(const QString& uuid, int quedan) const
    {
        Ritmo r;
        const QHash<QString, int> suyas = ventas_.value(uuid);
        if (suyas.isEmpty()) return r;
        const QMap<QString, qint64> movidos = movimientos_.value(uuid);
        qint64 habia = quedan;                               // al terminar cada día, desde hoy para atrás
        for (int i = 0; i < Stock::DIAS_VENTAS_PEDIDO; ++i) {
            const QString dia = hoy_.addDays(-i).toString(Qt::ISODate);
            if (!movidos.isEmpty() && dia < movidos.firstKey()) break;      // todavía no lo tenía
            const int vendidas = suyas.value(dia);
            r.vendidas += vendidas;
            if (habia > 0 || vendidas > 0) ++r.dias;
            habia -= movidos.value(dia);
        }
        r.dias = qMax(r.dias, Stock::DIAS_MINIMOS_PEDIDO);
        return r;
    }

private:
    QDate hoy_;
    QHash<QString, QHash<QString, int>> ventas_;             // producto -> día -> unidades
    QHash<QString, QMap<QString, qint64>> movimientos_;      // producto -> día -> cuánto subió o bajó
};
}

QList<ProductoAPedir> Stock::queComprar(int semanas, const QDate& hoy) const
{
    QList<ProductoAPedir> lista;
    semanas = std::clamp(semanas, 1, 26);
    try {
        const bool conMinimo = columnaActiva(CLAVE_STOCK_MIN), conProveedor = columnaActiva(CLAVE_PROVEEDOR);
        const RitmoVentas ritmo(db_, hoy);
        Proveedores proveedores;
        QSqlQuery q = consulta(db_, "SELECT id, uuid, nombre, proveedor, cantidad, stock_minimo FROM productos WHERE borrado = 0");
        while (q.next()) {
            const QString uuid = q.value(1).toString();
            ProductoAPedir p;
            p.productoId = q.value(0).toLongLong();
            p.nombre = q.value(2).toString();
            if (conProveedor) p.proveedor = q.value(3).toString().simplified();
            proveedores.anotar(p.proveedor);
            p.quedan = q.value(4).toInt();
            if (conMinimo) p.minimo = qMax(0, q.value(5).toInt());

            qint64 hacenFalta = 0;
            const RitmoVentas::Ritmo r = ritmo.de(uuid, p.quedan);
            p.vendidas = r.vendidas;
            p.dias = r.dias;
            if (r.dias) hacenFalta = (qint64(r.vendidas) * semanas * 7 + r.dias - 1) / r.dias;     // para arriba
            if (p.minimo > 0) hacenFalta = qMax<qint64>(hacenFalta, qint64(p.minimo) + 1); // con el mínimo justo ya avisa
            if (hacenFalta <= p.quedan) continue;
            p.pedir = int(qMin<qint64>(hacenFalta - p.quedan, 99999));
            lista.append(p);
        }

        for (ProductoAPedir& p : lista) p.proveedor = proveedores.principal(p.proveedor, &p.otroProveedor);
        const auto clave = [](const ProductoAPedir& p) {
            return std::make_tuple(p.proveedor.isEmpty(), normalizarBusqueda(p.proveedor), normalizarBusqueda(p.nombre), p.nombre, p.productoId);
        };
        std::sort(lista.begin(), lista.end(), [&](const ProductoAPedir& a, const ProductoAPedir& b) { return clave(a) < clave(b); });
    } catch (const std::exception&) {
    }
    return lista;
}

// ====================================================================== rescatar lo que vence

double Stock::gananciaHabitual() const
{
    try {
        bool ok = false;
        const double pct = config(QStringLiteral("ganancia_habitual")).toDouble(&ok);
        return ok && pct > 0 ? pct : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

Resultado Stock::fijarGananciaHabitual(double porcentaje)
{
    try {
        fijarConfigLocal(QStringLiteral("ganancia_habitual"), porcentaje > 0 ? QString::number(porcentaje, 'g', 15) : QString());
        return {true, QString(), 0};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), 0};
    }
}

// El costo sale de la «Ganancia %» del producto o de las compras: el promedio o la última, lo que sea más caro, porque si
// aumentó, el promedio queda por debajo de lo que costó lo que hay. Si no hay ninguno, de la ganancia habitual. Con varios
// precios se usa el primero.
QList<ProductoPorVencer> Stock::porVencer(int dias, const QDate& hoy) const
{
    QList<ProductoPorVencer> lista;
    try {
        if (!columnaActiva(CLAVE_VENCIMIENTO)) return lista;
        const RitmoVentas ritmo(db_, hoy);
        const QHash<QString, double> costos = costosPromedio(db_), ultimos = ultimosCostos(db_), porcentajes = porcentajesGanancia(db_);
        const double habitual = gananciaHabitual();
        QHash<qint64, Precio> precios;
        QSqlQuery r = consulta(db_, "SELECT producto_id, presentacion, precio FROM precios WHERE precio > 0 ORDER BY producto_id, orden");
        while (r.next())
            if (!precios.contains(r.value(0).toLongLong())) precios.insert(r.value(0).toLongLong(), {r.value(1).toString(), r.value(2).toDouble()});

        QSqlQuery q = consulta(db_, "SELECT id, uuid, nombre, cantidad, vencimiento FROM productos WHERE borrado = 0 AND cantidad > 0 "
                                    "AND vencimiento IS NOT NULL AND vencimiento <> '' AND vencimiento <= ?",
                               {hoy.addDays(qBound(0, dias, 366)).toString(Qt::ISODate)});
        while (q.next()) {
            ProductoPorVencer p;
            p.productoId = q.value(0).toLongLong();
            const QString uuid = q.value(1).toString();
            p.nombre = q.value(2).toString();
            p.quedan = q.value(3).toInt();
            p.vence = q.value(4).toString();
            const auto faltan = diasParaVencer(p.vence, hoy);
            if (!faltan) continue;
            p.dias = *faltan;
            const RitmoVentas::Ritmo v = ritmo.de(uuid, p.quedan);
            const qint64 seVenden = p.dias > 0 && v.dias ? qint64(v.vendidas) * p.dias / v.dias : 0;
            p.sobran = int(qMax<qint64>(0, p.quedan - seVenden));

            const Precio precio = precios.value(p.productoId);
            p.presentacion = precio.presentacion;
            p.precio = precio.precio;
            if (porcentajes.contains(uuid)) p.costo = aCentavos(p.precio * 100.0 / (100.0 + porcentajes.value(uuid)));
            else if (costos.contains(uuid)) p.costo = aCentavos(qMax(costos.value(uuid), ultimos.value(uuid)));
            else if (habitual > 0 && p.precio > 0) {
                p.costo = aCentavos(p.precio * 100.0 / (100.0 + habitual));
                p.costoEstimado = true;
            }
            if (p.sobran > 0) p.oferta = ofertaSugerida(p.precio, p.costo, p.dias);
            lista.append(p);
        }
        const auto clave = [](const ProductoPorVencer& p) { return std::make_tuple(p.dias, normalizarBusqueda(p.nombre), p.nombre, p.productoId); };
        std::sort(lista.begin(), lista.end(), [&](const ProductoPorVencer& a, const ProductoPorVencer& b) { return clave(a) < clave(b); });
    } catch (const std::exception&) {
    }
    return lista;
}

// ====================================================================== cambiar precios en tanda

QList<CambioPrecio> Stock::preciosActuales() const
{
    QList<CambioPrecio> lista;
    try {
        const bool conProveedor = columnaActiva(CLAVE_PROVEEDOR), conCategoria = columnaActiva(CLAVE_CATEGORIA);
        Proveedores proveedores;                             // con todos los productos, como en qué comprar
        QHash<QString, QString> categorias;
        QSqlQuery p = consulta(db_, "SELECT proveedor, categoria FROM productos WHERE borrado = 0");
        while (p.next()) {
            if (conProveedor) proveedores.anotar(p.value(0).toString().simplified());
            const QString categoria = p.value(1).toString().simplified();
            QString& escrita = categorias[normalizarBusqueda(categoria)];
            if (escrita.isEmpty() || categoria < escrita) escrita = categoria;
        }
        QSqlQuery q = consulta(db_, "SELECT p.id, r.orden, p.nombre, r.presentacion, p.proveedor, p.categoria, r.precio FROM precios r "
                                    "JOIN productos p ON p.id = r.producto_id WHERE p.borrado = 0 AND r.precio > 0");
        while (q.next()) {
            CambioPrecio c;
            c.productoId = q.value(0).toLongLong();
            c.orden = q.value(1).toInt();
            c.producto = q.value(2).toString();
            c.presentacion = q.value(3).toString();
            if (conProveedor) c.proveedor = proveedores.principal(q.value(4).toString().simplified(), &c.otroProveedor);
            if (conCategoria) c.categoria = categorias.value(normalizarBusqueda(q.value(5).toString().simplified()));
            c.antes = c.despues = q.value(6).toDouble();
            lista.append(c);
        }
        const auto clave = [](const CambioPrecio& c) { return std::make_tuple(normalizarBusqueda(c.producto), c.producto, c.productoId, c.orden); };
        std::sort(lista.begin(), lista.end(), [&](const CambioPrecio& a, const CambioPrecio& b) { return clave(a) < clave(b); });
    } catch (const std::exception&) {
    }
    return lista;
}

Resultado Stock::cambiarPrecios(const QList<CambioPrecio>& cambios, const QString& detalle)
{
    try {
        Transaccion t(db_);
        QJsonArray hechos;                                   // para deshacer: [uuid, presentación, antes, después]
        QSet<qint64> productos;
        for (const CambioPrecio& c : cambios) {
            const double despues = aCentavos(c.despues);
            if (!(despues > 0)) return {false, QStringLiteral("El precio de «%1» no puede quedar en 0.").arg(c.producto), c.productoId};
            QSqlQuery q = consulta(db_, "SELECT r.precio, p.uuid FROM precios r JOIN productos p ON p.id = r.producto_id "
                                        "WHERE r.producto_id = ? AND r.orden = ? AND r.presentacion = ? AND p.borrado = 0",
                                   {c.productoId, c.orden, texto(c.presentacion)});
            if (!q.next() || q.value(0).toDouble() != c.antes)
                return {false, QStringLiteral("Mientras mirabas la lista cambió el precio de «%1». No se cambió ninguno: revisá la lista de nuevo.")
                                   .arg(c.producto), c.productoId};
            if (despues == c.antes) continue;
            consulta(db_, "UPDATE precios SET precio = ? WHERE producto_id = ? AND orden = ?", {despues, c.productoId, c.orden});
            productos.insert(c.productoId);
            hechos.append(QJsonArray{q.value(1).toString(), c.presentacion, c.antes, despues});
        }
        if (hechos.isEmpty()) return {false, QStringLiteral("No hay ningún precio para cambiar."), 0};
        for (qint64 id : productos) marcar("productos", id);
        const QJsonObject o{{"f", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"d", detalle}, {"p", hechos}};
        fijarConfigLocal(QStringLiteral("cambio_precios"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
        t.confirmar();
        return {true, QString(), 0};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), 0};
    }
}

CambioAnterior Stock::ultimoCambioPrecios() const
{
    try {
        const QJsonObject o = QJsonDocument::fromJson(config(QStringLiteral("cambio_precios")).toUtf8()).object();
        return {o.value(QLatin1String("f")).toString(), o.value(QLatin1String("d")).toString(), int(o.value(QLatin1String("p")).toArray().size())};
    } catch (const std::exception&) {
        return {};
    }
}

// Vuelve cada precio al que tenía, salvo los que se tocaron después (a mano, en el otro equipo o porque se borró)
PreciosDeshechos Stock::deshacerCambioPrecios()
{
    PreciosDeshechos r;
    try {
        Transaccion t(db_);
        const QJsonArray hechos = QJsonDocument::fromJson(config(QStringLiteral("cambio_precios")).toUtf8()).object().value(QLatin1String("p")).toArray();
        if (hechos.isEmpty()) {
            r.error = QStringLiteral("No hay ningún cambio de precios para deshacer.");
            return r;
        }
        QSet<qint64> productos, devueltos;                   // un precio ya devuelto no se vuelve a tocar
        for (const QJsonValue& v : hechos) {
            const QJsonArray h = v.toArray();
            QSqlQuery q = consulta(db_, "SELECT r.id, p.id FROM precios r JOIN productos p ON p.id = r.producto_id "
                                        "WHERE p.uuid = ? AND p.borrado = 0 AND r.presentacion = ? AND r.precio = ? ORDER BY r.orden",
                                   {h.at(0).toString(), texto(h.at(1).toString()), h.at(3).toDouble()});
            bool hay = q.next();
            while (hay && devueltos.contains(q.value(0).toLongLong())) hay = q.next();
            if (!hay) { ++r.distintos; continue; }
            devueltos.insert(q.value(0).toLongLong());
            consulta(db_, "UPDATE precios SET precio = ? WHERE id = ?", {h.at(2).toDouble(), q.value(0)});
            productos.insert(q.value(1).toLongLong());
            ++r.vueltos;
        }
        for (qint64 id : productos) marcar("productos", id);
        fijarConfigLocal(QStringLiteral("cambio_precios"), QString());
        t.confirmar();
        r.ok = true;
    } catch (const std::exception& e) {
        r = PreciosDeshechos{};
        r.error = QString::fromUtf8(e.what());
    }
    return r;
}

// ====================================================================== cierre de caja

namespace {
// Cada venta ya cobrada, con lo que importa para la caja
struct CobroCaja { QString cuando, anulada; bool efectivo, sinMedio; double total; };

QList<CobroCaja> cobrosDeCaja(const QSqlDatabase& db)
{
    QList<CobroCaja> lista;
    // Una pendiente entra en la caja cuando se cobra. Las que se reemplazaron al cobrarlas nunca se cobraron: no están
    QSqlQuery q = consulta(db, "SELECT CASE WHEN pendiente = 1 THEN cobrada ELSE fecha END, anulada, medio_pago, total FROM operaciones "
                               "WHERE tipo = 'venta' AND (pendiente = 0 OR cobrada != '') ORDER BY fecha, uuid");
    while (q.next()) {
        const QString medio = normalizarBusqueda(q.value(2).toString().simplified());
        lista.append({q.value(0).toString(), q.value(1).toString(), medio == QLatin1String("efectivo"), medio.isEmpty(), q.value(3).toDouble()});
    }
    return lista;
}

// La plata se mueve dos veces: entra al cobrar y sale si después se anula. Lo cobrado y anulado en el mismo período no
// cuenta; lo que se anula más tarde sigue contando acá y se descuenta en el período en que se devolvió.
MovimientoCaja sumarCaja(const QList<CobroCaja>& cobros, const QString& desde, const QString& hasta)
{
    MovimientoCaja m;
    for (const CobroCaja& c : cobros) {
        const bool entro = c.cuando > desde && c.cuando <= hasta;
        const bool salio = !c.anulada.isEmpty() && c.anulada > desde && c.anulada <= hasta;
        if (entro == salio) continue;
        if (c.efectivo && entro) { ++m.ventas; m.cobrado += c.total; }
        else if (c.efectivo && c.cuando <= desde) { ++m.devoluciones; m.devuelto += c.total; }
        else if (c.sinMedio && entro && c.anulada.isEmpty()) { ++m.ventasSinMedio; m.sinMedio += c.total; }
    }
    m.cobrado = aCentavos(m.cobrado);
    m.devuelto = aCentavos(m.devuelto);
    m.sinMedio = aCentavos(m.sinMedio);
    return m;
}
}

MovimientoCaja Stock::movimientoCaja(const QString& desde, const QString& hasta) const
{
    try {
        return sumarCaja(cobrosDeCaja(db_), desde, hasta);
    } catch (const std::exception&) {
        return {};
    }
}

Resultado Stock::cerrarCaja(const CierreCaja& c)
{
    for (double monto : {c.inicial, c.salidas, c.contado, c.queda})
        if (!(monto >= 0)) return {false, QStringLiteral("La plata no puede ser un número negativo."), 0};
    if (aCentavos(c.queda) > aCentavos(c.contado)) return {false, QStringLiteral("No puede quedar más plata de la que hay en la caja."), 0};
    try {
        Transaccion t(db_);
        const QString fecha = c.fecha.isEmpty() ? QDateTime::currentDateTime().toString(Qt::ISODate) : c.fecha;
        const double efectivo = sumarCaja(cobrosDeCaja(db_), c.desde, fecha).efectivo();
        const QSqlQuery q = consulta(db_, "INSERT INTO cierres_caja (uuid, desde, fecha, inicial, efectivo, salidas, contado, queda, nota) "
                                          "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                                     {uuidNuevo(), texto(c.desde), fecha, aCentavos(c.inicial), efectivo, aCentavos(c.salidas),
                                      aCentavos(c.contado), aCentavos(c.queda), texto(c.nota.simplified())});
        const qint64 id = q.lastInsertId().toLongLong();
        marcar("cierres_caja", id);
        t.confirmar();
        return {true, QString(), id};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), 0};
    }
}

QList<CierreCaja> Stock::cierresDeCaja(int limite) const
{
    QList<CierreCaja> lista;
    try {
        QSqlQuery q = consulta(db_, "SELECT id, uuid, desde, fecha, inicial, efectivo, salidas, contado, queda, nota FROM cierres_caja "
                                    "WHERE borrado = 0 ORDER BY fecha DESC, uuid LIMIT ?", {limite});
        while (q.next()) {
            CierreCaja c;
            c.id = q.value(0).toLongLong();
            c.uuid = q.value(1).toString();
            c.desde = q.value(2).toString();
            c.fecha = q.value(3).toString();
            c.inicial = q.value(4).toDouble();
            c.efectivo = q.value(5).toDouble();
            c.salidas = q.value(6).toDouble();
            c.contado = q.value(7).toDouble();
            c.queda = q.value(8).toDouble();
            c.nota = q.value(9).toString();
            lista << c;
        }
        if (lista.isEmpty()) return lista;
        const QList<CobroCaja> cobros = cobrosDeCaja(db_);
        for (CierreCaja& c : lista) c.efectivoAhora = sumarCaja(cobros, c.desde, c.fecha).efectivo();
    } catch (const std::exception&) {
    }
    return lista;
}

Resultado Stock::borrarCierre(qint64 id)
{
    try {
        Transaccion t(db_);
        if (!valor(db_, "SELECT id FROM cierres_caja WHERE id = ? AND borrado = 0", {id}).isValid())
            return {false, QStringLiteral("Ese cierre ya no existe."), id};
        consulta(db_, "UPDATE cierres_caja SET borrado = 1 WHERE id = ?", {id});
        marcar("cierres_caja", id);
        t.confirmar();
        return {true, QString(), id};
    } catch (const std::exception& e) {
        return {false, QString::fromUtf8(e.what()), id};
    }
}
