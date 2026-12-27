// Pruebas de la sincronización: dos bases (la «PC» y el «celular») que hablan por TCP en esta misma máquina.
#include "db.h"
#include "sincronizacion.h"
#include "util.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Producto producto(const QString& nombre, int cantidad = 0, const QString& codigo = {}, QList<Precio> precios = {})
{
    Producto p;
    p.nombre = nombre;
    p.cantidad = cantidad;
    p.codigo = codigo;
    p.precios = precios;
    p.categoria = QStringLiteral("Almacén");
    return p;
}

qint64 idDe(Stock& s, const QString& nombre)
{
    for (const Producto& p : s.listar()) if (p.nombre == nombre) return p.id;
    return 0;
}

Producto porNombre(Stock& s, const QString& nombre)
{
    for (const Producto& p : s.listar()) if (p.nombre == nombre) return p;
    return {};
}

// Lo que importa de una base, ordenado, para comparar la PC con el celular (los números internos son distintos en cada una)
QStringList resumen(Stock& s)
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
    l << QStringLiteral("operaciones|%1").arg(s.operaciones(1000).size());
    l.sort();
    return l;
}

// Con pinta de JPG (lo que mira el núcleo) y del tamaño pedido; distinta para cada semilla
QByteArray fotoDe(int semilla, int bytes = 2000)
{
    QByteArray f("\xFF\xD8\xFF", 3);
    QRandomGenerator azar(semilla);
    while (f.size() < bytes) f.append(char(azar.bounded(256)));
    return f;
}

struct ResultadoSinc {
    bool ok = false;
    QString mensaje;
    int recibidas = 0, enviadas = 0;
};

ResultadoSinc esperar(ClienteSinc& cli, const std::function<void()>& accion)
{
    QSignalSpy spy(&cli, &ClienteSinc::terminado);
    accion();
    if (!spy.wait(15000)) return {false, "sin respuesta", 0, 0};
    const QList<QVariant> a = spy.takeFirst();
    return {a[0].toBool(), a[1].toString(), a[2].toInt(), a[3].toInt()};
}

} // namespace

class TstSinc : public QObject
{
    Q_OBJECT

    // PC con servidor + celular emparejado, listos para sincronizar
    struct Escenario {
        Stock pc{":memory:"};
        Stock cel{":memory:"};
        ServidorSinc servidor{pc};
        ClienteSinc cliente{cel};
        QString dispPc;
        bool emparejar()
        {
            if (!servidor.iniciar(0, false)) return false;
            const QString cod = servidor.nuevoCodigo();
            QSignalSpy listo(&servidor, &ServidorSinc::sincronizado);
            const ResultadoSinc r = esperar(cliente, [&] { cliente.emparejar("127.0.0.1", servidor.puerto(), cod); });
            dispPc = pc.dispositivo();
            if (r.ok && listo.isEmpty()) listo.wait(5000);       // que la PC también haya terminado
            return r.ok;
        }
        ResultadoSinc sincronizar()
        {
            QSignalSpy listo(&servidor, &ServidorSinc::sincronizado);
            const ResultadoSinc r = esperar(cliente, [&] { cliente.sincronizar(dispPc); });
            if (r.ok && listo.isEmpty()) listo.wait(5000);
            return r;
        }
    };

private slots:
    // ---------------------------------------------------------------- emparejar
    void emparejarConCodigo()
    {
        Stock pc(":memory:"), cel(":memory:");
        ServidorSinc servidor(pc);
        QVERIFY(servidor.iniciar(0, false));
        ClienteSinc cliente(cel);

        // Sin código activo en la PC
        ResultadoSinc r = esperar(cliente, [&] { cliente.emparejar("127.0.0.1", servidor.puerto(), "123456"); });
        QVERIFY(!r.ok);
        QVERIFY2(r.mensaje.contains("código"), qPrintable(r.mensaje));

        // Código equivocado
        const QString cod = servidor.nuevoCodigo();
        QCOMPARE(cod.size(), 6);
        const QString malo = QString::number((cod.toInt() + 1) % 1000000).rightJustified(6, '0');
        r = esperar(cliente, [&] { cliente.emparejar("127.0.0.1", servidor.puerto(), malo); });
        QVERIFY(!r.ok);
        QVERIFY(cel.pares().isEmpty());
        QVERIFY(pc.pares().isEmpty());

        // Bien (con espacios, como se lee en pantalla)
        QSignalSpy emparejado(&servidor, &ServidorSinc::emparejado);
        r = esperar(cliente, [&] { cliente.emparejar("127.0.0.1", servidor.puerto(), cod.left(3) + " " + cod.mid(3)); });
        QVERIFY2(r.ok, qPrintable(r.mensaje));
        QCOMPARE(emparejado.count(), 1);
        QCOMPARE(cel.pares().size(), 1);
        QCOMPARE(pc.pares().size(), 1);
        QCOMPARE(cel.pares().first().secreto, pc.pares().first().secreto);   // la misma clave, sin que viaje
        QCOMPARE(cel.pares().first().dispositivo, pc.dispositivo());
        QVERIFY(servidor.codigo().isEmpty());                                // el código se usa una vez

        // Demasiados intentos con un código: se anula
        servidor.nuevoCodigo();
        ClienteSinc otro(cel);
        for (int i = 0; i < sinc::INTENTOS_CODIGO; ++i)
            esperar(otro, [&] { otro.emparejar("127.0.0.1", servidor.puerto(), "000000"); });
        QVERIFY(servidor.codigo().isEmpty() || servidor.codigo() == "000000");
    }

    void unCelularQuitadoNoSincronizaMas()
    {
        Escenario e;
        QVERIFY(e.emparejar());
        e.pc.eliminarPar(e.cel.dispositivo());                                 // en la PC se quitó el celular
        const ResultadoSinc r = e.sincronizar();
        QVERIFY(!r.ok);
        QVERIFY2(r.mensaje.contains("emparejado") || r.mensaje.contains("Emparej"), qPrintable(r.mensaje));
    }

    // ---------------------------------------------------------------- filas: productos y columnas
    void primeraSincronizacionYCambios()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, "A1", {{"500 g", 1900}, {"1000 g", 3500}}));
        e.pc.crear(producto("Sal", 5));
        e.cel.crear(producto("Yerba", 3, "Y1"));
        QVERIFY(e.emparejar());                    // emparejar ya sincroniza
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.cel.listar().size(), 3);
        QCOMPARE(e.pc.listar().size(), 3);
        QCOMPARE(e.cel.columnas().size(), 11);     // las de fábrica y «Ganancia %» no se duplican
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 10);
        QCOMPARE(porNombre(e.cel, "Avena").precios.size(), 2);
        QCOMPARE(porNombre(e.pc, "Yerba").codigo, QString("Y1"));

        // Sin cambios: no viaja nada
        ResultadoSinc r = e.sincronizar();
        QVERIFY2(r.ok, qPrintable(r.mensaje));
        QCOMPARE(r.recibidas, 0);
        QCOMPARE(r.enviadas, 0);

        // Cambios en los dos lados
        Producto avena = porNombre(e.pc, "Avena");
        avena.precios = {{"500 g", 2100}};
        avena.vencimiento = "2027-05-01";
        QVERIFY(e.pc.actualizar(avena).ok);
        Producto sal = porNombre(e.cel, "Sal");
        sal.nombre = "Sal fina";
        QVERIFY(e.cel.actualizar(sal).ok);
        QVERIFY(e.cel.eliminar(idDe(e.cel, "Yerba")).ok);
        e.pc.crear(producto("Café", 4));
        r = e.sincronizar();
        QVERIFY2(r.ok, qPrintable(r.mensaje));
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.pc.listar().size(), 3);         // Avena, Sal fina y Café; Yerba se borró en los dos
        QCOMPARE(porNombre(e.cel, "Avena").precios.first().precio, 2100.0);
        QCOMPARE(porNombre(e.cel, "Avena").vencimiento, QString("2027-05-01"));
        QVERIFY(e.pc.listar("sal fina").size() == 1);
        QVERIFY(e.pc.obtenerPorUuid(porNombre(e.cel, "Café").uuid).has_value());
    }

    void conflictoGanaElCambioMasNuevo()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10));
        QVERIFY(e.emparejar());

        Producto a = porNombre(e.pc, "Avena");
        a.nombre = "Avena (PC)";
        QVERIFY(e.pc.actualizar(a).ok);
        QTest::qWait(5);                           // el del celular es unos milisegundos más nuevo
        Producto b = porNombre(e.cel, "Avena");
        b.nombre = "Avena (celular)";
        QVERIFY(e.cel.actualizar(b).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.pc, "Avena (celular)").nombre, QString("Avena (celular)"));
        QCOMPARE(resumen(e.pc), resumen(e.cel));

        // y al revés: ahora el más nuevo es el de la PC
        a = porNombre(e.pc, "Avena (celular)");
        b = porNombre(e.cel, "Avena (celular)");
        b.nombre = "Avena B";
        QVERIFY(e.cel.actualizar(b).ok);
        QTest::qWait(5);
        a.nombre = "Avena A";
        QVERIFY(e.pc.actualizar(a).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.cel, "Avena A").nombre, QString("Avena A"));
        QCOMPARE(resumen(e.pc), resumen(e.cel));
    }

    void unProductoEliminadoSeVaEnLosDosLadosYLiberaElCodigo()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, "A1"));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.eliminar(idDe(e.pc, "Avena")).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.cel.listar().isEmpty());
        QVERIFY(e.cel.crear(producto("Otra avena", 1, "A1")).ok);              // el código quedó libre en el celular también
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.pc, "Otra avena").codigo, QString("A1"));
        QCOMPARE(resumen(e.pc), resumen(e.cel));
    }

    void elMismoCodigoCargadoEnLosDosLadosQuedaEnUnSoloProducto()
    {
        Escenario e;
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.crear(producto("Yerba de la PC", 1, "A1")).ok);
        QVERIFY(e.cel.crear(producto("Yerba del celular", 1, "A1")).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.pc.listar().size(), 2);
        QCOMPARE(resumen(e.pc), resumen(e.cel));                                // los dos ven lo mismo
        // se queda con el código el de uuid más chico (lo decide cualquiera de los dos lados igual); el otro queda sin código
        const Producto x = porNombre(e.pc, "Yerba de la PC"), y = porNombre(e.pc, "Yerba del celular");
        const Producto& conCodigo = x.uuid < y.uuid ? x : y;
        const Producto& sinCodigo = x.uuid < y.uuid ? y : x;
        QCOMPARE(conCodigo.codigo, QString("A1"));
        QVERIFY(sinCodigo.codigo.isEmpty());
        QVERIFY(e.sincronizar().ok);                                            // y no sigue cambiando
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.sincronizar().enviadas, 0);
    }

    // ---------------------------------------------------------------- columnas
    void lasColumnasPropiasYLoCargadoEnEllasViajan()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10));
        QVERIFY(e.emparejar());

        const qint64 marca = e.pc.agregarColumna("Marca", TipoColumna::Texto).id;
        const qint64 peso = e.pc.agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        Producto avena = porNombre(e.pc, "Avena");
        avena.extra = {{e.pc.columna(marca)->uuid, "Krocante"}, {e.pc.columna(peso)->uuid, "2,5"}};
        QVERIFY(e.pc.actualizar(avena).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.cel.columnas().size(), 13);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(porNombre(e.cel, "Avena").extra.size(), 2);
        QVERIFY(e.cel.listar("krocante").size() == 1);

        // el celular renombra la columna, cambia su orden y oculta otra
        qint64 idMarcaCel = 0;
        for (const Columna& c : e.cel.columnas()) if (c.nombre == "Marca") idMarcaCel = c.id;
        QVERIFY(idMarcaCel);
        QVERIFY(e.cel.renombrarColumna(idMarcaCel, "Marca comercial").ok);
        QVERIFY(e.cel.moverColumna(idMarcaCel, 0).ok);
        QVERIFY(e.cel.mostrarColumna(e.cel.columnaPorClave("proveedor")->id, false).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.pc.columnas().first().nombre, QString("Marca comercial"));
        QVERIFY(!e.pc.columnaPorClave("proveedor")->visible);

        // la PC elimina una columna propia: se va de los dos lados, con lo que tenía cargado
        QVERIFY(e.pc.eliminarColumna(peso).ok);
        // y quita una de fábrica opcional
        QVERIFY(e.pc.eliminarColumna(e.pc.columnaPorClave("medida_bolsa")->id).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.cel.columnas().size(), 11);
        QCOMPARE(porNombre(e.cel, "Avena").extra.size(), 1);
        QVERIFY(!e.cel.columnaActiva(CLAVE_MEDIDA));
        QCOMPARE(e.cel.columnasQuitadas().size(), 1);

        // volverla a poner en el celular también llega a la PC
        QVERIFY(e.cel.restaurarColumna(e.cel.columnasQuitadas().first().id).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.pc.columnaActiva(CLAVE_MEDIDA));
        QCOMPARE(resumen(e.pc), resumen(e.cel));
    }

    void lasColumnasEsencialesNoSeBorranPorSincronizacion()
    {
        Escenario e;
        QVERIFY(e.emparejar());
        // un dispositivo «malo» (o de otra versión) manda la columna «Nombre» como borrada: se ignora
        QJsonArray filas;
        filas << QJsonObject{{"t", "col"}, {"u", "col-nombre"}, {"mod", qint64(9999999999999)}, {"aut", "zzz"}, {"del", 1},
                             {"k", "nombre"}, {"n", "Nombre"}, {"tp", "texto"}, {"o", 1}, {"vis", 0}};
        const ResultadoAplicar r = e.pc.aplicarCambios(filas);
        QVERIFY(r.ok);
        QCOMPARE(r.ignoradas, 1);
        QVERIFY(e.pc.columnaActiva(CLAVE_NOMBRE));
    }

    // ---------------------------------------------------------------- stock
    void lasVentasYComprasDeLosDosLadosSeSuman()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        const qint64 idPc = idDe(e.pc, "Avena"), idCel = idDe(e.cel, "Avena");
        QCOMPARE(e.cel.obtener(idCel)->cantidad, 10);

        // sin sincronizar: cada lado hace lo suyo
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idPc, 3, "", 100}}).ok);       // -3
        QVERIFY(e.cel.registrarOperacion(TipoOperacion::Venta, {{idCel, 4, "", 100}}).ok);     // -4
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Compra, {{idPc, 5, "", 0}}).ok);        // +5
        QCOMPARE(e.pc.obtener(idPc)->cantidad, 12);
        QCOMPARE(e.cel.obtener(idCel)->cantidad, 6);

        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.pc.obtener(idPc)->cantidad, 8);                                              // 10 - 3 - 4 + 5 en los dos
        QCOMPARE(e.cel.obtener(idCel)->cantidad, 8);
        QCOMPARE(e.pc.operaciones().size(), 3);
        QCOMPARE(e.cel.operaciones().size(), 3);
        QCOMPARE(resumen(e.pc), resumen(e.cel));

        // sincronizar de nuevo no repite nada
        const ResultadoSinc otra = e.sincronizar();
        QVERIFY(otra.ok);
        QCOMPARE(otra.recibidas, 0);
        QCOMPARE(e.pc.obtener(idPc)->cantidad, 8);
        QCOMPARE(e.cel.operaciones().size(), 3);
        // el historial llegó completo, con sus renglones
        const auto ops = e.cel.operaciones();
        int unidades = 0;
        for (const Operacion& o : ops) for (const ItemOperacion& i : o.items) unidades += i.cantidad;
        QCOMPARE(unidades, 3 + 4 + 5);
    }

    void venderLoMismoEnLosDosLadosNoDejaStockNegativoYSeRecuerda()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 1, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        const qint64 idPc = idDe(e.pc, "Avena"), idCel = idDe(e.cel, "Avena");
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idPc, 1, "", 100}}).ok);       // la última unidad, en los dos lados
        QVERIFY(e.cel.registrarOperacion(TipoOperacion::Venta, {{idCel, 1, "", 100}}).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.pc.obtener(idPc)->cantidad, 0);                                              // se vendió una de más: se ve 0, no -1
        QCOMPARE(e.cel.obtener(idCel)->cantidad, 0);
        QVERIFY(!e.pc.registrarOperacion(TipoOperacion::Venta, {{idPc, 1, "", 100}}).ok);       // y no se puede vender más
        // pero se recuerda: una compra de 5 deja 4 (no 5) en los dos
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Compra, {{idPc, 5, "", 0}}).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.pc.obtener(idPc)->cantidad, 4);
        QCOMPARE(e.cel.obtener(idCel)->cantidad, 4);
    }

    void lasCorreccionesManualesTambienSeSincronizan()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 8));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.fijarCantidad(idDe(e.pc, "Avena"), 20).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 20);
        QVERIFY(e.cel.ajustar(idDe(e.cel, "Avena"), -2).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 18);
    }

    void editarUnProductoNoPisaLasVentasHechasMientrasTanto()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        const Producto abierto = porNombre(e.pc, "Avena");                       // la ventana de la PC lo abre: «Cantidad: 10»
        QVERIFY(e.cel.registrarOperacion(TipoOperacion::Venta, {{idDe(e.cel, "Avena"), 2, "", 100}}).ok);
        QVERIFY(e.sincronizar().ok);                                              // mientras tanto llega la venta del celular
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 8);
        Producto guardado = abierto;                                              // la persona guarda otros cambios, con «10» a la vista
        guardado.notas = "una nota";
        QVERIFY(e.pc.actualizar(guardado).ok);
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 8);                           // la venta no se pierde
        QCOMPARE(porNombre(e.pc, "Avena").notas, QString("una nota"));
    }

    void vendidoEnUnLadoYEliminadoEnElOtro()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        e.pc.crear(producto("Sal", 10, {}, {{"", 50}}));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.eliminar(idDe(e.pc, "Avena")).ok);
        QVERIFY(e.cel.registrarOperacion(TipoOperacion::Venta, {{idDe(e.cel, "Avena"), 1, "", 100}, {idDe(e.cel, "Sal"), 1, "", 50}}).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QCOMPARE(e.cel.listar().size(), 1);                                       // Avena se eliminó
        QCOMPARE(e.pc.operaciones().size(), 1);                                   // la venta quedó en el historial, con los dos renglones
        QCOMPARE(e.pc.operaciones().first().items.size(), 2);
        QCOMPARE(porNombre(e.pc, "Sal").cantidad, 9);
    }

    void aplicarDosVecesLoMismoNoDuplicaNada()
    {
        Stock origen(":memory:"), destino(":memory:");
        origen.crear(producto("Avena", 10, "A1", {{"500 g", 1900}}));
        const qint64 id = idDe(origen, "Avena");
        QVERIFY(origen.registrarOperacion(TipoOperacion::Venta, {{id, 3, "", 1900}}).ok);
        const QJsonArray todo = origen.cambiosDesde(0);
        QVERIFY(destino.aplicarCambios(todo).ok);
        QVERIFY(destino.aplicarCambios(todo).ok);
        QCOMPARE(destino.listar().size(), 1);
        QCOMPARE(destino.listar().first().cantidad, 7);
        QCOMPARE(destino.operaciones().size(), 1);
        QCOMPARE(destino.columnas().size(), 11);
        QCOMPARE(destino.listar().first().precios.size(), 1);
    }

    void unaFilaRotaSeIgnoraSinDanarElResto()
    {
        Stock s(":memory:");
        QJsonArray filas;
        filas << QJsonObject{{"t", "prod"}, {"u", ""}, {"mod", 1}, {"aut", "x"}, {"n", "Sin uuid"}};
        filas << QJsonObject{{"t", "prod"}, {"u", "p-1"}, {"mod", 5}, {"aut", "x"}, {"del", 0}, {"n", "  "}};      // sin nombre
        filas << QJsonObject{{"t", "prod"}, {"u", "p-2"}, {"mod", 5}, {"aut", "x"}, {"del", 0}, {"n", "Bueno"}, {"pr", QJsonArray{QJsonObject{{"p", "1 L"}, {"v", 900.0}}}}};
        filas << QJsonObject{{"t", "aj"}, {"u", "a-1"}, {"mod", 5}, {"aut", "x"}, {"pu", ""}, {"d", 3}};            // sin producto
        filas << QJsonObject{{"t", "algo-raro"}, {"u", "z"}};
        const ResultadoAplicar r = s.aplicarCambios(filas);
        QVERIFY(r.ok);
        QCOMPARE(r.ignoradas, 3);
        QCOMPARE(s.listar().size(), 1);
        QCOMPARE(s.listar().first().nombre, QString("Bueno"));
    }
    // ---------------------------------------------------------------- 2.10.0: anular, deshacer y datos de la venta
    void anularEnElCelularLlegaALaPc()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        const ResultadoOperacion v = e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 4, QString(), 100}},
                                                             {"Transferencia", "Juana", 50});
        QVERIFY(v.ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 6);
        const Operacion enCel = e.cel.operaciones().first();
        QCOMPARE(enCel.medioPago, QString("Transferencia"));       // medio de pago, cliente y descuento viajan
        QCOMPARE(enCel.cliente, QString("Juana"));
        QCOMPARE(enCel.descuento, 50.0);
        QCOMPARE(enCel.total, 350.0);

        QVERIFY(e.cel.anularOperacion(enCel.id).ok);
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 10);
        const ResultadoSinc r = e.sincronizar();
        QVERIFY2(r.ok, qPrintable(r.mensaje));
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 10);            // el stock volvió en la PC
        QVERIFY(e.pc.operaciones().first().estaAnulada());          // y la venta quedó anulada
        const QDate hoy = QDate::currentDate();
        QCOMPARE(e.pc.reporte(hoy, hoy).ventas, 0.0);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
        QVERIFY(e.sincronizar().ok);                                // no rebota ni se duplica
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 10);
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 10);
    }

    void recargoViajaEnPesos()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        DatosVenta d;
        d.descuento = 10; d.descuentoEnPorcentaje = true;            // 10 % de 400 = 40
        d.recargo = 25;
        QVERIFY(e.cel.registrarOperacion(TipoOperacion::Venta, {{idDe(e.cel, "Avena"), 4, QString(), 100}}, d).ok);
        QVERIFY(e.sincronizar().ok);
        const Operacion enPc = e.pc.operaciones().first();
        QCOMPARE(enPc.descuento, 40.0);
        QCOMPARE(enPc.recargo, 25.0);
        QCOMPARE(enPc.total, 385.0);
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 6);
    }

    void anularEnLosDosLadosDevuelveElStockUnaSolaVez()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10));
        QVERIFY(e.emparejar());
        e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 3, QString(), 100}});
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.pc.anularOperacion(e.pc.operaciones().first().id).ok);
        QVERIFY(e.cel.anularOperacion(e.cel.operaciones().first().id).ok);   // antes de sincronizar
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.pc, "Avena").cantidad, 10);            // no 13
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 10);
        QVERIFY(e.pc.operaciones().first().estaAnulada());
        QVERIFY(e.cel.operaciones().first().estaAnulada());
    }

    void unaVersionViejaRecibeLaAnulacionConElStockBien()
    {
        // La 2.9.x no conoce «anul»: lo ignora, pero recibe los ajustes y el stock le queda bien
        Stock pc(":memory:"), vieja(":memory:");
        pc.crear(producto("Avena", 10));
        pc.registrarOperacion(TipoOperacion::Venta, {{idDe(pc, "Avena"), 3, QString(), 100}}, {"Efectivo", "", 0});
        QVERIFY(vieja.aplicarCambios(pc.cambiosDesde(0)).ok);
        QCOMPARE(porNombre(vieja, "Avena").cantidad, 7);
        const qint64 hasta = pc.secuencia();
        QVERIFY(pc.anularOperacion(pc.operaciones().first().id).ok);
        QJsonArray filas;
        for (const QJsonValue& v : pc.cambiosDesde(hasta)) {
            QJsonObject o = v.toObject();
            for (const char* nuevo : {"anul", "mp", "cli", "desc"}) o.remove(QLatin1String(nuevo));   // como si no los entendiera
            filas.append(o);
        }
        QVERIFY(vieja.aplicarCambios(filas).ok);
        QCOMPARE(porNombre(vieja, "Avena").cantidad, 10);
        QVERIFY(!vieja.operaciones().first().estaAnulada());
    }

    // ---------------------------------------------------------------- 2.14.0: ventas pendientes de cobro
    static DatosVenta pendienteDe(const QString& cliente)
    {
        DatosVenta d;
        d.pendiente = true;
        d.cliente = cliente;
        return d;
    }

    void pendienteEnLaPcSeCobraEnElCelular()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 4, QString(), 100}}, pendienteDe("Juana")).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(porNombre(e.cel, "Avena").cantidad, 6);
        QCOMPARE(e.cel.pendientesDeCobro().size(), 1);
        const QDate hoy = QDate::currentDate();
        QCOMPARE(e.cel.reporte(hoy, hoy).ventas, 0.0);

        QVERIFY(e.cel.cobrarOperaciones({e.cel.pendientesDeCobro().first().id}, "Efectivo").ok);
        QVERIFY(e.sincronizar().ok);
        for (Stock* s : {&e.pc, &e.cel}) {
            QVERIFY(s->pendientesDeCobro().isEmpty());
            QCOMPARE(s->operaciones().first().medioPago, QString("Efectivo"));
            QCOMPARE(s->reporte(hoy, hoy).ventas, 400.0);
            QCOMPARE(porNombre(*s, "Avena").cantidad, 6);
        }
        QCOMPARE(e.sincronizar().recibidas, 0);                     // no rebota
    }

    void cobradaEnLosDosLadosQuedaConUnSoloCobro()
    {
        for (const bool primeroLaPc : {true, false}) {
            Escenario e;
            e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
            QVERIFY(e.emparejar());
            QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 1, QString(), 100}}, pendienteDe("Juana")).ok);
            QVERIFY(e.sincronizar().ok);
            Stock& primero = primeroLaPc ? e.pc : e.cel;
            Stock& segundo = primeroLaPc ? e.cel : e.pc;
            QVERIFY(primero.cobrarOperaciones({primero.operaciones().first().id}, "Transferencia").ok);
            QTest::qWait(1100);                                     // la hora se guarda en segundos
            QVERIFY(segundo.cobrarOperaciones({segundo.operaciones().first().id}, "Efectivo").ok);
            QVERIFY(e.sincronizar().ok);
            QCOMPARE(e.pc.operaciones().first().medioPago, QString("Transferencia"));    // vale el primero
            QCOMPARE(e.cel.operaciones().first().medioPago, QString("Transferencia"));
            QCOMPARE(e.pc.operaciones().first().cobrada, e.cel.operaciones().first().cobrada);
            const QDate hoy = QDate::currentDate();
            QCOMPARE(e.pc.reporte(hoy, hoy).ventas, 100.0);
            QCOMPARE(e.sincronizar().recibidas, 0);
        }
    }

    void cobradaDeUnLadoYAnuladaDelOtroQuedaAnuladaEnLosDos()
    {
        for (const bool cobraLaPc : {true, false}) {
            Escenario e;
            e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
            QVERIFY(e.emparejar());
            QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 1, QString(), 100}}, pendienteDe("Juana")).ok);
            QVERIFY(e.sincronizar().ok);
            Stock& cobra = cobraLaPc ? e.pc : e.cel;
            Stock& anula = cobraLaPc ? e.cel : e.pc;
            QVERIFY(cobra.cobrarOperaciones({cobra.operaciones().first().id}, "Efectivo").ok);
            QVERIFY(anula.anularOperacion(anula.operaciones().first().id).ok);
            QVERIFY(e.sincronizar().ok);
            const QDate hoy = QDate::currentDate();
            for (Stock* s : {&e.pc, &e.cel}) {
                QVERIFY(s->operaciones().first().estaAnulada());
                QCOMPARE(s->operaciones().first().medioPago, QString("Efectivo"));
                QCOMPARE(s->reporte(hoy, hoy).ventas, 0.0);
                QCOMPARE(porNombre(*s, "Avena").cantidad, 10);
            }
            QCOMPARE(e.sincronizar().recibidas, 0);
        }
    }

    // 2.15.0: cobrar por partes o con recargo
    void divididaEnUnLadoLlegaIgualAlOtro()
    {
        for (const bool enLaPc : {true, false}) {
            Escenario e;
            e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
            e.pc.crear(producto("Maní", 10, {}, {{"", 300}}));
            QVERIFY(e.emparejar());
            QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 2, QString(), 100}, {idDe(e.pc, "Maní"), 1, QString(), 300}},
                                            pendienteDe("Juana")).ok);
            QVERIFY(e.sincronizar().ok);
            Stock& cobra = enLaPc ? e.pc : e.cel;
            QVERIFY(cobra.cobrar({{cobra.pendientesDeCobro().first().id, {1}}}, "Crédito", 10, true).ok);
            QVERIFY(e.sincronizar().ok);
            const QDate hoy = QDate::currentDate();
            for (Stock* s : {&e.pc, &e.cel}) {
                QCOMPARE(s->reporte(hoy, hoy).ventas, 330.0);
                QCOMPARE(s->pendientesDeCobro().size(), 1);
                QCOMPARE(s->pendientesDeCobro().first().total, 200.0);
                QCOMPARE(porNombre(*s, "Avena").cantidad, 8);
                QCOMPARE(porNombre(*s, "Maní").cantidad, 9);
                QCOMPARE(s->operaciones().size(), 3);
            }
            QCOMPARE(e.sincronizar().recibidas, 0);
        }
    }

    void divididaIgualEnLosDosLadosQuedaUnaSola()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        e.pc.crear(producto("Maní", 10, {}, {{"", 300}}));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 2, QString(), 100}, {idDe(e.pc, "Maní"), 1, QString(), 300}},
                                        pendienteDe("Juana")).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.pc.cobrar({{e.pc.pendientesDeCobro().first().id, {1}}}, "Transferencia").ok);
        QTest::qWait(1100);
        QVERIFY(e.cel.cobrar({{e.cel.pendientesDeCobro().first().id, {1}}}, "Efectivo").ok);
        QVERIFY(e.sincronizar().ok);
        const QDate hoy = QDate::currentDate();
        for (Stock* s : {&e.pc, &e.cel}) {
            QCOMPARE(s->operaciones().size(), 3);
            QCOMPARE(s->reporte(hoy, hoy).ventas, 300.0);
            QCOMPARE(s->pendientesDeCobro().size(), 1);
            QCOMPARE(porNombre(*s, "Avena").cantidad, 8);
            QCOMPARE(porNombre(*s, "Maní").cantidad, 9);
            for (const Operacion& o : s->operaciones()) if (!o.cobrada.isEmpty()) QCOMPARE(o.medioPago, QString("Transferencia"));
        }
        QCOMPARE(e.sincronizar().recibidas, 0);
    }

    void divididaDistintoEnLosDosLadosNoDuplicaNada()
    {
        // En la PC se cobra el primer producto y en el celular el segundo (y ahí, además, se vuelve a dividir)
        for (const bool alReves : {true, false}) {
            Escenario e;
            e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
            e.pc.crear(producto("Maní", 10, {}, {{"", 300}}));
            e.pc.crear(producto("Nuez", 10, {}, {{"", 50}}));
            QVERIFY(e.emparejar());
            QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 2, QString(), 100}, {idDe(e.pc, "Maní"), 1, QString(), 300},
                                                                   {idDe(e.pc, "Nuez"), 1, QString(), 50}}, pendienteDe("Juana")).ok);
            QVERIFY(e.sincronizar().ok);
            Stock& uno = alReves ? e.cel : e.pc;
            Stock& otro = alReves ? e.pc : e.cel;
            QVERIFY(uno.cobrar({{uno.pendientesDeCobro().first().id, {0}}}, "Efectivo").ok);
            QVERIFY(otro.cobrar({{otro.pendientesDeCobro().first().id, {1}}}, "Efectivo").ok);
            QVERIFY(otro.cobrar({{otro.pendientesDeCobro().first().id, {1}}}, "Efectivo").ok);
            QVERIFY(e.sincronizar().ok);
            QVERIFY(e.sincronizar().ok);
            const QDate hoy = QDate::currentDate();
            QStringList vigentes[2];
            int n = 0;
            for (Stock* s : {&e.pc, &e.cel}) {
                QCOMPARE(porNombre(*s, "Avena").cantidad, 8);       // vendidos una sola vez
                QCOMPARE(porNombre(*s, "Maní").cantidad, 9);
                QCOMPARE(porNombre(*s, "Nuez").cantidad, 9);
                double debe = 0;
                for (const Operacion& o : s->pendientesDeCobro()) debe += o.total;
                QCOMPARE(s->reporte(hoy, hoy).ventas + debe, 550.0);    // cobrado + lo que falta = lo que se llevó
                for (const Operacion& o : s->operaciones()) if (!o.estaAnulada()) vigentes[n] << o.uuid;
                vigentes[n++].sort();
            }
            QCOMPARE(vigentes[0], vigentes[1]);
            QCOMPARE(e.sincronizar().recibidas, 0);
        }
    }

    void divididaDeUnLadoYCobradaEnteraDelOtro()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, {}, {{"", 100}}));
        e.pc.crear(producto("Maní", 10, {}, {{"", 300}}));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 2, QString(), 100}, {idDe(e.pc, "Maní"), 1, QString(), 300}},
                                        pendienteDe("Juana")).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.pc.cobrar({{e.pc.pendientesDeCobro().first().id, {1}}}, "Efectivo").ok);
        QVERIFY(e.cel.cobrarOperaciones({e.cel.pendientesDeCobro().first().id}, "Efectivo").ok);
        QVERIFY(e.sincronizar().ok);
        const QDate hoy = QDate::currentDate();
        for (Stock* s : {&e.pc, &e.cel}) {                          // vale la división: lo que falta se puede volver a cobrar
            QCOMPARE(s->reporte(hoy, hoy).ventas, 300.0);
            QCOMPARE(s->pendientesDeCobro().size(), 1);
            QCOMPARE(porNombre(*s, "Avena").cantidad, 8);
            QCOMPARE(porNombre(*s, "Maní").cantidad, 9);
        }
        QCOMPARE(e.sincronizar().recibidas, 0);
    }

    void alActualizarseSeCompletaUnaPendienteQueLlegoAntes()
    {
        // La versión vieja no entiende «pend»: la guarda como una venta común. Al actualizarse la vuelve a mandar y el
        // otro, que sabe que es pendiente, se la devuelve completa. Vale para la PC y para el celular
        QTemporaryDir dir;
        const QString ruta = dir.filePath("vieja.db");
        Stock otro(":memory:");
        otro.crear(producto("Avena", 10));
        QVERIFY(otro.registrarOperacion(TipoOperacion::Venta, {{idDe(otro, "Avena"), 3, QString(), 100}}, pendienteDe("Juana")).ok);
        QVERIFY(otro.registrarOperacion(TipoOperacion::Venta, {{idDe(otro, "Avena"), 1, QString(), 100}}, {"Efectivo", "Ana", 0}).ok);
        const QDate hoy = QDate::currentDate();
        qint64 enviado = 0;
        {
            Stock vieja(ruta);
            QJsonArray filas;
            for (const QJsonValue& v : otro.cambiosDesde(0)) {
                QJsonObject o = v.toObject();
                o.remove(QLatin1String("pend"));
                filas.append(o);
            }
            QVERIFY(vieja.aplicarCambios(filas).ok);
            QCOMPARE(vieja.reporte(hoy, hoy).ventas, 400.0);
            enviado = vieja.secuencia();
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "vieja");     // como la dejó la 2.13
            db.setDatabaseName(ruta);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("ALTER TABLE operaciones DROP COLUMN pendiente"));
            QVERIFY(q.exec("ALTER TABLE operaciones DROP COLUMN cobrada"));
            db.close();
        }
        QSqlDatabase::removeDatabase("vieja");
        {
            Stock nueva(ruta);
            const QJsonArray salen = nueva.cambiosDesde(enviado);
            QCOMPARE(salen.size(), 2);
            const ResultadoAplicar r = otro.aplicarCambios(salen);
            QVERIFY(r.ok);
            QCOMPARE(r.ganadorasLocales.size(), 1);                 // solo la pendiente; la común ya estaba bien
            QCOMPARE(r.aplicadas, 0);
            QCOMPARE(otro.pendientesDeCobro().size(), 1);
            const ResultadoAplicar vuelta = nueva.aplicarCambios(otro.filasPorUuid(r.ganadorasLocales));
            QVERIFY(vuelta.ok);
            QVERIFY(vuelta.ganadorasLocales.isEmpty());
            QCOMPARE(nueva.operaciones().size(), 2);
            QCOMPARE(nueva.pendientesDeCobro().size(), 1);
            QCOMPARE(nueva.cantidadSinCobrar(), 1);
            QCOMPARE(nueva.reporte(hoy, hoy).ventas, 100.0);
            QCOMPARE(porNombre(nueva, "Avena").cantidad, 6);
            enviado = nueva.secuencia();
        }
        Stock otraVez(ruta);                                        // una sola vez, no cada vez que se abre
        QCOMPARE(otraVez.cambiosDesde(enviado).size(), 0);
    }

    void deshacerEliminarLlegaAlOtroLado()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10, "A1", {{"500 g", 1900}, {"1 kg", 3500}}));
        QVERIFY(e.emparejar());
        const Producto antes = porNombre(e.pc, "Avena");
        QVERIFY(e.pc.eliminar(antes.id).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.cel.listar().isEmpty());                          // el celular ya se enteró del borrado
        QVERIFY(e.pc.restaurar(antes).ok);
        QVERIFY(e.sincronizar().ok);
        const Producto enCel = porNombre(e.cel, "Avena");
        QCOMPARE(enCel.uuid, antes.uuid);
        QCOMPARE(enCel.cantidad, 10);
        QCOMPARE(enCel.codigo, QString("A1"));
        QCOMPARE(enCel.precios.size(), 2);
        QCOMPARE(resumen(e.pc), resumen(e.cel));
    }

    void losCierresDeCajaViajan()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10));
        QVERIFY(e.emparejar());
        QVERIFY(e.pc.registrarOperacion(TipoOperacion::Venta, {{idDe(e.pc, "Avena"), 1, QString(), 1500.5}}, {"Efectivo", "", 0}).ok);
        CierreCaja c;
        c.desde = "2020-01-01T00:00:00";
        c.inicial = 1000;
        c.salidas = 100;
        c.contado = 2400;
        c.queda = 1000;
        c.nota = "Faltó cambio";
        QVERIFY(e.pc.cerrarCaja(c).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(e.cel.cierresDeCaja().size(), 1);
        const CierreCaja a = e.pc.cierresDeCaja().first(), b = e.cel.cierresDeCaja().first();
        QCOMPARE(b.uuid, a.uuid);
        QCOMPARE(b.desde, a.desde);
        QCOMPARE(b.fecha, a.fecha);
        QCOMPARE(b.efectivo, 1500.5);
        QCOMPARE(b.efectivoAhora, 1500.5);
        QCOMPARE(b.diferencia(), -0.5);
        QCOMPARE(b.queda, 1000.0);
        QCOMPARE(b.nota, a.nota);
        // Se borra en el celular y se va de la PC; no vuelve
        QVERIFY(e.cel.borrarCierre(b.id).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(e.pc.cierresDeCaja().isEmpty());
        const ResultadoSinc r = e.sincronizar();
        QVERIFY(r.ok);
        QCOMPARE(r.recibidas + r.enviadas, 0);
        QVERIFY(e.cel.cierresDeCaja().isEmpty());
    }

    void alActualizarseLleganLosCierresQueYaHabianPasado()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("vieja.db");
        Stock otro(":memory:");
        CierreCaja c;
        c.contado = 500;
        QVERIFY(otro.cerrarCaja(c).ok);
        c.contado = 800;
        QVERIFY(otro.cerrarCaja(c).ok);
        QVERIFY(otro.borrarCierre(otro.cierresDeCaja().first().id).ok);
        const auto sql = [&ruta](const QString& sentencia) {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "vieja");
                db.setDatabaseName(ruta);
                QVERIFY(db.open());
                QVERIFY(QSqlQuery(db).exec(sentencia));
                db.close();
            }
            QSqlDatabase::removeDatabase("vieja");
        };
        qint64 enviado = 0;
        {
            Stock vieja(ruta);
            enviado = vieja.secuencia();
        }
        sql("DROP TABLE cierres_caja");                             // como la dejó la 2.16
        {
            Stock sola(ruta);                                       // sin equipos emparejados no pide nada
            QCOMPARE(sola.cambiosDesde(enviado).size(), 0);
            Par p;
            p.dispositivo = otro.dispositivo();
            p.nombre = "Celular";
            p.secreto = "x";
            sola.guardarPar(p);
        }
        sql("DROP TABLE cierres_caja");
        {
            Stock nueva(ruta);
            const QJsonArray salen = nueva.cambiosDesde(enviado);
            QCOMPARE(salen.size(), 1);
            QVERIFY(nueva.cierresDeCaja().isEmpty());               // el pedido no es un cierre
            const ResultadoAplicar r = otro.aplicarCambios(salen);
            QVERIFY(r.ok);
            QCOMPARE(r.aplicadas, 0);
            QCOMPARE(r.ganadorasLocales.size(), 2);                 // también el borrado
            QCOMPARE(otro.cierresDeCaja().size(), 1);
            const ResultadoAplicar vuelta = nueva.aplicarCambios(otro.filasPorUuid(r.ganadorasLocales));
            QVERIFY(vuelta.ok && vuelta.ganadorasLocales.isEmpty());
            QCOMPARE(nueva.cierresDeCaja().size(), 1);
            QCOMPARE(nueva.cierresDeCaja().first().uuid, otro.cierresDeCaja().first().uuid);
            QVERIFY(otro.aplicarCambios(salen).ganadorasLocales.isEmpty());      // si vuelve a llegar, no contesta de nuevo
            enviado = nueva.secuencia();
        }
        Stock otraVez(ruta);                                        // una sola vez, no cada vez que se abre
        QCOMPARE(otraVez.cambiosDesde(enviado).size(), 0);
    }
    void lasFotosViajan()
    {
        Escenario e;
        e.pc.crear(producto("Avena", 10));
        e.pc.crear(producto("Sal", 10));
        QVERIFY(e.pc.fijarFoto(idDe(e.pc, "Avena"), fotoDe(1)).ok);
        QVERIFY(e.emparejar());
        const auto pc = [&e](const char* n) { return e.pc.foto(idDe(e.pc, n)); };
        const auto cel = [&e](const char* n) { return e.cel.foto(idDe(e.cel, n)); };
        QCOMPARE(cel("Avena"), fotoDe(1));
        // Se saca en el celular y llega a la PC
        QVERIFY(e.cel.fijarFoto(idDe(e.cel, "Sal"), fotoDe(2)).ok);
        ResultadoSinc r = e.sincronizar();
        QCOMPARE(r.enviadas, 1);
        QCOMPARE(r.recibidas, 0);
        QCOMPARE(pc("Sal"), fotoDe(2));
        // Las dos cambian la misma: gana la última
        QVERIFY(e.cel.fijarFoto(idDe(e.cel, "Avena"), fotoDe(3)).ok);
        QTest::qWait(3);
        QVERIFY(e.pc.fijarFoto(idDe(e.pc, "Avena"), fotoDe(4)).ok);
        QVERIFY(e.sincronizar().ok);
        QCOMPARE(pc("Avena"), fotoDe(4));
        QCOMPARE(cel("Avena"), fotoDe(4));
        // Se quita en uno y se va del otro
        QVERIFY(e.pc.fijarFoto(idDe(e.pc, "Sal"), {}).ok);
        QVERIFY(e.sincronizar().ok);
        QVERIFY(cel("Sal").isEmpty() && !e.cel.conFoto().contains(idDe(e.cel, "Sal")));
        r = e.sincronizar();
        QVERIFY(r.ok);
        QCOMPARE(r.recibidas + r.enviadas, 0);
    }

    // Más de las que entran en una sincronización (4 vueltas de 6 MB): el resto llega en la siguiente, sin perder ninguna
    void muchasFotosVanEnTandas()
    {
        for (const bool delCelular : {true, false}) {
            Escenario e;
            Stock& origen = delCelular ? e.cel : e.pc;
            Stock& destino = delCelular ? e.pc : e.cel;
            const int cuantas = 200;
            for (int i = 0; i < cuantas; ++i)
                QVERIFY(origen.fijarFoto(origen.crear(producto(QStringLiteral("P%1").arg(i), 1)).id, fotoDe(i, 100000)).ok);
            QVERIFY(e.emparejar());
            const int primera = int(destino.conFoto().size());
            QVERIFY2(primera > 100 && primera < cuantas, qPrintable(QString::number(primera)));
            QCOMPARE(destino.listar().size(), cuantas);
            QVERIFY(e.sincronizar().ok);
            QCOMPARE(int(destino.conFoto().size()), cuantas);
            for (int i = 0; i < cuantas; i += 7) QCOMPARE(destino.foto(idDe(destino, QStringLiteral("P%1").arg(i))), fotoDe(i, 100000));
            const ResultadoSinc r = e.sincronizar();
            QCOMPARE(r.recibidas + r.enviadas, 0);
        }
    }

    void laFotoQueFaltaSePideYMientrasQuedaLaAnterior()
    {
        Stock a(":memory:"), b(":memory:");
        const qint64 id = a.crear(producto("Avena", 1)).id;
        QVERIFY(a.fijarFoto(id, fotoDe(1)).ok);
        QVERIFY(b.aplicarCambios(a.cambiosDesde(0)).ok);
        const qint64 idB = idDe(b, "Avena");
        const qint64 version = b.conFoto().value(idB);
        QTest::qWait(3);
        QVERIFY(a.fijarFoto(id, fotoDe(2)).ok);
        // Llega la noticia sin la foto
        QJsonArray filas;
        for (const QJsonValue& v : a.cambiosDesde(0)) {
            QJsonObject o = v.toObject();
            o.remove("d");
            if (o.value("t") == "foto") filas << o;
        }
        QCOMPARE(filas.size(), 1);
        ResultadoAplicar r = b.aplicarCambios(filas);
        QCOMPARE(r.aplicadas, 0);
        QCOMPARE(r.ganadorasLocales.size(), 1);                     // el pedido
        QCOMPARE(b.foto(idB), fotoDe(1));
        const qint64 mientras = b.conFoto().value(idB);
        const QJsonArray pedido = b.filasPorUuid(r.ganadorasLocales);
        QCOMPARE(pedido.size(), 1);
        QCOMPARE(b.cambiosDesde(b.secuencia()).size(), 1);          // y lo sigue pidiendo en cada sincronización
        r = b.aplicarCambios(filas);                                // la misma noticia de nuevo: no insiste en el momento
        QVERIFY(r.ganadorasLocales.isEmpty());
        // Uno que tampoco la tiene no contesta nada; el que la tiene, la manda
        Stock c(":memory:");
        QVERIFY(c.aplicarCambios(pedido).ganadorasLocales.isEmpty());
        r = a.aplicarCambios(pedido);
        QCOMPARE(r.ganadorasLocales.size(), 1);
        r = b.aplicarCambios(a.filasPorUuid(r.ganadorasLocales));
        QCOMPARE(r.aplicadas, 1);
        QVERIFY(r.ganadorasLocales.isEmpty());
        QCOMPARE(b.foto(idB), fotoDe(2));
        QVERIFY(mientras != version && b.conFoto().value(idB) != mientras);
        QCOMPARE(b.cambiosDesde(b.secuencia()).size(), 0);
        // Algo que no es una foto no se guarda
        QJsonObject mala = filas.first().toObject();
        mala["mod"] = mala.value("mod").toInteger() + 5000;
        mala["d"] = QString::fromLatin1(QByteArray("cualquier cosa").toBase64());
        QCOMPARE(b.aplicarCambios({mala}).ignoradas, 1);
        QCOMPARE(b.foto(idB), fotoDe(2));
    }
};

QTEST_MAIN(TstSinc)
#include "tst_sinc.moc"
