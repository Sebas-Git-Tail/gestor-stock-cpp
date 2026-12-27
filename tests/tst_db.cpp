#include "db.h"
#include "util.h"
#include <QDir>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {
// «Ganancia %», si está puesta
std::optional<Columna> columnaGanancia(const Stock& s)
{
    for (const Columna& c : s.columnas())
        if (c.uuid == QLatin1String(UUID_COLUMNA_GANANCIA)) return c;
    return std::nullopt;
}

Producto producto(const QString& nombre, int cantidad, QList<Precio> precios, const QString& codigo = QString(),
                  const QString& categoria = QStringLiteral("Almacén"))
{
    Producto p;
    p.codigo = codigo;
    p.nombre = nombre;
    p.categoria = categoria;
    p.cantidad = cantidad;
    p.precios = precios;
    return p;
}

ProductoImportado importado(const QString& nombre, const QString& categoria = QStringLiteral("Almacén"))
{
    ProductoImportado p;
    p.nombre = nombre;
    p.categoria = categoria;
    return p;
}

// Una base como la dejaba la 2.1.0 (esquema 3, con la columna «precio» de las versiones muy viejas) y ya con ventas:
// Avena: 8 en stock, con una compra de 5 y una venta de 2 anotadas; Harina: 0; Sal: 5.
void crearBaseDe2_1(const QString& ruta)
{
    const QString nombre = QStringLiteral("v21_%1").arg(ruta);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", nombre);
        db.setDatabaseName(ruta);
        QVERIFY2(db.open(), "no se pudo crear la base de la 2.1.0");
        QSqlQuery q(db);
        const QStringList sentencias = {
            "CREATE TABLE productos (id INTEGER PRIMARY KEY AUTOINCREMENT, codigo TEXT UNIQUE, nombre TEXT NOT NULL,"
            " categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0),"
            " precio REAL NOT NULL DEFAULT 0, stock_minimo INTEGER NOT NULL DEFAULT 0, proveedor TEXT NOT NULL DEFAULT '',"
            " vencimiento TEXT, medida_bolsa TEXT NOT NULL DEFAULT '', notas TEXT NOT NULL DEFAULT '')",
            "CREATE TABLE precios (id INTEGER PRIMARY KEY AUTOINCREMENT, producto_id INTEGER NOT NULL REFERENCES productos(id) ON DELETE CASCADE,"
            " orden INTEGER NOT NULL DEFAULT 0, presentacion TEXT NOT NULL DEFAULT '', precio REAL NOT NULL)",
            "CREATE INDEX idx_precios_producto ON precios(producto_id)",
            "CREATE TABLE operaciones (id INTEGER PRIMARY KEY AUTOINCREMENT, tipo TEXT NOT NULL CHECK (tipo IN ('venta', 'compra')),"
            " fecha TEXT NOT NULL, total REAL NOT NULL DEFAULT 0)",
            "CREATE TABLE operacion_items (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " operacion_id INTEGER NOT NULL REFERENCES operaciones(id) ON DELETE CASCADE, producto_id INTEGER, nombre TEXT NOT NULL,"
            " presentacion TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL, precio_unitario REAL NOT NULL DEFAULT 0)",
            "CREATE INDEX idx_items_operacion ON operacion_items(operacion_id)",
            "INSERT INTO productos (id, codigo, nombre, categoria, cantidad, vencimiento) VALUES (1, 'A1', 'Avena', 'Almacén', 8, '2027-03-01')",
            "INSERT INTO productos (id, nombre, categoria, cantidad) VALUES (2, 'Harina', 'Almacén', 0)",
            "INSERT INTO productos (id, nombre, categoria, cantidad, notas) VALUES (3, 'Sal', 'Almacén', 5, 'fina')",
            "INSERT INTO precios (producto_id, orden, presentacion, precio) VALUES (1, 0, '500 g', 1900), (1, 1, '1000 g', 3500), (3, 0, '', 300)",
            "INSERT INTO operaciones (id, tipo, fecha, total) VALUES (1, 'compra', '2026-10-20T10:00:00', 0), (2, 'venta', '2026-10-25T12:30:00', 300)",
            "INSERT INTO operacion_items (operacion_id, producto_id, nombre, presentacion, cantidad, precio_unitario) VALUES"
            " (1, 1, 'Avena', '', 5, 0), (2, 1, 'Avena', '500 g', 2, 100), (2, 99, 'Producto que se borró', '', 1, 100)",
            "PRAGMA user_version = 3",
        };
        for (const QString& s : sentencias) QVERIFY2(q.exec(s), qPrintable(s + " -> " + q.lastError().text()));
        db.close();
    }
    QSqlDatabase::removeDatabase(nombre);
}

// Crea a mano una base con el esquema viejo (antes de que existieran los precios por presentación)
void crearBaseVieja(const QString& ruta, bool conMedida)
{
    const QString nombre = QStringLiteral("vieja_%1").arg(ruta);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", nombre);
        db.setDatabaseName(ruta);
        QVERIFY2(db.open(), "no se pudo crear la base vieja");
        QSqlQuery q(db);
        QVERIFY(q.exec("CREATE TABLE productos (id INTEGER PRIMARY KEY AUTOINCREMENT, codigo TEXT UNIQUE, nombre TEXT NOT NULL,"
                       " categoria TEXT NOT NULL DEFAULT '', cantidad INTEGER NOT NULL DEFAULT 0 CHECK (cantidad >= 0),"
                       " precio REAL NOT NULL DEFAULT 0, stock_minimo INTEGER NOT NULL DEFAULT 0"
                       + QString(conMedida ? ", proveedor TEXT NOT NULL DEFAULT '', vencimiento TEXT, peso_bolsa REAL NOT NULL DEFAULT 0, unidad TEXT NOT NULL DEFAULT 'kg'" : "") + ")"));
        if (conMedida) {
            QVERIFY(q.exec("INSERT INTO productos (codigo, nombre, cantidad, precio, peso_bolsa, unidad, proveedor) VALUES ('X1', 'Harina', 4, 600, 500, 'g', 'Smile')"));
            QVERIFY(q.exec("INSERT INTO productos (codigo, nombre, cantidad, precio) VALUES ('X2', 'Sal', 2, 300)"));
        } else {
            QVERIFY(q.exec("INSERT INTO productos (codigo, nombre, cantidad, precio) VALUES ('X1', 'Viejo', 4, 100)"));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(nombre);
}
}

class TstDb : public QObject
{
    Q_OBJECT
private slots:
    // ---------------------------------------------------------------- productos
    void crearYListar()
    {
        Stock s(":memory:");
        QVERIFY(s.abierta());
        Producto p = producto("Yerba", 10, {{"500 g", 1500}, {"1000 g", 2800}}, "A1");
        p.proveedor = "Zucchi";
        p.vencimiento = "2027-01-31";
        p.medidaBolsa = "10x20";
        p.notas = "una nota";
        const Resultado r = s.crear(p);
        QVERIFY(r.ok && r.id > 0);
        const auto lista = s.listar();
        QCOMPARE(lista.size(), 1);
        QCOMPARE(lista[0].nombre, QString("Yerba"));
        QCOMPARE(lista[0].proveedor, QString("Zucchi"));
        QCOMPARE(lista[0].vencimiento, QString("2027-01-31"));
        QCOMPARE(lista[0].medidaBolsa, QString("10x20"));
        QCOMPARE(lista[0].precios.size(), 2);
        QCOMPARE(lista[0].precios[0].presentacion, QString("500 g"));       // varios precios, en orden
        QCOMPARE(lista[0].precios[1].precio, 2800.0);
    }

    void codigoDuplicadoYCodigosVacios()
    {
        Stock s(":memory:");
        QVERIFY(s.crear(producto("Yerba", 1, {}, "A1")).ok);
        const Resultado r = s.crear(producto("Otra", 1, {}, "A1"));
        QVERIFY(!r.ok);
        QCOMPARE(r.error, QString("Ya existe un producto con ese código."));
        QVERIFY(s.crear(producto("Uno", 1, {}, "")).ok);                    // sin código no chocan entre sí
        QVERIFY(s.crear(producto("Dos", 1, {}, "")).ok);
        QCOMPARE(s.listar().size(), 3);
    }

    void actualizarReemplazaPreciosYEliminarLosBorra()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Yerba", 10, {{"500 g", 1500}, {"1000 g", 2800}}, "A1")).id;
        Producto p = *s.obtener(id);
        p.precios = {{"250 g", 900}};
        p.cantidad = 7;                                  // actualizar() no toca la cantidad: para eso está fijarCantidad()
        QVERIFY(s.actualizar(p).ok);
        QCOMPARE(s.obtener(id)->precios.size(), 1);
        QCOMPARE(s.obtener(id)->cantidad, 10);
        QVERIFY(s.fijarCantidad(id, 7).ok);
        QCOMPARE(s.obtener(id)->cantidad, 7);
        QVERIFY(s.eliminar(id).ok);
        QVERIFY(s.listar().isEmpty());
        QVERIFY(!s.obtener(id));
    }

    void unProductoEliminadoLiberaSuCodigo()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Yerba", 1, {}, "A1")).id;
        QVERIFY(s.eliminar(id).ok);
        QVERIFY(s.crear(producto("Otra yerba", 1, {}, "A1")).ok);                   // el código se puede volver a usar
        QVERIFY(!s.crear(producto("Repetida", 1, {}, "A1")).ok);                    // pero sigue siendo único entre los vivos
        QVERIFY(s.eliminar(id).ok);                                                  // borrar dos veces no rompe nada
        QCOMPARE(s.listar().size(), 1);
    }

    void laCantidadEsLaSumaDeLosMovimientos()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Yerba", 10, {{"", 100}})).id;            // stock inicial: 10
        QCOMPARE(s.obtener(id)->cantidad, 10);
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{id, 4, "", 100}}).ok);   // -4
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{id, 6, "", 0}}).ok);    // +6
        QCOMPARE(s.obtener(id)->cantidad, 12);
        QVERIFY(s.fijarCantidad(id, 20).ok);                                          // corrección manual: +8
        QCOMPARE(s.obtener(id)->cantidad, 20);
        QVERIFY(s.fijarCantidad(id, 20).ok);                                          // sin cambio: no anota nada
        QVERIFY(!s.fijarCantidad(id, -1).ok);
        QVERIFY(s.ajustar(id, -5).ok);
        QCOMPARE(s.obtener(id)->cantidad, 15);
        QVERIFY(!s.ajustar(id, -16).ok);
        QCOMPARE(s.obtener(id)->cantidad, 15);
        // cada cambio quedó anotado como un movimiento: el stock inicial (+10), la corrección (+8) y el ajuste (-5)
        int ajustes = 0, operaciones = 0;
        qint64 suma = 0;
        for (const QJsonValue& v : s.cambiosDesde(0)) {
            const QJsonObject o = v.toObject();
            if (o["t"].toString() == "aj") { ++ajustes; suma += o["d"].toVariant().toLongLong(); }
            if (o["t"].toString() == "op") ++operaciones;
        }
        QCOMPARE(ajustes, 3);
        QCOMPARE(suma, qint64(13));                                                   // 10 + 8 - 5 (lo demás son las ventas y compras)
        QCOMPARE(operaciones, 2);
    }

    // ---------------------------------------------------------------- columnas
    void columnasDeFabrica()
    {
        Stock s(":memory:");
        const QList<Columna> cols = s.columnas();
        QStringList nombres;
        for (const Columna& c : cols) nombres << c.nombre;
        QCOMPARE(nombres, (QStringList{"Código", "Nombre", "Precios", "Categoría", "Proveedor", "Cantidad", "Medida bolsa",
                                       "Vencimiento", "Stock mín.", "Notas", "Ganancia %"}));
        for (const Columna& c : cols) QVERIFY2(!c.propia() || c.uuid == UUID_COLUMNA_GANANCIA, qPrintable(c.nombre));
        QVERIFY(!cols.last().visible);                                               // las notas se ven como ayuda sobre el nombre
        QVERIFY(cols[1].esencial() && cols[2].esencial() && cols[5].esencial());     // nombre, precios y cantidad
        QVERIFY(!cols[0].esencial());
        QVERIFY(s.columnasQuitadas().isEmpty());
        QCOMPARE(cols[1].uuid, QString("col-nombre"));                               // mismo uuid en todos los dispositivos
    }

    void agregarRenombrarYEliminarUnaColumnaPropia()
    {
        Stock s(":memory:");
        const Resultado r = s.agregarColumna("  Marca  ", TipoColumna::Texto);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(s.columna(r.id)->nombre, QString("Marca"));
        QVERIFY(s.columna(r.id)->propia());
        QCOMPARE(s.columnas().last().id, r.id);                                       // se agrega al final
        QVERIFY(!s.agregarColumna("marca", TipoColumna::Texto).ok);                   // repetida (sin importar mayúsculas)
        QVERIFY(!s.agregarColumna("Categoria", TipoColumna::Texto).ok);               // ni sin tilde, ni como una de fábrica
        QVERIFY(!s.agregarColumna("   ", TipoColumna::Texto).ok);
        QVERIFY(!s.agregarColumna("Algo", TipoColumna::Precios).ok);                  // las propias: texto, número o fecha
        QVERIFY(s.renombrarColumna(r.id, "Marca / fabricante").ok);
        QVERIFY(!s.renombrarColumna(r.id, "proveedor").ok);                           // choca con una existente
        QVERIFY(s.renombrarColumna(r.id, "MARCA / FABRICANTE").ok);                   // cambiar solo mayúsculas sí
        QVERIFY(s.renombrarColumna(s.columnaPorClave("proveedor")->id, "Marca del proveedor").ok);   // las de fábrica también
        QCOMPARE(s.columnaPorClave("proveedor")->nombre, QString("Marca del proveedor"));
        QVERIFY(s.cambiarTipoColumna(r.id, TipoColumna::Numero).ok);
        QVERIFY(s.columna(r.id)->tipo == TipoColumna::Numero);
        QVERIFY(!s.cambiarTipoColumna(s.columnaPorClave("codigo")->id, TipoColumna::Numero).ok);   // las de fábrica no cambian de tipo
        QVERIFY(s.eliminarColumna(r.id).ok);
        QVERIFY(!s.columna(r.id));
        QVERIFY(s.columnasQuitadas().isEmpty());                                     // una propia eliminada no se puede restaurar
        QVERIFY(s.agregarColumna("Marca", TipoColumna::Texto).ok);                    // y el nombre se puede volver a usar
    }

    void ocultarMoverYQuitarColumnasDeFabrica()
    {
        Stock s(":memory:");
        const qint64 nombre = s.columnaPorClave("nombre")->id;
        const qint64 proveedor = s.columnaPorClave("proveedor")->id;
        const qint64 cantidad = s.columnaPorClave("cantidad")->id;
        QVERIFY(!s.mostrarColumna(nombre, false).ok);                                 // el nombre siempre se ve
        QVERIFY(s.mostrarColumna(proveedor, false).ok);
        QVERIFY(!s.columna(proveedor)->visible);
        QVERIFY(s.mostrarColumna(proveedor, true).ok);
        // mover: la cantidad (posición 5) al principio
        QVERIFY(s.moverColumna(cantidad, 0).ok);
        QCOMPARE(s.columnas().first().clave, QString("cantidad"));
        QCOMPARE(s.columnas()[1].clave, QString("codigo"));
        for (int i = 0; i < s.columnas().size(); ++i) QCOMPARE(s.columnas()[i].orden, i);   // siempre 0, 1, 2...
        QVERIFY(s.moverColumna(cantidad, 99).ok);                                     // más allá del final: queda última
        QCOMPARE(s.columnas().last().clave, QString("cantidad"));
        QVERIFY(s.moverColumna(cantidad, 5).ok);
        QCOMPARE(s.columnas()[5].clave, QString("cantidad"));
        // eliminar: las esenciales no; las otras se quitan y se pueden volver a poner
        QVERIFY(!s.eliminarColumna(nombre).ok);
        QVERIFY(!s.eliminarColumna(cantidad).ok);
        QVERIFY(!s.eliminarColumna(s.columnaPorClave("precios")->id).ok);
        s.crear(producto("Avena", 3, {}, "A1"));
        Producto p = s.listar().first();
        p.proveedor = "Zucchi";
        QVERIFY(s.actualizar(p).ok);
        QVERIFY(s.eliminarColumna(proveedor).ok);
        QVERIFY(!s.columnaActiva(CLAVE_PROVEEDOR));
        QCOMPARE(s.columnasQuitadas().size(), 1);
        QVERIFY(s.restaurarColumna(proveedor).ok);
        QVERIFY(s.columnaActiva(CLAVE_PROVEEDOR));
        QCOMPARE(s.columnas().last().clave, QString("proveedor"));                    // vuelve al final
        QCOMPARE(s.listar().first().proveedor, QString("Zucchi"));                    // sin perder lo que tenía cargado
        QVERIFY(!s.restaurarColumna(proveedor).ok);                                   // ya estaba puesta
    }

    void ordenarTodasLasColumnasDeUnaVez()
    {
        Stock s(":memory:");
        QList<qint64> ids;
        for (const Columna& c : s.columnas()) ids << c.id;
        std::reverse(ids.begin(), ids.end());
        QVERIFY(s.ordenarColumnas(ids).ok);
        QCOMPARE(s.columnas().first().uuid, QString(UUID_COLUMNA_GANANCIA));
        QCOMPARE(s.columnas().last().clave, QString("codigo"));
        for (int i = 0; i < s.columnas().size(); ++i) QCOMPARE(s.columnas()[i].orden, i);
        // las que no se nombran quedan al final, en el orden que tenían
        QVERIFY(s.ordenarColumnas({s.columnaPorClave("cantidad")->id}).ok);
        QCOMPARE(s.columnas().first().clave, QString("cantidad"));
        QCOMPARE(s.columnas()[1].uuid, QString(UUID_COLUMNA_GANANCIA));
        QCOMPARE(s.columnas()[2].clave, QString("notas"));
        QCOMPARE(s.columnas().size(), 11);                                           // no se pierde ninguna
    }

    void valoresDeColumnasPropias()
    {
        Stock s(":memory:");
        const qint64 marca = s.agregarColumna("Marca", TipoColumna::Texto).id;
        const qint64 peso = s.agregarColumna("Peso (kg)", TipoColumna::Numero).id;
        const qint64 compra = s.agregarColumna("Última compra", TipoColumna::Fecha).id;
        const QString uMarca = s.columna(marca)->uuid, uPeso = s.columna(peso)->uuid, uCompra = s.columna(compra)->uuid;

        Producto p = producto("Avena", 3, {});
        p.extra = {{uMarca, "  Krocante "}, {uPeso, "1.234,5"}, {uCompra, "01/11/2026"}};
        const Resultado r = s.crear(p);
        QVERIFY2(r.ok, qPrintable(r.error));
        const Producto g = *s.obtener(r.id);
        QCOMPARE(g.extra.value(uMarca), QString("Krocante"));
        QCOMPARE(g.extra.value(uPeso), QString("1234.5"));                            // se guarda con punto decimal
        QCOMPARE(g.extra.value(uCompra), QString("2026-11-01"));                       // y la fecha como ISO
        QCOMPARE(s.listar().first().extra.size(), 3);
        QCOMPARE(s.listar("krocante").size(), 1);                                      // la búsqueda mira las columnas propias

        // un valor que no sirve deshace todo (el producto no se crea ni se cambia)
        Producto mala = producto("Sal", 1, {});
        mala.extra = {{uPeso, "mucho"}};
        QVERIFY(!s.crear(mala).ok);
        QCOMPARE(s.listar().size(), 1);
        Producto cambiada = g;
        cambiada.nombre = "Avena integral";
        cambiada.extra = {{uCompra, "ayer"}};
        QVERIFY(!s.actualizar(cambiada).ok);
        QCOMPARE(s.obtener(r.id)->nombre, QString("Avena"));
        QCOMPARE(s.obtener(r.id)->extra.value(uCompra), QString("2026-11-01"));

        // valores vacíos no se guardan; una columna que no existe se ignora
        Producto vacia = g;
        vacia.extra = {{uMarca, ""}, {"no-existe", "x"}, {uPeso, "2,5"}};
        QVERIFY(s.actualizar(vacia).ok);
        QCOMPARE(s.obtener(r.id)->extra.size(), 1);
        QCOMPARE(s.obtener(r.id)->extra.value(uPeso), QString("2.5"));

        // al eliminar una columna propia se va lo que tenía cargado
        QVERIFY(s.eliminarColumna(peso).ok);
        QVERIFY(s.obtener(r.id)->extra.isEmpty());
    }

    // ---------------------------------------------------------------- bases de versiones anteriores
    void migraBaseDeLaVersion2_1ConVentasYStock()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("v21.db");
        crearBaseDe2_1(ruta);
        {
            Stock s(ruta);
            QVERIFY2(s.abierta(), qPrintable(s.errorApertura()));
            QCOMPARE(s.listar().size(), 3);
            const auto lista = s.listar();
            const Producto avena = lista[0].nombre == "Avena" ? lista[0] : (lista[1].nombre == "Avena" ? lista[1] : lista[2]);
            QCOMPARE(avena.cantidad, 8);                                              // ya tenía ventas anotadas: la cantidad no cambia
            QCOMPARE(avena.codigo, QString("A1"));
            QCOMPARE(avena.precios.size(), 2);
            QCOMPARE(avena.vencimiento, QString("2027-03-01"));
            QVERIFY(!avena.uuid.isEmpty());
            QCOMPARE(s.obtener(avena.id)->id, avena.id);                              // los números de siempre se conservan
            int sumaStock = 0;
            for (const Producto& p : lista) sumaStock += p.cantidad;
            QCOMPARE(sumaStock, 8 + 0 + 5);
            // el historial sigue y conserva el nombre
            const auto ops = s.operaciones();
            QCOMPARE(ops.size(), 2);
            QCOMPARE(ops.first().items.first().nombre, QString("Avena"));
            // las columnas de fábrica están y el programa funciona como siempre
            QCOMPARE(s.columnas().size(), 11);      // las 10 de fábrica y «Ganancia %»
            QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{avena.id, 3, "", 100}}).ok);
            QCOMPARE(s.obtener(avena.id)->cantidad, 5);
            QVERIFY(s.fijarCantidad(avena.id, 9).ok);
            QCOMPARE(s.obtener(avena.id)->cantidad, 9);
        }
        // la copia de seguridad previa quedó al lado
        QVERIFY2(QDir(dir.filePath("backups")).entryList({"antes_de_actualizar_*.db"}).size() == 1, "falta la copia previa");
        {
            Stock otraVez(ruta);                                                      // abrir de nuevo no migra otra vez
            QVERIFY(otraVez.abierta());
            QCOMPARE(otraVez.listar().size(), 3);
            QCOMPARE(otraVez.columnas().size(), 11);
        }
        QCOMPARE(QDir(dir.filePath("backups")).entryList({"antes_de_actualizar_*.db"}).size(), 1);
    }

    void unaBaseDeUnaVersionMasNuevaNoSeAbre()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("futura.db");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "futura");
            db.setDatabaseName(ruta);
            QVERIFY(db.open());
            QSqlQuery(db).exec("PRAGMA user_version = 99");
            db.close();
        }
        QSqlDatabase::removeDatabase("futura");
        Stock s(ruta);
        QVERIFY(!s.abierta());
        QVERIFY2(s.errorApertura().contains("más nueva"), qPrintable(s.errorApertura()));
    }

    void ajustarNoDejaStockNegativo()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Yerba", 10, {})).id;
        QVERIFY(s.ajustar(id, +5).ok);
        QCOMPARE(s.obtener(id)->cantidad, 15);
        QVERIFY(!s.ajustar(id, -16).ok);
        QCOMPARE(s.obtener(id)->cantidad, 15);
    }

    void listarBuscaPorTextoYPorPrecio()
    {
        Stock s(":memory:");
        s.crear(producto("Yerba", 1, {{"500 g", 1500}}, "", "Almacén"));
        s.crear(producto("Lavandina", 1, {{"1 L", 900}}, "", "Limpieza"));
        QCOMPARE(s.listar("limp").size(), 1);
        QCOMPARE(s.listar("1500").first().nombre, QString("Yerba"));
        QCOMPARE(s.listar("800-1000").first().nombre, QString("Lavandina"));
        QCOMPARE(s.listar(">1000").first().nombre, QString("Yerba"));
        QCOMPARE(s.listar("almacen").size(), 1);                            // sin tilde
    }

    // ---------------------------------------------------------------- ventas y compras
    void ventaDeVariosProductosSumaElImporteYBajaElStock()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 10, {{"500 g", 1500}})).id;
        const qint64 b = s.crear(producto("Avena", 5, {{"1000 g", 2800.5}})).id;
        const qint64 c = s.crear(producto("Sal", 8, {})).id;                  // este no entra en la venta

        const ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Venta, {
            {a, 2, "500 g", 1500},        // 3000
            {b, 3, "1000 g", 2800.5},     // 8401,50
        });
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 11401.5);                                          // suma de los importes de cada producto
        QCOMPARE(s.obtener(a)->cantidad, 8);                                 // y baja el stock de cada uno
        QCOMPARE(s.obtener(b)->cantidad, 2);
        QCOMPARE(s.obtener(c)->cantidad, 8);

        const auto ops = s.operaciones();
        QCOMPARE(ops.size(), 1);
        QVERIFY(ops[0].tipo == TipoOperacion::Venta);
        QCOMPARE(ops[0].total, 11401.5);
        QCOMPARE(ops[0].items.size(), 2);
        QCOMPARE(ops[0].items[0].nombre, QString("Yerba"));
        QCOMPARE(ops[0].items[1].cantidad, 3);
    }

    void compraSumaStock()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 10, {{"500 g", 1500}})).id;
        const qint64 b = s.crear(producto("Avena", 0, {})).id;
        const ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Compra, {{a, 5, "", 0}, {b, 20, "", 0}});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(s.obtener(a)->cantidad, 15);
        QCOMPARE(s.obtener(b)->cantidad, 20);
        QVERIFY(s.operaciones().first().tipo == TipoOperacion::Compra);
    }

    void ventaSinStockNoTocaNada()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 10, {{"", 1500}})).id;
        const qint64 b = s.crear(producto("Avena", 1, {{"", 2800}})).id;
        // la primera línea alcanzaría, la segunda no: no se tiene que modificar NINGÚN producto
        const ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Venta, {{a, 3, "", 1500}, {b, 2, "", 2800}});
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("Avena") && r.error.contains("hay 1"), qPrintable(r.error));
        QCOMPARE(s.obtener(a)->cantidad, 10);
        QCOMPARE(s.obtener(b)->cantidad, 1);
        QVERIFY(s.operaciones().isEmpty());
    }

    void mismoProductoDosVecesEnLaVenta()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 5, {{"", 100}})).id;
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{a, 3, "", 100}, {a, 3, "", 100}}).ok);   // 6 > 5
        QCOMPARE(s.obtener(a)->cantidad, 5);
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{a, 3, "", 100}, {a, 2, "", 100}}).ok);
        QCOMPARE(s.obtener(a)->cantidad, 0);
    }

    void operacionesInvalidas()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 5, {})).id;
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {}).ok);
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{a, 0, "", 1}}).ok);
        QVERIFY(!s.registrarOperacion(TipoOperacion::Compra, {{a, -1, "", 0}}).ok);
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{9999, 1, "", 1}}).ok);
        QCOMPARE(s.obtener(a)->cantidad, 5);
    }

    void elHistorialConservaElNombreSiSeBorraElProducto()
    {
        Stock s(":memory:");
        const qint64 a = s.crear(producto("Yerba", 5, {{"", 100}})).id;
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{a, 1, "", 100}}).ok);
        s.eliminar(a);
        QCOMPARE(s.operaciones().first().items.first().nombre, QString("Yerba"));
    }

    // ---------------------------------------------------------------- importación
    void importarAgregaConCantidadCero()
    {
        Stock s(":memory:");
        ProductoImportado p = importado("Avena");
        p.proveedor = "ZUCCHI";
        p.precios = {{"500 g", 1900}};
        QCOMPARE(s.importar({p}), qMakePair(1, 0));
        const Producto g = s.listar().first();
        QCOMPARE(g.cantidad, 0);
        QCOMPARE(g.precios.first().precio, 1900.0);
        QCOMPARE(g.proveedor, QString("ZUCCHI"));
    }

    void reimportarActualizaSinTocarElStock()
    {
        Stock s(":memory:");
        ProductoImportado p = importado("Avena");
        p.proveedor = "ZUCCHI";
        p.medidaBolsa = "12x30";
        p.precios = {{"500 g", 1900}};
        s.importar({p});
        const qint64 id = s.listar().first().id;
        s.ajustar(id, +7);                                                   // stock cargado a mano
        ProductoImportado nueva = importado("  AVENA ");                     // mismo producto, con otras mayúsculas
        nueva.precios = {{"500 g", 2100}};                                   // sin proveedor ni medida (celdas vacías)
        QCOMPARE(s.previsualizarImportacion({nueva}), qMakePair(0, 1));
        QCOMPARE(s.importar({nueva}), qMakePair(0, 1));
        const Producto g = *s.obtener(id);
        QCOMPARE(g.cantidad, 7);                                             // no se pisó
        QCOMPARE(g.precios.first().precio, 2100.0);                          // precio actualizado
        QCOMPARE(g.proveedor, QString("ZUCCHI"));                            // lo vacío no borra
        QCOMPARE(g.medidaBolsa, QString("12x30"));
        QCOMPARE(s.listar().size(), 1);
    }

    void mismoNombreEnOtraCategoriaEsOtroProducto()
    {
        Stock s(":memory:");
        QCOMPARE(s.importar({importado("ENELDO", "Condimentos"), importado("ENELDO", "Semillas")}), qMakePair(2, 0));
    }

    // ---------------------------------------------------------------- bases de versiones anteriores
    void migraBaseDeLaVersion1_1()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("vieja.db");
        crearBaseVieja(ruta, true);
        {
            Stock s(ruta);
            QVERIFY2(s.abierta(), qPrintable(s.errorApertura()));
            const auto lista = s.listar();
            QCOMPARE(lista.size(), 2);
            const Producto harina = lista[0].nombre == "Harina" ? lista[0] : lista[1];
            const Producto sal = lista[0].nombre == "Sal" ? lista[0] : lista[1];
            QCOMPARE(harina.cantidad, 4);                                     // no se pierde nada
            QCOMPARE(harina.proveedor, QString("Smile"));
            QCOMPARE(harina.precios.size(), 1);                               // el precio único pasó a la tabla de precios
            QCOMPARE(harina.precios[0].presentacion, QString("500 g"));
            QCOMPARE(harina.precios[0].precio, 600.0);
            QCOMPARE(sal.precios[0].presentacion, QString(""));
            QCOMPARE(sal.precios[0].precio, 300.0);
            QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{harina.id, 1, "500 g", 600}}).ok);   // y ya se puede vender
        }
        Stock otraVez(ruta);                                                  // abrir de nuevo no duplica los precios
        for (const Producto& p : otraVez.listar()) QCOMPARE(p.precios.size(), 1);
    }

    void migraBaseDeLaVersion1_0()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("v10.db");
        crearBaseVieja(ruta, false);
        Stock s(ruta);
        QVERIFY2(s.abierta(), qPrintable(s.errorApertura()));
        const Producto p = s.listar().first();
        QCOMPARE(p.nombre, QString("Viejo"));
        QCOMPARE(p.precios.first().precio, 100.0);
        QCOMPARE(p.proveedor, QString(""));
    }

    void backupGeneraUnaCopiaQueSeAbre()
    {
        QTemporaryDir dir;
        {
            Stock s(dir.filePath("stock.db"));
            s.crear(producto("Yerba", 3, {{"", 100}}));
            QVERIFY(s.backup(dir.filePath("copias/copia.db")).ok);
        }
        Stock copia(dir.filePath("copias/copia.db"));
        QCOMPARE(copia.listar().first().nombre, QString("Yerba"));
    }

    // ---- 2.3.0: costo en las compras, reportes y avisos

    void compraGuardaElCostoYElTotal()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Avena", 0, {{"500 g", 4000}})).id;
        const ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Compra, {{id, 10, QString(), 2500}});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 25000.0);
        QCOMPARE(s.obtener(id)->cantidad, 10);
        QCOMPARE(s.operaciones(1).first().items.first().precioUnitario, 2500.0);
        // Una compra sin costo no cambia el promedio; otra con costo distinto sí (ponderado por cantidad)
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{id, 5, QString(), 0}}).ok);
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{id, 10, QString(), 3500}}).ok);
        QCOMPARE(s.costoPromedio(id), 3000.0);
    }

    void reporteDeVentasYGanancia()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 0, {{"500 g", 4000}})).id;
        const qint64 sal = s.crear(producto("Sal", 20, {{"", 300}})).id;      // sin compras: sin costo
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 10, QString(), 2500}}).ok);
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{avena, 3, "500 g", 4000}, {sal, 2, QString(), 300}}).ok);
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, "500 g", 3800}}).ok);

        const QDate hoy = QDate::currentDate();
        const Reporte r = s.reporte(hoy.addDays(-1), hoy);
        QCOMPARE(r.cantidadVentas, 2);
        QCOMPARE(r.ventas, 3.0 * 4000 + 2 * 300 + 3800);
        QCOMPARE(r.compras, 25000.0);
        QCOMPARE(r.unidadesVendidas, 6);
        QCOMPARE(r.unidadesSinCosto, 2);                       // las 2 de sal
        QCOMPARE(r.ventasConCosto, 3.0 * 4000 + 3800);
        QCOMPARE(r.costoDeLoVendido, 4.0 * 2500);
        QCOMPARE(r.ganancia, 3.0 * 4000 + 3800 - 4 * 2500);
        QCOMPARE(r.masVendidos.first().nombre, QStringLiteral("Avena"));
        QCOMPARE(r.masVendidos.first().cantidad, 4);
        QCOMPARE(r.ventasPorDia.size(), 1);
        QCOMPARE(r.ventasPorDia.first().first, hoy);
        QCOMPARE(r.ventasPorMes.size(), 1);
        QCOMPARE(r.ventasPorMes.first().first, hoy.toString("yyyy-MM"));

        // Otro período: nada
        const Reporte vacio = s.reporte(hoy.addDays(-30), hoy.addDays(-2));
        QCOMPARE(vacio.cantidadVentas, 0);
        QCOMPARE(vacio.ventas, 0.0);
        QVERIFY(vacio.masVendidos.isEmpty());
    }

    void gananciaConPorcentajeDelProducto()
    {
        Stock s(":memory:");
        const std::optional<Columna> col = columnaGanancia(s);
        QVERIFY(col);
        QVERIFY(col->propia());                                 // así la entienden las versiones anteriores
        QCOMPARE(col->tipo, TipoColumna::Numero);
        QVERIFY(!col->visible);

        Producto yerba = producto("Yerba", 10, {{"1 kg", 1300}});
        yerba.extra.insert(UUID_COLUMNA_GANANCIA, "30");        // costo 1000 + 30 % = 1300
        const qint64 idYerba = s.crear(yerba).id;
        Producto arroz = producto("Arroz", 10, {{"", 500}});
        arroz.extra.insert(UUID_COLUMNA_GANANCIA, "25");        // tiene compras, pero manda el porcentaje
        const qint64 idArroz = s.crear(arroz).id;
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{idArroz, 5, QString(), 450}}).ok);
        const qint64 idSal = s.crear(producto("Sal", 10, {{"", 300}})).id;   // sin porcentaje ni compras
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{idYerba, 2, "1 kg", 1300}, {idArroz, 1, QString(), 500},
                                                            {idSal, 1, QString(), 300}}).ok);

        const QDate hoy = QDate::currentDate();
        Reporte r = s.reporte(hoy, hoy);
        QCOMPARE(r.ventasConCosto, 2600.0 + 500);
        QCOMPARE(r.costoDeLoVendido, 2000.0 + 400);
        QCOMPARE(r.ganancia, 600.0 + 100);
        QCOMPARE(r.unidadesSinCosto, 1);                       // la sal

        // Sin porcentaje, el arroz vuelve al costo de las compras (450)
        arroz = *s.obtener(idArroz);
        arroz.extra.remove(UUID_COLUMNA_GANANCIA);
        QVERIFY(s.actualizar(arroz).ok);
        r = s.reporte(hoy, hoy);
        QCOMPARE(r.ganancia, 600.0 + 50);

        // Si se elimina la columna, el porcentaje ya no cuenta
        QVERIFY(s.eliminarColumna(col->id).ok);
        r = s.reporte(hoy, hoy);
        QCOMPARE(r.unidadesSinCosto, 3);
    }

    void columnaGananciaSeCreaUnaSolaVez()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("ganancia.db");
        {
            Stock s(ruta);
            QVERIFY(s.eliminarColumna(columnaGanancia(s)->id).ok);
        }
        Stock s(ruta);
        QVERIFY(!columnaGanancia(s));                           // eliminada: no vuelve sola
        QCOMPARE(s.columnas().size(), 10);
    }

    void alertasDeStockYVencimiento()
    {
        Stock s(":memory:");
        const QDate hoy(2026, 11, 13);
        Producto poco = producto("Avena", 2, {});
        poco.stockMinimo = 5;
        Producto nada = producto("Harina", 0, {});
        nada.stockMinimo = 1;
        Producto bien = producto("Sal", 10, {});
        bien.stockMinimo = 3;
        Producto vencido = producto("Yogur", 4, {});
        vencido.vencimiento = "2026-11-01";
        Producto porVencer = producto("Queso", 4, {});
        porVencer.vencimiento = "2026-11-20";
        Producto lejos = producto("Arroz", 4, {});
        lejos.vencimiento = "2027-06-01";
        Producto vencidoSinStock = producto("Leche", 0, {});
        vencidoSinStock.vencimiento = "2026-10-01";
        for (const Producto& p : {poco, nada, bien, vencido, porVencer, lejos, vencidoSinStock}) QVERIFY(s.crear(p).ok);

        const QList<Alerta> a = s.alertas(30, hoy);
        QStringList textos;
        for (const Alerta& x : a) textos << x.nombre + ": " + x.detalle;
        QCOMPARE(textos, (QStringList{"Harina: sin stock (mínimo 1)", "Avena: quedan 2 (mínimo 5)",
                                      "Yogur: venció el 01/11/2026", "Queso: vence en 7 días"}));
        QCOMPARE(a.at(2).tipo, Alerta::Tipo::Vencido);
        QCOMPARE(a.at(3).tipo, Alerta::Tipo::PorVencer);
        QCOMPARE(s.alertas(3, hoy).size(), 3);                // el queso todavía no
    }
    // ---------------------------------------------------------------- 2.10.0: historial, anular, deshacer, copias
    void anularVentaDevuelveElStockYNoCuentaEnReportes()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"500 g", 100}})).id;
        const ResultadoOperacion venta = s.registrarOperacion(TipoOperacion::Venta, {{avena, 3, "500 g", 100}});
        QVERIFY(venta.ok);
        QCOMPARE(s.obtener(avena)->cantidad, 7);
        const QDate hoy = QDate::currentDate();
        QCOMPARE(s.reporte(hoy, hoy).ventas, 300.0);

        QVERIFY(s.anularOperacion(venta.id).ok);
        QCOMPARE(s.obtener(avena)->cantidad, 10);                 // volvió al stock
        const Reporte r = s.reporte(hoy, hoy);
        QCOMPARE(r.ventas, 0.0);                                   // y ya no cuenta
        QCOMPARE(r.cantidadVentas, 0);
        QVERIFY(r.masVendidos.isEmpty());
        const QList<Operacion> ops = s.operaciones();
        QCOMPARE(ops.size(), 1);                                   // no se borra: queda marcada
        QVERIFY(ops.first().estaAnulada());
        QVERIFY(!s.anularOperacion(venta.id).ok);                  // dos veces no
        QCOMPARE(s.obtener(avena)->cantidad, 10);
        QVERIFY(!s.anularOperacion(9999).ok);
    }

    void anularCompraNoDejaElStockNegativo()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 0, {})).id;
        const qint64 compra = s.registrarOperacion(TipoOperacion::Compra, {{avena, 5, QString(), 80}}).id;
        QCOMPARE(s.costoPromedio(avena), 80.0);
        const qint64 venta = s.registrarOperacion(TipoOperacion::Venta, {{avena, 4, QString(), 100}}).id;
        QCOMPARE(s.obtener(avena)->cantidad, 1);
        const Resultado r = s.anularOperacion(compra);             // ya se vendieron 4 de los 5
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("Avena"), qPrintable(r.error));
        QCOMPARE(s.obtener(avena)->cantidad, 1);                   // no se tocó nada
        QVERIFY(!s.operaciones().last().estaAnulada());
        QVERIFY(s.anularOperacion(venta).ok);                      // primero la venta (una devolución)
        QVERIFY(s.anularOperacion(compra).ok);
        QCOMPARE(s.obtener(avena)->cantidad, 0);
        QCOMPARE(s.costoPromedio(avena), 0.0);                     // la compra anulada ya no da el costo
    }

    void historialPorTipoYFechas()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 100}})).id;
        const qint64 v1 = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}}).id;
        s.registrarOperacion(TipoOperacion::Compra, {{avena, 2, QString(), 0}});
        s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 100}, {avena, 1, QString(), 90}});
        QVERIFY(s.anularOperacion(v1).ok);
        const QDate hoy = QDate::currentDate();

        FiltroOperaciones f;
        QCOMPARE(s.operaciones(f).size(), 3);
        f.tipo = TipoOperacion::Venta;
        QCOMPARE(s.operaciones(f).size(), 2);
        f.conAnuladas = false;
        const QList<Operacion> vigentes = s.operaciones(f);
        QCOMPARE(vigentes.size(), 1);
        QCOMPARE(vigentes.first().items.size(), 2);                // con el detalle
        QCOMPARE(vigentes.first().items.first().productoUuid, s.obtener(avena)->uuid);
        QCOMPARE(vigentes.first().total, 290.0);
        f = FiltroOperaciones{};
        f.tipo = TipoOperacion::Compra;
        QCOMPARE(s.operaciones(f).size(), 1);
        f = FiltroOperaciones{};
        f.desde = hoy.addDays(1);
        QCOMPARE(s.operaciones(f).size(), 0);
        f.desde = hoy;
        f.hasta = hoy;
        QCOMPARE(s.operaciones(f).size(), 3);
        f.desde = QDate();
        f.hasta = hoy.addDays(-1);
        QCOMPARE(s.operaciones(f).size(), 0);
        f = FiltroOperaciones{};
        f.limite = 2;
        QCOMPARE(s.operaciones(f).size(), 2);
    }

    void ventaConMedioDePagoClienteYDescuento()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 1000}})).id;
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, {"Efectivo", "", 2500}).ok);   // más que el total
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, {"", "", -1}).ok);
        QCOMPARE(s.obtener(avena)->cantidad, 10);
        const ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, {" Efectivo ", "Juana  Pérez", 500});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 1500.0);
        const Operacion o = s.operaciones().first();
        QCOMPARE(o.medioPago, QString("Efectivo"));
        QCOMPARE(o.cliente, QString("Juana Pérez"));
        QCOMPARE(o.descuento, 500.0);
        QCOMPARE(o.total, 1500.0);
        const QDate hoy = QDate::currentDate();
        const Reporte rep = s.reporte(hoy, hoy);
        QCOMPARE(rep.ventas, 1500.0);
        QCOMPARE(rep.masVendidos.first().importe, 1500.0);         // el descuento se reparte en lo vendido
        // En la compra no hay descuento ni medio de pago
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 300}}, {"Efectivo", "X", 100}).ok);
        const Operacion compra = s.operaciones().first();
        QCOMPARE(compra.total, 300.0);
        QVERIFY(compra.medioPago.isEmpty());
        QCOMPARE(compra.descuento, 0.0);
    }

    // 2.11.0: recargo, y descuento/recargo en porcentaje (sobre el subtotal, guardados en pesos)
    void ventaConRecargoYPorcentajes()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 1000}})).id;
        const auto datos = [](double desc, bool descPct, double rec, bool recPct) {
            DatosVenta d;
            d.descuento = desc; d.descuentoEnPorcentaje = descPct; d.recargo = rec; d.recargoEnPorcentaje = recPct;
            return d;
        };
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 1000}}, datos(101, true, 0, false)).ok);  // más del 100 %
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 1000}}, datos(0, false, -5, false)).ok);
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 1000}}, datos(1200, false, 100, false)).ok); // queda negativo
        QCOMPARE(s.obtener(avena)->cantidad, 10);

        // 2 × 1000 = 2000; − 10 % (200) + $ 300 = 2100
        ResultadoOperacion r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, datos(10, true, 300, false));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 2100.0);
        Operacion o = s.operaciones().first();
        QCOMPARE(o.descuento, 200.0);
        QCOMPARE(o.recargo, 300.0);
        QCOMPARE(o.total, 2100.0);

        // 1 × 999,99 + 10 % de recargo = 1099,99 (redondeado a centavos)
        r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 999.99}}, datos(0, false, 10, true));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 1099.99);
        QCOMPARE(s.operaciones().first().recargo, 100.0);

        // 100 % de descuento con recargo: los dos sobre el subtotal, queda el recargo
        r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 1000}}, datos(100, true, 5, true));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.total, 50.0);

        const QDate hoy = QDate::currentDate();
        const Reporte rep = s.reporte(hoy, hoy);
        QCOMPARE(rep.ventas, 2100.0 + 1099.99 + 50.0);
        QCOMPARE(rep.masVendidos.first().importe, 2100.0 + 1099.99 + 50.0);   // descuento y recargo se reparten en lo vendido

        // La compra no lleva recargo
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 300}}, datos(0, false, 50, false)).ok);
        QCOMPARE(s.operaciones().first().total, 300.0);
        QCOMPARE(s.operaciones().first().recargo, 0.0);
    }

    void restaurarDeshaceEliminar()
    {
        Stock s(":memory:");
        const QString marca = s.columna(s.agregarColumna("Marca", TipoColumna::Texto).id)->uuid;
        Producto p = producto("Avena", 5, {{"500 g", 1900}, {"1 kg", 3500}}, "779123");
        p.extra.insert(marca, "Sol");
        p.notas = "fina";
        const qint64 id = s.crear(p).id;
        QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{id, 2, "500 g", 1900}}).ok);
        const Producto antes = *s.obtener(id);
        QVERIFY(s.eliminar(id).ok);
        QVERIFY(!s.obtener(id));
        QVERIFY(s.listar().isEmpty());

        const Resultado r = s.restaurar(antes);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.id, id);
        const auto despues = s.obtener(id);
        QVERIFY(despues);
        QCOMPARE(despues->uuid, antes.uuid);
        QCOMPARE(despues->codigo, QString("779123"));
        QCOMPARE(despues->cantidad, 3);                            // el stock sale de los movimientos, que no se borraron
        QCOMPARE(despues->precios.size(), 2);
        QCOMPARE(despues->extra.value(marca), QString("Sol"));
        QCOMPARE(despues->notas, QString("fina"));
        QVERIFY(!s.restaurar(antes).ok);                           // ya no está eliminado

        // Si mientras tanto otro producto tomó el código, vuelve sin código
        QVERIFY(s.eliminar(id).ok);
        QVERIFY(s.crear(producto("Otra avena", 0, {}, "779123")).ok);
        QVERIFY(s.restaurar(antes).ok);
        QVERIFY(s.obtener(id)->codigo.isEmpty());
    }

    void obtenerPorCodigoExacto()
    {
        Stock s(":memory:");
        const qint64 id = s.crear(producto("Avena", 1, {}, "779123")).id;
        QCOMPARE(s.obtenerPorCodigo(" 779123 ")->id, id);
        QVERIFY(!s.obtenerPorCodigo("77912"));                     // un pedazo no alcanza
        QVERIFY(!s.obtenerPorCodigo(""));
        QVERIFY(s.eliminar(id).ok);
        QVERIFY(!s.obtenerPorCodigo("779123"));
    }

    void copiaDiariaGuardaLasUltimasSiete()
    {
        QTemporaryDir dir;
        Stock s(dir.filePath("stock.db"));
        QVERIFY(s.crear(producto("Avena", 3, {})).ok);
        QVERIFY(s.backup(dir.filePath("backups/stock_20261101_100000.db")).ok);   // una hecha a mano
        const QDate inicio(2026, 11, 1);
        for (int i = 0; i < 9; ++i) {
            const Resultado r = s.copiaDiaria(inicio.addDays(i));
            QVERIFY2(r.ok, qPrintable(r.error));
            QCOMPARE(r.id, qint64(1));
        }
        QCOMPARE(s.copiaDiaria(inicio.addDays(8)).id, qint64(0));  // la del día ya está
        const QDir copias(s.carpetaCopias());
        const QStringList automaticas = copias.entryList({"automatica_*"}, QDir::Files, QDir::Name);
        QCOMPARE(automaticas.size(), 7);
        QCOMPARE(automaticas.first(), QString("automatica_2026-11-03.db"));
        QCOMPARE(automaticas.last(), QString("automatica_2026-11-09.db"));
        QVERIFY(copias.exists("stock_20261101_100000.db"));        // las hechas a mano no se tocan
        {
            Stock copia(copias.filePath(automaticas.last()));      // y la copia se abre con sus datos
            QVERIFY(copia.abierta());
            QCOMPARE(copia.listar().size(), 1);
        }
        Stock memoria(":memory:");
        QCOMPARE(memoria.copiaDiaria().id, qint64(0));
    }

    // 2.14.0: ventas pendientes de cobro
    void ventaPendienteBajaElStockYSumaRecienAlCobrarla()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("pendiente.db");
        Stock s(ruta);
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 1000}})).id;
        DatosVenta d;
        d.pendiente = true;
        d.medioPago = "Efectivo";
        QVERIFY(!s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, d).ok);     // falta el cliente
        QCOMPARE(s.obtener(avena)->cantidad, 10);
        d.cliente = " Juana  Pérez ";
        const ResultadoOperacion v = s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 1000}}, d);
        QVERIFY2(v.ok, qPrintable(v.error));
        QCOMPARE(s.obtener(avena)->cantidad, 8);                    // el stock baja en el momento
        const QDate hoy = QDate::currentDate(), ayer = hoy.addDays(-1);
        QCOMPARE(s.reporte(hoy, hoy).ventas, 0.0);                  // los montos, no
        QCOMPARE(s.reporte(hoy, hoy).cantidadVentas, 0);
        QCOMPARE(s.reporte(hoy, hoy).unidadesVendidas, 0);
        QVERIFY(s.reporte(hoy, hoy).ventasPorDia.isEmpty());
        QCOMPARE(s.pendientesDeCobro().size(), 1);
        QVERIFY(s.pendientesDeCobro().first().faltaCobrar());
        QVERIFY(s.pendientesDeCobro().first().medioPago.isEmpty()); // se anota al cobrar

        // Se la llevó ayer y la paga hoy: suma hoy
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "ayer");
            db.setDatabaseName(ruta);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec("UPDATE operaciones SET fecha = '" + ayer.toString(Qt::ISODate) + "T10:00:00'"));
            db.close();
        }
        QSqlDatabase::removeDatabase("ayer");
        QVERIFY(s.cobrarOperaciones({v.id}, "Transferencia").ok);
        QCOMPARE(s.obtener(avena)->cantidad, 8);                    // el stock no se vuelve a tocar
        QCOMPARE(s.reporte(ayer, ayer).ventas, 0.0);
        QCOMPARE(s.reporte(hoy, hoy).ventas, 2000.0);
        QCOMPARE(s.reporte(hoy, hoy).cantidadVentas, 1);
        QCOMPARE(s.reporte(hoy, hoy).ventasPorDia.first().first, hoy);
        QCOMPARE(s.reporte(hoy, hoy).masVendidos.first().cantidad, 2);
        QVERIFY(s.pendientesDeCobro().isEmpty());
        const Operacion o = s.operaciones().first();
        QCOMPARE(o.medioPago, QString("Transferencia"));
        QCOMPARE(o.cliente, QString("Juana Pérez"));
        QVERIFY(!o.faltaCobrar());
        QVERIFY(!s.cobrarOperaciones({v.id}, "Efectivo").ok);       // dos veces no
        QCOMPARE(s.operaciones().first().medioPago, QString("Transferencia"));
    }

    void cobrarVariasEsTodoONadaYAnularDevuelveElStock()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 100}})).id;
        DatosVenta d;
        d.pendiente = true;
        d.cliente = "Juana";
        const qint64 a = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}}, d).id;
        d.cliente = "Beto";
        const qint64 b = s.registrarOperacion(TipoOperacion::Venta, {{avena, 3, QString(), 100}}, d).id;
        const qint64 comun = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}}, {"Efectivo", "JUANA", 0}).id;
        QCOMPARE(s.clientes(), QStringList({"Beto", "JUANA"}));     // sin repetir por mayúsculas
        QCOMPARE(s.pendientesDeCobro().size(), 2);
        QCOMPARE(s.pendientesDeCobro().first().id, a);              // de la más vieja a la más nueva
        QVERIFY(!s.cobrarOperaciones({a, comun}, "Efectivo").ok);   // una no estaba pendiente: no se cobra ninguna
        QVERIFY(!s.cobrarOperaciones({}, "Efectivo").ok);
        QVERIFY(!s.cobrarOperaciones({9999}, "Efectivo").ok);
        QCOMPARE(s.pendientesDeCobro().size(), 2);

        QVERIFY(s.anularOperacion(b).ok);                           // devolvió todo
        QCOMPARE(s.obtener(avena)->cantidad, 8);
        QCOMPARE(s.pendientesDeCobro().size(), 1);
        QVERIFY(!s.cobrarOperaciones({b}, "Efectivo").ok);
        QVERIFY(s.cobrarOperaciones({a}, "Efectivo").ok);
        const QDate hoy = QDate::currentDate();
        QCOMPARE(s.reporte(hoy, hoy).ventas, 200.0);
        QVERIFY(s.anularOperacion(a).ok);                           // cobrada y después devuelta
        QCOMPARE(s.reporte(hoy, hoy).ventas, 100.0);
        QCOMPARE(s.obtener(avena)->cantidad, 9);
        // Una compra nunca queda pendiente
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 0}}, d).ok);
        QVERIFY(s.pendientesDeCobro().isEmpty());
    }

    // 2.15.0: cobrar solo algunos productos
    void cobrarUnProductoDivideLaVenta()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 10, {{"", 100}})).id;
        const qint64 mani = s.crear(producto("Maní", 10, {{"", 300}})).id;
        const qint64 nuez = s.crear(producto("Nuez", 10, {{"", 50}})).id;
        DatosVenta d;
        d.pendiente = true;
        d.cliente = "Juana";
        d.descuento = 100;                                          // subtotal 600 (200 + 300 + 100): total 500
        const qint64 v = s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, "1 kg", 100}, {mani, 1, QString(), 300}, {nuez, 2, QString(), 50}}, d).id;
        const Operacion original = s.pendientesDeCobro().first();
        QCOMPARE(parteDeVenta(original, {1}).total, 250.0);         // 300 − la mitad del descuento
        QVERIFY(!s.cobrar({{v, {3}}}, "Efectivo").ok);
        QVERIFY(!s.cobrar({{v, {0}}, {v, {1}}}, "Efectivo").ok);    // la misma venta dos veces: nada
        QVERIFY(!s.cobrar({{v, {0}}}, "Efectivo", -1).ok);
        QCOMPARE(s.operaciones().size(), 1);

        const Resultado r = s.cobrar({{v, {1}}}, " Transferencia ");
        QVERIFY2(r.ok, qPrintable(r.error));
        const QDate hoy = QDate::currentDate();
        QCOMPARE(s.reporte(hoy, hoy).ventas, 250.0);
        QCOMPARE(s.reporte(hoy, hoy).cantidadVentas, 1);
        QCOMPARE(s.reporte(hoy, hoy).masVendidos.size(), 1);
        QCOMPARE(s.reporte(hoy, hoy).masVendidos.first().nombre, QString("Maní"));
        QCOMPARE(s.obtener(avena)->cantidad, 8);                    // el stock no se mueve
        QCOMPARE(s.obtener(mani)->cantidad, 9);
        QCOMPARE(s.obtener(nuez)->cantidad, 8);
        QCOMPARE(s.pendientesDeCobro().size(), 1);
        Operacion resto = s.pendientesDeCobro().first();
        QCOMPARE(resto.total, 250.0);
        QCOMPARE(resto.descuento, 50.0);
        QCOMPARE(resto.fecha, original.fecha);
        QCOMPARE(resto.cliente, QString("Juana"));
        QCOMPARE(resto.items.size(), 2);
        QCOMPARE(resto.items.first().presentacion, QString("1 kg"));
        for (const Operacion& o : s.operaciones()) {
            QCOMPARE(o.reemplazada, o.id == v);
            QCOMPARE(o.dividida, o.id == v);
            QCOMPARE(o.estaAnulada(), o.id == v);
            if (!o.cobrada.isEmpty()) QCOMPARE(o.medioPago, QString("Transferencia"));
        }

        // Se vuelve a dividir lo que quedaba, y al final se cobra el resto
        QVERIFY(s.cobrar({{resto.id, {0}}}, "Efectivo").ok);
        resto = s.pendientesDeCobro().first();
        QCOMPARE(resto.items.size(), 1);
        QCOMPARE(resto.items.first().nombre, QString("Nuez"));
        QVERIFY(s.cobrarOperaciones({resto.id}, "Efectivo").ok);
        QVERIFY(s.pendientesDeCobro().isEmpty());
        QCOMPARE(s.reporte(hoy, hoy).ventas, 500.0);                // lo mismo que debía, ni un centavo de más
        QCOMPARE(s.obtener(avena)->cantidad, 8);
        QCOMPARE(s.obtener(nuez)->cantidad, 8);
    }

    void losCentavosDeLasPartesSumanElTotal()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 30, {{"", 1}})).id;
        DatosVenta d;
        d.pendiente = true;
        d.cliente = "Juana";
        d.descuento = 10;
        d.recargo = 1;
        const qint64 v = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, "a", 33.33}, {avena, 1, "b", 33.33}, {avena, 1, "c", 33.35}}, d).id;
        const double debia = s.pendientesDeCobro().first().total;
        QVERIFY(s.cobrar({{v, {0, 2}}}, "Efectivo").ok);
        QCOMPARE(s.obtener(avena)->cantidad, 27);
        double suma = 0;
        for (const Operacion& o : s.operaciones()) if (!o.estaAnulada()) {
            suma += o.total;
            double items = 0;
            for (const ItemOperacion& i : o.items) items += i.cantidad * i.precioUnitario;
            QVERIFY(std::abs(items - o.descuento + o.recargo - o.total) < 0.005);
        }
        QVERIFY(std::abs(suma - debia) < 0.005);
    }

    // 2.15.0: recargo al cobrar (paga con tarjeta)
    void recargoAlCobrar()
    {
        Stock s(":memory:");
        const qint64 avena = s.crear(producto("Avena", 20, {{"", 100}})).id;
        DatosVenta d;
        d.pendiente = true;
        d.cliente = "Juana";
        const qint64 a = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}}, d).id;
        const qint64 b = s.registrarOperacion(TipoOperacion::Venta, {{avena, 2, QString(), 100}}, d).id;
        const QDate hoy = QDate::currentDate();
        QVERIFY(s.cobrar({{a, {}}, {b, {}}}, "Crédito", 10, false).ok);     // $ 10 entre las dos: 3,33 y 6,67
        QCOMPARE(s.reporte(hoy, hoy).ventas, 310.0);
        QCOMPARE(s.reporte(hoy, hoy).cantidadVentas, 2);
        QVERIFY(s.pendientesDeCobro().isEmpty());
        QCOMPARE(s.obtener(avena)->cantidad, 17);
        for (const Operacion& o : s.operaciones()) {
            if (o.estaAnulada()) { QVERIFY(o.reemplazada && !o.dividida); continue; }
            QCOMPARE(o.medioPago, QString("Crédito"));
            QCOMPARE(o.recargo, o.items.first().cantidad == 1 ? 3.33 : 6.67);
        }
        // En porcentaje y sobre un solo producto
        const qint64 c = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}, {avena, 3, QString(), 100}}, d).id;
        QVERIFY(s.cobrar({{c, {0}}}, "Crédito", 15, true).ok);
        QCOMPARE(s.reporte(hoy, hoy).ventas, 425.0);
        QCOMPARE(s.pendientesDeCobro().first().total, 300.0);
        QCOMPARE(s.pendientesDeCobro().first().recargo, 0.0);
        QCOMPARE(s.obtener(avena)->cantidad, 13);
    }

    void columnasNuevasSinCambiarElEsquema()
    {
        // La 2.9.x tiene que poder seguir abriendo la base: el número de esquema no cambia
        QTemporaryDir dir;
        const QString ruta = dir.filePath("v21.db");
        crearBaseDe2_1(ruta);
        {
            Stock s(ruta);
            QVERIFY(s.abierta());
            const qint64 avena = s.listar().first().id;
            QVERIFY(s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), 100}}, {"Débito", "", 10}).ok);
            QVERIFY(s.anularOperacion(s.operaciones().first().id).ok);
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "esquema");
            db.setDatabaseName(ruta);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("PRAGMA user_version") && q.next());
            QCOMPARE(q.value(0).toInt(), Stock::VERSION_ESQUEMA);
            QCOMPARE(Stock::VERSION_ESQUEMA, 4);
            // lo que hace la 2.9.x al registrar una venta (sin las columnas nuevas) sigue andando
            QVERIFY2(q.exec("INSERT INTO operaciones (uuid, tipo, fecha, total) VALUES ('vieja', 'venta', '2026-11-26T10:00:00', 5)"),
                     qPrintable(q.lastError().text()));
            db.close();
        }
        QSqlDatabase::removeDatabase("esquema");
        Stock s(ruta);
        QVERIFY(s.abierta());
        QCOMPARE(s.operaciones().size(), 4);
    }

    // 2.16.0: qué pedirle a cada proveedor. Un guion por producto; «hoy» es fijo y las fechas se corren a mano.
    void queComprarSegunLoVendido()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("comprar.db");
        const QDate hoy(2026, 12, 26);
        Stock s(ruta);
        const auto sql = [&ruta](const QString& sentencia) {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fechas");
                db.setDatabaseName(ruta);
                QVERIFY(db.open());
                QSqlQuery q(db);
                QVERIFY2(q.exec(sentencia), qPrintable(q.lastError().text()));
                db.close();
            }
            QSqlDatabase::removeDatabase("fechas");
        };
        const auto crear = [&](const char* nombre, int cantidad, const char* proveedor, int minimo, int hace) {
            Producto p = producto(QString::fromUtf8(nombre), cantidad, {});
            p.proveedor = QString::fromUtf8(proveedor);
            p.stockMinimo = minimo;
            const qint64 id = s.crear(p).id;
            sql(QStringLiteral("UPDATE ajustes_stock SET fecha = '%1T09:00:00' WHERE producto_uuid = '%2'")
                    .arg(hoy.addDays(-hace).toString(Qt::ISODate), s.obtener(id)->uuid));
            return id;
        };
        const auto vender = [&](qint64 id, int cantidad, int hace, bool pendiente = false) {
            DatosVenta d;
            d.pendiente = pendiente;
            d.cliente = pendiente ? "Juana" : "";
            const auto r = s.registrarOperacion(TipoOperacion::Venta, {{id, cantidad, QString(), 100}}, d);
            QVERIFY2(r.ok, qPrintable(r.error));
            sql(QStringLiteral("UPDATE operaciones SET fecha = '%1T10:00:00' WHERE id = %2").arg(hoy.addDays(-hace).toString(Qt::ISODate)).arg(r.id));
        };
        const auto pedido = [&](int semanas) {
            QStringList l;
            for (const ProductoAPedir& p : s.queComprar(semanas, hoy))
                l << QStringLiteral("%1/%2: %3 en %4, quedan %5, pedir %6").arg(p.proveedor, p.nombre).arg(p.vendidas).arg(p.dias).arg(p.quedan).arg(p.pedir);
            return l;
        };
        QVERIFY(s.queComprar(2, hoy).isEmpty());
        {
            // En dos lados: va con el primero, si ese existe solo
            Stock dos(":memory:");
            for (const char* prov : {"SOL", "Sol/Luna", "sol o Titán", "SOL - Z", "Z/S", "Coca-Cola", "Coca-Cola/Sol", "Juan", "Juan-Carlos", "Juan-Sol"}) {
                Producto p = producto(QString::fromUtf8(prov), 0, {});
                p.proveedor = QString::fromUtf8(prov);
                p.stockMinimo = 1;
                QVERIFY(dos.crear(p).ok);
            }
            QStringList l;
            for (const ProductoAPedir& p : dos.queComprar(2)) l << p.nombre + " > " + p.proveedor + " > " + p.otroProveedor;
            QCOMPARE(l, (QStringList{"Coca-Cola > Coca-Cola > ", "Coca-Cola/Sol > Coca-Cola > Sol", "Juan > Juan > ",
                                     "Juan-Sol > Juan > Sol", "Juan-Carlos > Juan-Carlos > ", "SOL > SOL > ", "SOL - Z > SOL > Z", "sol o Titán > SOL > Titán",
                                     "Sol/Luna > SOL > Luna", "Z/S > Z/S > "}));
        }

        const qint64 avena = crear("Avena", 40, "Molinos", 0, 90);     // 28 en 8 semanas: 3,5 por semana
        vender(avena, 16, 10);
        vender(avena, 12, 40);
        vender(avena, 1, 56);                                          // hace justo 8 semanas: ya no cuenta
        const qint64 mani = crear("Maní", 6, " MOLINOS ", 0, 90);      // se agotó hace 41 días: se vendía seguido
        vender(mani, 6, 41);
        crear("Sal", 3, "", 3, 90);                                    // sin ventas, pero en su mínimo
        crear("Yerba", 0, "Molinos", 0, 90);                           // ni ventas ni mínimo: no se pide
        const qint64 nuez = crear("Nuez", 2, "Andes", 0, 3);           // recién llegada: no se cuenta como 5 por semana
        vender(nuez, 1, 2);
        vender(nuez, 1, 0, true);                                      // pendiente de cobro: igual salió del stock
        const qint64 pasas = crear("Pasas", 5, "Andes", 0, 90);
        vender(pasas, 5, 5);
        for (const Operacion& o : s.operaciones())
            if (!o.estaAnulada() && o.items.first().nombre == "Pasas") QVERIFY(s.anularOperacion(o.id).ok);
        const qint64 borrado = crear("Borrado", 5, "Andes", 0, 90);
        vender(borrado, 5, 5);
        QVERIFY(s.eliminar(borrado).ok);

        QCOMPARE(pedido(2), (QStringList{"Andes/Nuez: 2 en 14, quedan 0, pedir 2",
                                         "MOLINOS/Maní: 6 en 15, quedan 0, pedir 6",
                                         "/Sal: 0 en 0, quedan 3, pedir 1"}));
        QCOMPARE(pedido(4), (QStringList{"Andes/Nuez: 2 en 14, quedan 0, pedir 4",
                                         "MOLINOS/Avena: 28 en 56, quedan 11, pedir 3",
                                         "MOLINOS/Maní: 6 en 15, quedan 0, pedir 12",
                                         "/Sal: 0 en 0, quedan 3, pedir 1"}));
        // Llega la mercadería: deja de pedirla
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{nuez, 4, QString(), 0}, {mani, 12, QString(), 0}}).ok);
        QCOMPARE(pedido(2), (QStringList{"/Sal: 0 en 0, quedan 3, pedir 1"}));
        // Sin esas columnas no hay mínimos ni proveedores
        QVERIFY(s.eliminarColumna(s.columnaPorClave(CLAVE_PROVEEDOR)->id).ok);
        QCOMPARE(pedido(4), (QStringList{"/Avena: 28 en 56, quedan 11, pedir 3", "/Sal: 0 en 0, quedan 3, pedir 1"}));
        QVERIFY(s.eliminarColumna(s.columnaPorClave(CLAVE_STOCK_MIN)->id).ok);
        QCOMPARE(pedido(2), QStringList());
    }

    // 2.20.0: la foto de cada producto
    void laFotoDeCadaProducto()
    {
        QTemporaryDir dir;
        Stock s(dir.filePath("fotos.db"));
        const qint64 avena = s.crear(producto("Avena", 1, {})).id, sal = s.crear(producto("Sal", 1, {})).id;
        const QByteArray una = QByteArray("\xFF\xD8\xFF\0uno\0'", 9), otra("\xFF\xD8\xFFotra");
        QVERIFY(s.foto(avena).isEmpty() && s.conFoto().isEmpty());
        const qint64 antes = s.secuencia();
        QVERIFY(s.fijarFoto(avena, {}).ok);                          // quitar la que no hay no es un cambio
        QCOMPARE(s.secuencia(), antes);
        QVERIFY(s.fijarFoto(avena, una).ok);
        QCOMPARE(s.foto(avena), una);
        QVERIFY(s.foto(sal).isEmpty());
        const qint64 version = s.conFoto().value(avena);
        QVERIFY(version > 0);
        QVERIFY(s.fijarFoto(avena, otra).ok);
        QCOMPARE(s.foto(avena), otra);
        QVERIFY(s.conFoto().value(avena) != version);
        // Lo que no es una foto, o pesa demasiado, no entra y queda la que había
        QVERIFY(!s.fijarFoto(avena, "hola").ok);
        QVERIFY(!s.fijarFoto(avena, una + QByteArray(Stock::MAX_FOTO, 'x')).ok);
        QVERIFY(!s.fijarFoto(9999, una).ok);
        QCOMPARE(s.foto(avena), otra);
        // Al eliminar el producto no se ve; «Deshacer» lo trae con su foto
        const Producto p = *s.obtener(avena);
        QVERIFY(s.eliminar(avena).ok);
        QVERIFY(s.conFoto().isEmpty() && !s.fijarFoto(avena, una).ok);
        QVERIFY(s.restaurar(p).ok);
        QCOMPARE(s.foto(avena), otra);
        // La copia de seguridad las lleva
        QVERIFY(s.backup(dir.filePath("copia.db")).ok);
        QCOMPARE(Stock(dir.filePath("copia.db")).foto(avena), otra);
        QVERIFY(s.fijarFoto(avena, {}).ok);
        QVERIFY(s.foto(avena).isEmpty() && s.conFoto().isEmpty());
        QVERIFY(s.fijarFoto(avena, una).ok);
        QCOMPARE(s.foto(avena), una);
    }

    // 2.19.0: cuánto sobraría, cuánta plata hay en juego y a cuánto ofrecerlo
    void rescatarLoQueVence()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("vence.db");
        const QDate hoy(2026, 12, 27);
        Stock s(ruta);
        const auto sql = [&ruta](const QString& sentencia) {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fechas");
                db.setDatabaseName(ruta);
                QVERIFY(db.open());
                QSqlQuery q(db);
                QVERIFY2(q.exec(sentencia), qPrintable(q.lastError().text()));
                db.close();
            }
            QSqlDatabase::removeDatabase("fechas");
        };
        const auto crear = [&](const char* nombre, int cantidad, int faltan, QList<Precio> precios, const QString& ganancia = QString()) {
            Producto p = producto(QString::fromUtf8(nombre), cantidad, precios);
            p.vencimiento = hoy.addDays(faltan).toString(Qt::ISODate);
            if (!ganancia.isEmpty()) p.extra.insert(UUID_COLUMNA_GANANCIA, ganancia);
            return s.crear(p).id;
        };
        const auto lista = [&](int dias) {
            QStringList l;
            for (const ProductoPorVencer& p : s.porVencer(dias, hoy))
                l << QStringLiteral("%1: %2 de %3, %4%5, %6").arg(p.nombre).arg(p.sobran).arg(p.quedan).arg(p.costo).arg(p.costoEstimado ? "~" : "", textoOferta(p));
            return l;
        };
        const qint64 avena = crear("Avena", 20, 10, {{"500 g", 2000}, {"1 kg", 3800}});       // vende 14 en 56 días: 2 en 10
        crear("Yogur", 3, 5, {{"", 1300}}, "30");
        crear("Queso", 1, -2, {{"", 5000}}, "30");
        crear("Miel", 4, 31, {{"", 4000}}, "30");
        crear("Sin precio", 2, 3, {{"", 0}});
        crear("Agotado", 0, 3, {{"", 1000}}, "30");
        crear("Borrado", 2, 3, {{"", 1000}}, "30");
        QVERIFY(s.eliminar(s.listar("Borrado").first().id).ok);
        const auto r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 14, "500 g", 2000}});
        QVERIFY2(r.ok, qPrintable(r.error));
        sql(QStringLiteral("UPDATE operaciones SET fecha = '%1T10:00:00'").arg(hoy.addDays(-20).toString(Qt::ISODate)));
        sql(QStringLiteral("UPDATE ajustes_stock SET fecha = '%1T09:00:00'").arg(hoy.addDays(-90).toString(Qt::ISODate)));

        QCOMPARE(lista(30), (QStringList{"Queso: 1 de 1, 3846.15, Ya venció", "Sin precio: 2 de 2, 0, No tiene precio",
                                         "Yogur: 3 de 3, 1000, $ 1.000 (23 % menos)", "Avena: 4 de 6, 0, Falta saber el costo"}));
        QCOMPARE(s.porVencer(31, hoy).size(), 5);
        QCOMPARE(s.porVencer(9, hoy).size(), 3);
        // Con la ganancia habitual aparece la oferta, solo donde no había otro dato
        QCOMPARE(s.gananciaHabitual(), 0.0);
        QVERIFY(s.fijarGananciaHabitual(25).ok);
        QCOMPARE(s.gananciaHabitual(), 25.0);
        QCOMPARE(lista(30).last(), QString("Avena: 4 de 6, 1600~, $ 1.800 (10 % menos)"));
        QCOMPARE(s.porVencer(30, hoy).last().enJuego(), 8000.0);
        QVERIFY(lista(30).contains("Yogur: 3 de 3, 1000, $ 1.000 (23 % menos)"));
        // Una compra con el costo vale más que lo habitual
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 1000}}).ok);
        QVERIFY2(lista(30).last().contains(", 1000, "), qPrintable(lista(30).last()));
        // Si aumentó, cuenta la última y no el promedio (1250); si después bajó, el promedio (1200), que es más caro
        sql("UPDATE operaciones SET fecha = '2026-12-20T10:00:00' WHERE tipo = 'compra'");
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 1500}}).ok);
        QVERIFY2(lista(30).last().contains(", 1500, "), qPrintable(lista(30).last()));
        sql("UPDATE operaciones SET fecha = '2026-12-21T10:00:00' WHERE tipo = 'compra' AND fecha > '2026-12-20T10:00:00'");
        QVERIFY(s.registrarOperacion(TipoOperacion::Compra, {{avena, 1, QString(), 1100}}).ok);
        QVERIFY2(lista(30).last().contains(", 1200, "), qPrintable(lista(30).last()));
        QVERIFY(s.fijarGananciaHabitual(0).ok);
        QCOMPARE(s.gananciaHabitual(), 0.0);
        // Sin la columna de vencimiento no hay nada para mirar
        QVERIFY(s.eliminarColumna(s.columnaPorClave(CLAVE_VENCIMIENTO)->id).ok);
        QVERIFY(s.porVencer(90, hoy).isEmpty());
    }

    // 2.17.0: cuánto efectivo tendría que haber. Las horas se corren a mano.
    void cambiarPreciosEnTandaYDeshacer()
    {
        Stock s(":memory:");
        const auto crear = [&s](const QString& nombre, const QString& proveedor, const QString& categoria, QList<Precio> precios) {
            Producto p = producto(nombre, 5, precios, QString(), categoria);
            p.proveedor = proveedor;
            return s.crear(p).id;
        };
        const qint64 avena = crear("Avena", "Sol", "Cereales", {{"500 g", 3200}, {"250 g", 1800}});
        const qint64 nuez = crear("Nuez", "SOL ", "Frutos  secos", {{"", 9000}});
        const qint64 arroz = crear("arroz", "Sol/Luna", "cereales", {{"", 2500}});
        const qint64 sal = crear("Sal", "Luna", "", {{"", 0}});              // sin precio cargado: no aparece
        const qint64 pan = crear("Pan", "", "Cereales", {{"", 1000}});

        QCOMPARE(s.ultimoCambioPrecios().precios, 0);
        QVERIFY(!s.deshacerCambioPrecios().ok);
        QList<CambioPrecio> todos = s.preciosActuales();
        QCOMPARE(todos.size(), 5);                                           // por nombre, sin mirar mayúsculas
        QCOMPARE(todos[0].producto, QString("arroz"));
        QCOMPARE(todos[0].proveedor, QString("SOL"));                        // el primero de los dos, escrito como los demás
        QCOMPARE(todos[0].otroProveedor, QString("Luna"));
        QCOMPARE(todos[0].categoria, QString("Cereales"));
        QCOMPARE(todos[1].producto + todos[1].presentacion, QString("Avena500 g"));
        QCOMPARE(todos[2].presentacion, QString("250 g"));
        QCOMPARE(todos[2].orden, 1);
        QCOMPARE(todos[3].categoria, QString("Frutos secos"));
        QCOMPARE(todos[4].proveedor, QString());
        QCOMPARE(todos[1].antes, 3200.0);
        QCOMPARE(todos[1].despues, 3200.0);
        QVERIFY(!s.cambiarPrecios(todos, "nada").ok);                        // ninguno cambia

        // Los de Sol, 10 % más
        const auto subir = [](QList<CambioPrecio> lista, double porcentaje) {
            QList<CambioPrecio> r;
            for (CambioPrecio c : lista) if (c.proveedor == "SOL") { c.despues = precioNuevo(c.antes, porcentaje, 100); r << c; }
            return r;
        };
        const qint64 antes = s.secuencia();
        QVERIFY(s.cambiarPrecios(subir(todos, 10), "10 % más · SOL").ok);
        QCOMPARE(s.secuencia() - antes, 3);                                  // un cambio por producto, no por precio
        QCOMPARE(s.obtener(avena)->precios[0].precio, 3500.0);
        QCOMPARE(s.obtener(avena)->precios[0].presentacion, QString("500 g"));
        QCOMPARE(s.obtener(avena)->precios[1].precio, 2000.0);
        QCOMPARE(s.obtener(nuez)->precios[0].precio, 9900.0);
        QCOMPARE(s.obtener(arroz)->precios[0].precio, 2800.0);
        QCOMPARE(s.obtener(pan)->precios[0].precio, 1000.0);
        QCOMPARE(s.obtener(sal)->precios[0].precio, 0.0);
        QCOMPARE(s.obtener(avena)->cantidad, 5);
        QCOMPARE(s.ultimoCambioPrecios().precios, 4);
        QCOMPARE(s.ultimoCambioPrecios().detalle, QString("10 % más · SOL"));
        QVERIFY(QDateTime::fromString(s.ultimoCambioPrecios().fecha, Qt::ISODate).isValid());

        // Con la lista vieja no cambia nada, ni siquiera los que todavía coinciden
        QList<CambioPrecio> viejos = todos;
        for (CambioPrecio& c : viejos) c.despues = c.antes + 100;
        std::swap(viejos[0], viejos[4]);                                     // el pan, que no cambió, va primero
        const Resultado r = s.cambiarPrecios(viejos, "viejo");
        QVERIFY(!r.ok && r.error.contains("No se cambió ninguno"));
        QCOMPARE(s.obtener(pan)->precios[0].precio, 1000.0);
        QCOMPARE(s.ultimoCambioPrecios().detalle, QString("10 % más · SOL"));
        CambioPrecio aCero = s.preciosActuales().last();
        aCero.despues = 0.001;
        QVERIFY(!s.cambiarPrecios({aCero}, "cero").ok);

        // Deshacer: el que se cambió a mano y el que se eliminó quedan como están; lo demás del producto, también
        Producto p = *s.obtener(avena);
        p.precios[1].precio = 2100;
        p.notas = "nota nueva";
        QVERIFY(s.actualizar(p).ok && s.eliminar(arroz).ok);
        const PreciosDeshechos d = s.deshacerCambioPrecios();
        QVERIFY2(d.ok, qPrintable(d.error));
        QCOMPARE(d.vueltos, 2);
        QCOMPARE(d.distintos, 2);
        QCOMPARE(s.obtener(avena)->precios[0].precio, 3200.0);
        QCOMPARE(s.obtener(avena)->precios[1].precio, 2100.0);
        QCOMPARE(s.obtener(avena)->notas, QString("nota nueva"));
        QCOMPARE(s.obtener(nuez)->precios[0].precio, 9000.0);
        QCOMPARE(s.ultimoCambioPrecios().precios, 0);
        QVERIFY(!s.deshacerCambioPrecios().ok);                              // una sola vez

        // Dos precios con la misma presentación: cada uno vuelve al suyo
        const qint64 doble = crear("Doble", "Zeta", "", {{"", 200}, {"", 100}});
        QList<CambioPrecio> dos;
        for (CambioPrecio c : s.preciosActuales()) if (c.productoId == doble) { c.despues = c.antes + 100; dos << c; }
        QVERIFY(dos.size() == 2 && s.cambiarPrecios(dos, "dos").ok);
        QCOMPARE(s.deshacerCambioPrecios().vueltos, 2);
        QCOMPARE(s.obtener(doble)->precios[0].precio, 200.0);
        QCOMPARE(s.obtener(doble)->precios[1].precio, 100.0);

        // Con la columna escondida no hay por qué filtrar
        for (Columna c : s.columnas()) if (c.clave == QLatin1String(CLAVE_PROVEEDOR)) QVERIFY(s.eliminarColumna(c.id).ok);
        for (const CambioPrecio& c : s.preciosActuales()) QVERIFY(c.proveedor.isEmpty());
    }

    void cierreDeCaja()
    {
        QTemporaryDir dir;
        const QString ruta = dir.filePath("caja.db");
        Stock s(ruta);
        const auto sql = [&ruta](const QString& sentencia) {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "horas");
                db.setDatabaseName(ruta);
                QVERIFY(db.open());
                QSqlQuery q(db);
                QVERIFY2(q.exec(sentencia), qPrintable(q.lastError().text()));
                db.close();
            }
            QSqlDatabase::removeDatabase("horas");
        };
        const auto poner = [&](qint64 id, const char* campo, const char* cuando) {
            sql(QStringLiteral("UPDATE operaciones SET %1 = '%2' WHERE id = %3").arg(QLatin1String(campo), QLatin1String(cuando)).arg(id));
        };
        const qint64 avena = s.crear(producto("Avena", 1000, {})).id;
        const auto vender = [&](double precio, const char* medio, const char* cuando, bool pendiente = false) {
            DatosVenta d;
            d.medioPago = QString::fromUtf8(medio);
            d.pendiente = pendiente;
            d.cliente = pendiente ? "Juana" : "";
            const auto r = s.registrarOperacion(TipoOperacion::Venta, {{avena, 1, QString(), precio}}, d);
            poner(r.id, "fecha", cuando);
            return r.id;
        };
        const QString ayer = "2026-12-25T20:00:00", hoy = "2026-12-26T20:40:00";
        const qint64 vieja = vender(700, "Efectivo", "2026-12-25T19:00:00");         // de antes del cierre de ayer
        vender(50, "Efectivo", "2026-12-25T20:00:00");                                // justo al cerrar: es de ayer
        vender(1000, "Efectivo", "2026-12-26T09:00:00");
        vender(200.10, " efectivo ", "2026-12-26T20:40:00");                          // justo ahora: es de hoy
        vender(5000, "Transferencia", "2026-12-26T09:30:00");
        vender(80, "", "2026-12-26T10:00:00");
        vender(9000, "Efectivo", "2026-12-26T20:40:01");                              // después
        const qint64 arrepentido = vender(3000, "Efectivo", "2026-12-26T11:00:00");
        QVERIFY(s.anularOperacion(arrepentido).ok);
        poner(arrepentido, "anulada", "2026-12-26T11:05:00");                         // entró y salió: nada
        // Pendientes: entran el día que se cobran, con su recargo; lo que falta cobrar, no
        const qint64 fiada = vender(300, "", "2026-12-20T10:00:00", true);
        vender(400, "", "2026-12-26T12:00:00", true);
        QVERIFY(s.cobrar({{fiada, {}}}, "Efectivo", 10, true).ok);
        for (const Operacion& o : s.operaciones()) if (!o.cobrada.isEmpty()) poner(o.id, "cobrada", "2026-12-26T13:00:00");
        poner(fiada, "anulada", "2026-12-26T13:00:00");                               // la reemplazó la que tiene el recargo

        MovimientoCaja m = s.movimientoCaja(ayer, hoy);
        QCOMPARE(m.ventas, 3);
        QCOMPARE(m.cobrado, 1530.10);
        QCOMPARE(m.devoluciones, 0);
        QCOMPARE(m.ventasSinMedio, 1);
        QCOMPARE(m.sinMedio, 80.0);
        QCOMPARE(s.movimientoCaja("2026-12-25T00:00:00", ayer).efectivo(), 750.0);
        // Hoy devuelven algo de ayer: esa plata sale hoy, y lo de ayer no cambia
        QVERIFY(s.anularOperacion(vieja).ok);
        poner(vieja, "anulada", "2026-12-26T15:00:00");
        m = s.movimientoCaja(ayer, hoy);
        QCOMPARE(m.devoluciones, 1);
        QCOMPARE(m.devuelto, 700.0);
        QCOMPARE(m.efectivo(), 830.10);
        QCOMPARE(s.movimientoCaja("2026-12-25T00:00:00", ayer).efectivo(), 750.0);

        // Cerrar
        QVERIFY(s.cierresDeCaja().isEmpty());
        CierreCaja c;
        c.desde = ayer;
        c.fecha = hoy;
        c.inicial = 2000;
        c.salidas = 330.10;
        c.contado = 2300;
        c.queda = 2500;
        QVERIFY(!s.cerrarCaja(c).ok);                                                 // no puede quedar más de lo que hay
        c.queda = -1;
        QVERIFY(!s.cerrarCaja(c).ok);
        c.queda = 2000;
        c.nota = "  le pagué al  proveedor ";
        c.efectivo = 99999;                                                           // lo calcula la base, no la pantalla
        const Resultado r = s.cerrarCaja(c);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(s.cierresDeCaja().size(), 1);
        CierreCaja g = s.cierresDeCaja().first();
        QCOMPARE(g.efectivo, 830.10);
        QCOMPARE(g.esperado(), 2500.0);
        QCOMPARE(g.diferencia(), -200.0);
        QCOMPARE(g.nota, QString("le pagué al proveedor"));
        QCOMPARE(g.efectivoAhora, g.efectivo);
        // Aparece una venta de antes del cierre (la que tenía el celular sin sincronizar): lo anotado queda, y se avisa
        vender(200, "Efectivo", "2026-12-26T18:00:00");
        g = s.cierresDeCaja().first();
        QCOMPARE(g.efectivo, 830.10);
        QCOMPARE(g.efectivoAhora, 1030.10);

        // El siguiente, sin fecha: es ahora. Quedan ordenados y se puede borrar uno
        c = CierreCaja{};
        c.desde = hoy;
        c.inicial = g.queda;
        c.contado = 11000;
        QVERIFY(s.cerrarCaja(c).ok);
        QCOMPARE(s.cierresDeCaja().size(), 2);
        QCOMPARE(s.cierresDeCaja(1).size(), 1);
        g = s.cierresDeCaja().first();
        QVERIFY(g.fecha > hoy);
        QCOMPARE(g.efectivo, 9000.0);
        QCOMPARE(g.diferencia(), 0.0);
        QVERIFY(s.borrarCierre(g.id).ok);
        QVERIFY(!s.borrarCierre(g.id).ok);
        QCOMPARE(s.cierresDeCaja().size(), 1);
        QCOMPARE(s.cierresDeCaja().first().fecha, hoy);
    }
};

QTEST_MAIN(TstDb)
#include "tst_db.moc"
