#include "util.h"
#include <QtTest>

class TstUtil : public QObject
{
    Q_OBJECT
private slots:
    void parsearPrecio_data()
    {
        QTest::addColumn<QString>("texto");
        QTest::addColumn<bool>("valido");
        QTest::addColumn<double>("valor");
        QTest::newRow("entero") << "4000" << true << 4000.0;
        QTest::newRow("con signo y miles") << "$ 4.000" << true << 4000.0;
        QTest::newRow("argentino") << "1.500,50" << true << 1500.5;
        QTest::newRow("coma decimal") << "1500,5" << true << 1500.5;
        QTest::newRow("punto decimal") << "1500.5" << true << 1500.5;
        QTest::newRow("vacío") << "" << false << 0.0;
        QTest::newRow("texto") << "abc" << false << 0.0;
        QTest::newRow("negativo") << "-5" << false << 0.0;
        QTest::newRow("dos comas") << "1,5,3" << false << 0.0;
    }
    void parsearPrecio()
    {
        QFETCH(QString, texto);
        QFETCH(bool, valido);
        QFETCH(double, valor);
        double v = -1;
        QCOMPARE(::parsearPrecio(texto, &v), valido);
        if (valido) QCOMPARE(v, valor);
    }

    void formatearPrecio()
    {
        QCOMPARE(::formatearPrecio(4000), QString("$ 4.000"));
        QCOMPARE(::formatearPrecio(1500.5), QString("$ 1.500,50"));
        QCOMPARE(::formatearPrecio(0), QString("$ 0"));
        QCOMPARE(::formatearPrecio(1234567), QString("$ 1.234.567"));
        QCOMPARE(textoPrecios({{"500 g", 4000}, {"", 2200}}), QString("500 g: $ 4.000 · $ 2.200"));
    }

    void estadoVencimiento()
    {
        const QDate hoy(2026, 10, 20);
        QVERIFY(::estadoVencimiento("", hoy) == EstadoVencimiento::Ninguno);
        QVERIFY(::estadoVencimiento("2026-10-19", hoy) == EstadoVencimiento::Vencido);
        QVERIFY(::estadoVencimiento("2026-10-20", hoy) == EstadoVencimiento::PorVencer);   // vence hoy
        QVERIFY(::estadoVencimiento("2026-11-19", hoy) == EstadoVencimiento::PorVencer);   // justo 30 días
        QVERIFY(::estadoVencimiento("2026-11-20", hoy) == EstadoVencimiento::Ok);
        QCOMPARE(*diasParaVencer("2026-10-25", hoy), 5);
    }

    void normalizarBusqueda()
    {
        QCOMPARE(::normalizarBusqueda("AZÚCAR Mascabó"), QString("azucar mascabo"));
        QCOMPARE(::normalizarBusqueda("Pezuña"), QString("pezuna"));
    }

    // ---------------------------------------------------------------- búsqueda por precio y texto
    void filtroDePrecio()
    {
        QVERIFY(interpretarFiltroPrecio("4000")->coincide(4000));
        QVERIFY(!interpretarFiltroPrecio("4000")->coincide(4001));
        QVERIFY(!interpretarFiltroPrecio("4000")->soloPrecio);          // un número suelto también busca como texto
        const auto rango = interpretarFiltroPrecio("2000-5000");
        QVERIFY(rango->soloPrecio && rango->coincide(2000) && rango->coincide(5000) && !rango->coincide(5001));
        QVERIFY(interpretarFiltroPrecio("5000-2000")->coincide(3000));  // al revés también
        QVERIFY(interpretarFiltroPrecio("<3000")->coincide(2999) && !interpretarFiltroPrecio("<3000")->coincide(3000));
        QVERIFY(interpretarFiltroPrecio("<=3000")->coincide(3000));
        QVERIFY(interpretarFiltroPrecio(">3000")->coincide(3001) && !interpretarFiltroPrecio(">3000")->coincide(3000));
        QVERIFY(interpretarFiltroPrecio(">=3000")->coincide(3000));
        QVERIFY(interpretarFiltroPrecio("$1.500,50")->coincide(1500.5));
        QVERIFY(!interpretarFiltroPrecio("avena"));
        QVERIFY(!interpretarFiltroPrecio("pan-dulce"));
    }

    void buscar()
    {
        Producto a; a.id = 1; a.nombre = "AZÚCAR MASCABO"; a.categoria = "AZUCARES"; a.proveedor = "ZUCCHI"; a.precios = {{"500 g", 4000}, {"250 g", 2200}};
        Producto b; b.id = 2; b.nombre = "Avena instantánea 500 g"; b.categoria = "AVENAS"; b.proveedor = "SMILE"; b.precios = {{"", 1800}};
        Producto c; c.id = 3; c.nombre = "Miel"; c.codigo = "M-4000"; c.precios = {};
        const QList<Producto> todos = {a, b, c};
        auto ids = [&](const QString& q) { QList<qint64> r; for (const auto& p : filtrarProductos(todos, q)) r << p.id; return r; };

        QCOMPARE(ids(""), (QList<qint64>{1, 2, 3}));
        QCOMPARE(ids("azucar"), (QList<qint64>{1}));                 // sin tildes ni mayúsculas
        QCOMPARE(ids("AZÚCAR"), (QList<qint64>{1}));
        QCOMPARE(ids("zucchi"), (QList<qint64>{1}));                  // proveedor
        QCOMPARE(ids("4000"), (QList<qint64>{1, 3}));                 // precio 4000 (a) y texto "M-4000" (c)
        QCOMPARE(ids("2200"), (QList<qint64>{1}));                    // cualquiera de los precios del producto
        QCOMPARE(ids("1000-2500"), (QList<qint64>{1, 2}));            // rango: 2200 (a) y 1800 (b)
        QCOMPARE(ids("1000 - 2500"), (QList<qint64>{1, 2}));          // con espacios
        QCOMPARE(ids("<2000"), (QList<qint64>{2}));
        QCOMPARE(ids("> 3000"), (QList<qint64>{1}));                  // con espacio después del símbolo
        QCOMPARE(ids("500"), (QList<qint64>{2}));                     // texto "500 g" del nombre; ningún precio vale 500
        QCOMPARE(ids("$ 4.000"), (QList<qint64>{1}));                 // con signo y espacio (solo el precio, no el código M-4000)
        QCOMPARE(ids("1800 $"), (QList<qint64>{2}));
        QCOMPARE(ids("avena 1800"), (QList<qint64>{2}));              // varias palabras: todas tienen que coincidir
        QCOMPARE(ids("avena 4000"), (QList<qint64>{}));
        QCOMPARE(ids("inexistente"), (QList<qint64>{}));
    }

    // ---------------------------------------------------------------- columnas propias
    void numerosConSigno()
    {
        double v = 0;
        QVERIFY(::parsearNumero("-3,5", &v));       QCOMPARE(v, -3.5);
        QVERIFY(::parsearNumero("-1.500", &v));     QCOMPARE(v, -1500.0);       // el signo no confunde los miles
        QVERIFY(::parsearNumero("1.234,5", &v));    QCOMPARE(v, 1234.5);
        QVERIFY(::parsearNumero("+7", &v));         QCOMPARE(v, 7.0);
        QVERIFY(!::parsearNumero("abc", &v));
        QVERIFY(!::parsearNumero("", &v));
        QVERIFY(!::parsearNumero("1,5,3", &v));
        double p = 0;
        QVERIFY(!::parsearPrecio("-5", &p));                                     // los precios siguen sin aceptar negativos
        QVERIFY(::parsearPrecio("1.500,50", &p));   QCOMPARE(p, 1500.5);
    }

    void formatoDeNumeros()
    {
        QCOMPARE(formatearNumero(12), QString("12"));
        QCOMPARE(formatearNumero(1234.5), QString("1.234,5"));
        QCOMPARE(formatearNumero(1234567.25), QString("1.234.567,25"));
        QCOMPARE(formatearNumero(-0.5), QString("-0,5"));
        QCOMPARE(formatearNumero(0.0), QString("0"));
        QCOMPARE(formatearNumero(2.000000), QString("2"));
        QCOMPARE(formatearNumero(0.125), QString("0,125"));
    }

    void valoresDeColumnasSegunSuTipo()
    {
        QString g;
        QVERIFY(normalizarValorColumna(TipoColumna::Numero, " 1.234,5 ", &g));   QCOMPARE(g, QString("1234.5"));
        QVERIFY(normalizarValorColumna(TipoColumna::Numero, "", &g));            QCOMPARE(g, QString());      // vacío es válido
        QVERIFY(!normalizarValorColumna(TipoColumna::Numero, "mucho", &g));
        QVERIFY(normalizarValorColumna(TipoColumna::Entero, "12", &g));          QCOMPARE(g, QString("12"));
        QVERIFY(!normalizarValorColumna(TipoColumna::Entero, "1,5", &g));
        QVERIFY(normalizarValorColumna(TipoColumna::Fecha, "01/11/2026", &g));   QCOMPARE(g, QString("2026-11-01"));
        QVERIFY(normalizarValorColumna(TipoColumna::Fecha, "1/11/26", &g));      QCOMPARE(g, QString("2026-11-01"));
        QVERIFY(normalizarValorColumna(TipoColumna::Fecha, "2026-11-01", &g));   QCOMPARE(g, QString("2026-11-01"));
        QVERIFY(!normalizarValorColumna(TipoColumna::Fecha, "31/02/2026", &g));
        QVERIFY(!normalizarValorColumna(TipoColumna::Fecha, "ayer", &g));
        QVERIFY(normalizarValorColumna(TipoColumna::Texto, "  hola  mundo ", &g)); QCOMPARE(g, QString("hola  mundo"));

        QCOMPARE(textoValorColumna(TipoColumna::Numero, "1234.5"), QString("1.234,5"));
        QCOMPARE(textoValorColumna(TipoColumna::Numero, "1.234"), QString("1,234"));    // lo guardado usa el punto como decimal
        QCOMPARE(textoValorColumna(TipoColumna::Numero, "texto raro"), QString("texto raro"));   // si no encaja, se ve tal cual
        QCOMPARE(textoValorColumna(TipoColumna::Fecha, "2026-11-01"), QString("01/11/2026"));
        QCOMPARE(textoValorColumna(TipoColumna::Texto, "hola"), QString("hola"));
        QCOMPARE(textoValorColumna(TipoColumna::Fecha, ""), QString());

        QVERIFY(valorOrdenColumna(TipoColumna::Numero, "9").toDouble() < valorOrdenColumna(TipoColumna::Numero, "10").toDouble());
        QVERIFY(valorOrdenColumna(TipoColumna::Numero, "").toDouble() > valorOrdenColumna(TipoColumna::Numero, "999999").toDouble());   // sin valor: al final
        QVERIFY(valorOrdenColumna(TipoColumna::Fecha, "2026-01-01").toString() < valorOrdenColumna(TipoColumna::Fecha, "").toString());
        QCOMPARE(valorOrdenColumna(TipoColumna::Texto, "Hola"), QVariant(QString("hola")));
    }

    void laBusquedaEntiendeLosNumerosComoSeEscriben()
    {
        Producto a; a.id = 1; a.nombre = "Avena"; a.extra = {{"u1", "1234.5"}};     // así se guarda un «1.234,5»
        QVERIFY(productoCoincide(a, "1234.5"));
        QVERIFY(productoCoincide(a, "1.234,5"));
        QVERIFY(productoCoincide(a, "1234,5"));
        QVERIFY(!productoCoincide(a, "1.234,6"));
    }

    void laBusquedaMiraLasColumnasPropias()
    {
        Producto a; a.id = 1; a.nombre = "Avena"; a.extra = {{"u1", "Krocante"}};
        Producto b; b.id = 2; b.nombre = "Sal"; b.extra = {{"u1", "Celusal"}, {"u2", "2026-11-01"}};
        QVERIFY(productoCoincide(a, "krocante"));
        QVERIFY(!productoCoincide(b, "krocante"));
        QVERIFY(productoCoincide(b, "celusal sal"));                  // junto con las otras palabras
        QVERIFY(productoCoincide(b, "2026-11-01"));                   // (una fecha entera; «2026-11» sería un rango de precios)
    }

    void elRitmoYElPedido()
    {
        QCOMPARE(textoRitmo(0, 0), QString("sin ventas"));
        QCOMPARE(textoRitmo(28, 56), QString("4 por semana"));        // 3,5
        QCOMPARE(textoRitmo(9, 56), QString("1 por semana"));
        QCOMPARE(textoRitmo(7, 56), QString("1 por semana"));         // 0,875
        QCOMPARE(textoRitmo(2, 56), QString("1 cada 4 semanas"));
        QCOMPARE(textoRitmo(1, 56), QString("1 cada 8 semanas"));
        QCOMPARE(textoRitmo(6, 15), QString("3 por semana"));
        QCOMPARE(textoPedido({{"Avena x 500 g", 3}, {"Sal", 0}, {" Nuez  mariposa ", 12}}),
                 QString("Hola, te paso el pedido:\n• 3 × Avena x 500 g\n• 12 × Nuez mariposa"));
        QCOMPARE(textoPedido({{"Sal", 0}}), QString());
        QCOMPARE(textoPedido({}), QString());
    }

    void laDiferenciaYElInicioDeCaja()
    {
        QCOMPARE(textoDiferencia(0), QString("Justo"));
        QCOMPARE(textoDiferencia(500), QString("Sobran $ 500"));
        QCOMPARE(textoDiferencia(-1200.5), QString("Faltan $ 1.200,50"));
        QCOMPARE(inicioDeCaja("", "2026-12-27T20:40:00"), QString("2026-12-27T00:00:00"));
        QCOMPARE(inicioDeCaja("2026-12-27T13:05:10", "2026-12-27T20:40:00"), QString("2026-12-27T13:05:10"));
        QCOMPARE(inicioDeCaja("2026-12-20T20:00:00", "2026-12-27T20:40:00"), QString("2026-12-20T20:00:00"));
        QCOMPARE(inicioDeCaja("2026-12-19T23:00:00", "2026-12-27T20:40:00"), QString("2026-12-27T00:00:00"));   // más de una semana
    }

    void laOfertaDeLoQueVence()
    {
        QCOMPARE(ofertaSugerida(2000, 1500, 7), 1500.0);             // la última semana, al costo
        QCOMPARE(ofertaSugerida(2000, 1500, 0), 1500.0);
        QCOMPARE(ofertaSugerida(2000, 1500, 8), 1700.0);             // 1666,67: para arriba, nunca por debajo de lo justo
        QCOMPARE(ofertaSugerida(2000, 1500, 30), 1800.0);            // 1750
        QCOMPARE(ofertaSugerida(2000, 1500, 31), 1900.0);            // 1833,33
        QCOMPARE(ofertaSugerida(2000, 1538.46, 3), 1600.0);
        QCOMPARE(ofertaSugerida(1000, 961.54, 3), 970.0);            // a $ 100 y a $ 50 no entra: a $ 10
        QCOMPARE(ofertaSugerida(1000, 769.23, 60), 900.0);           // 923 daría 1000: el de abajo
        QCOMPARE(ofertaSugerida(300, 230.77, 5), 250.0);
        QCOMPARE(ofertaSugerida(1000, 995, 5), 0.0);                 // no hay lugar
        QCOMPARE(ofertaSugerida(5, 1, 5), 0.0);
        QCOMPARE(ofertaSugerida(1000, 1000, 5), 0.0);
        QCOMPARE(ofertaSugerida(1000, 1200, 5), 0.0);
        QCOMPARE(ofertaSugerida(1000, 0, 5), 0.0);                   // no se sabe
        QCOMPARE(ofertaSugerida(0, 0, 5), 0.0);
        QCOMPARE(ofertaSugerida(2000, 1500, -1), 0.0);               // ya venció
        for (int precio = 10; precio <= 30000; precio += 37)
            for (int dias : {0, 7, 10, 20, 50})
                for (double ganancia : {5.0, 30.0, 45.5, 100.0}) {
                    const double costo = std::round(precio * 10000.0 / (100.0 + ganancia)) / 100.0, oferta = ofertaSugerida(precio, costo, dias);
                    QVERIFY(oferta == 0 || (oferta >= costo && oferta < precio));
                }

        ProductoPorVencer p;
        p.vence = "2027-01-05";
        p.dias = 9; p.quedan = 6; p.sobran = 4; p.precio = 2000; p.costo = 1500; p.oferta = 1700;
        QCOMPARE(textoVence(p), QString("En 9 días (05/01)"));
        QCOMPARE(textoOferta(p), QString("$ 1.700 (15 % menos)"));
        QCOMPARE(textoRescate({p}), QString("Al ritmo de ahora quedarían 4 sin vender: hay $\u00A0""8.000 en juego. Con las ofertas se pueden rescatar $\u00A0""6.800."));
        QCOMPARE(textoCosto(p), QString("$ 1.500"));
        ProductoPorVencer q = p;
        q.costo = 1538.46;
        QCOMPARE(textoCosto(q), QString("$ 1.538,46"));
        q.costoEstimado = true;
        QCOMPARE(textoCosto(q), QString("$ 1.539 aprox."));
        q.oferta = 0;
        QCOMPARE(textoOferta(q), QString("No se puede bajar sin perder"));
        q.costo = 0;
        QCOMPARE(textoCosto(q), QString());
        QCOMPARE(textoOferta(q), QString("Falta saber el costo"));
        q.precio = 0;
        QCOMPARE(textoOferta(q), QString("No tiene precio"));
        q.sobran = 0;
        QCOMPARE(textoOferta(q), QString("Se vende a tiempo"));
        QCOMPARE(textoRescate({q}), QString("Al ritmo de ahora se vende todo antes de que venza."));
        ProductoPorVencer v = p;
        v.dias = -3; v.quedan = v.sobran = 1; v.oferta = 0;
        QCOMPARE(textoVence(v), QString("Venció el 05/01"));
        QCOMPARE(textoOferta(v), QString("Ya venció"));
        QCOMPARE(textoRescate({v}), QString("Ya venció 1, que valía $\u00A0""2.000."));
        QCOMPARE(textoRescate({}), QString());
    }

    void elPrecioNuevo()
    {
        QCOMPARE(precioNuevo(3200, 10, 100), 3500.0);                // 3520: al más cercano
        QCOMPARE(precioNuevo(3500, 10, 100), 3900.0);                // 3850: la mitad, para arriba
        QCOMPARE(precioNuevo(3200, 10, 0), 3520.0);
        QCOMPARE(precioNuevo(3333, 12.5, 0), 3749.63);               // a centavos
        QCOMPARE(precioNuevo(3200, 10, 1000), 4000.0);
        QCOMPARE(precioNuevo(3200, -10, 100), 2900.0);               // 2880
        QCOMPARE(precioNuevo(300, 10, 100), 300.0);                  // 330: queda igual
        QCOMPARE(precioNuevo(3270, 1, 100), 3300.0);
        QCOMPARE(precioNuevo(3240, 1, 100), 3300.0);                 // 3272,40
        QCOMPARE(precioNuevo(3240, 0.1, 100), 3240.0);               // 3243 → 3200: un aumento no baja el precio
        QCOMPARE(precioNuevo(3260, -0.1, 100), 3260.0);              // ni una baja lo sube
        QCOMPARE(precioNuevo(300, -50, 1000), 150.0);                // redondeado daría 0: queda sin redondear
        QCOMPARE(precioNuevo(0.01, -99, 0), 0.01);                   // ni sin redondear
        QCOMPARE(precioNuevo(3200, 0, 0), 3200.0);
        QCOMPARE(textoCambioPrecios(10, "Sol", ""), QString("10 % más · Sol"));
        QCOMPARE(textoCambioPrecios(-12.5, "", ""), QString("12,5 % menos"));
        QCOMPARE(textoCambioPrecios(5, "Sol", "Harinas"), QString("5 % más · Sol · Harinas"));
        QCOMPARE(textoDeshecho({true, "", 34, 0}), QString("Volvieron 34 precios a los de antes."));
        QCOMPARE(textoDeshecho({true, "", 1, 2}), QString("Volvió 1 precio al de antes. 2 quedaron como están porque se cambiaron después."));
        QCOMPARE(textoDeshecho({true, "", 0, 1}), QString("No volvió ningún precio. 1 quedó como está porque se cambió después."));
    }
};

QTEST_MAIN(TstUtil)
#include "tst_util.moc"
