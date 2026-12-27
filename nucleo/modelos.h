#pragma once
#include <QDate>
#include <QPair>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <cmath>
#include <optional>

struct Precio {
    QString presentacion;      // "500 g", "250 g"... (puede quedar vacío)
    double precio = 0;
};

// ---------------------------------------------------------------------- columnas

// Qué clase de dato guarda una columna. Las propias pueden ser Texto, Numero o Fecha;
// Entero y Precios son de las que trae el programa (cantidad, stock mínimo y precios).
enum class TipoColumna { Texto, Numero, Fecha, Entero, Precios };

inline QString textoTipoColumna(TipoColumna t)      // así se guarda en la base y viaja al sincronizar
{
    switch (t) {
    case TipoColumna::Numero: return QStringLiteral("numero");
    case TipoColumna::Fecha: return QStringLiteral("fecha");
    case TipoColumna::Entero: return QStringLiteral("entero");
    case TipoColumna::Precios: return QStringLiteral("precios");
    case TipoColumna::Texto: break;
    }
    return QStringLiteral("texto");
}

inline TipoColumna tipoColumnaDeTexto(const QString& s)
{
    if (s == QLatin1String("numero")) return TipoColumna::Numero;
    if (s == QLatin1String("fecha")) return TipoColumna::Fecha;
    if (s == QLatin1String("entero")) return TipoColumna::Entero;
    if (s == QLatin1String("precios")) return TipoColumna::Precios;
    return TipoColumna::Texto;
}

inline QString nombreTipoColumna(TipoColumna t)     // para mostrar
{
    switch (t) {
    case TipoColumna::Numero: return QStringLiteral("Número");
    case TipoColumna::Fecha: return QStringLiteral("Fecha");
    case TipoColumna::Entero: return QStringLiteral("Número entero");
    case TipoColumna::Precios: return QStringLiteral("Precios");
    case TipoColumna::Texto: break;
    }
    return QStringLiteral("Texto");
}

// Claves de las columnas que trae el programa
inline constexpr char CLAVE_CODIGO[] = "codigo";
inline constexpr char CLAVE_NOMBRE[] = "nombre";
inline constexpr char CLAVE_PRECIOS[] = "precios";
inline constexpr char CLAVE_CATEGORIA[] = "categoria";
inline constexpr char CLAVE_PROVEEDOR[] = "proveedor";
inline constexpr char CLAVE_CANTIDAD[] = "cantidad";
inline constexpr char CLAVE_MEDIDA[] = "medida_bolsa";
inline constexpr char CLAVE_VENCIMIENTO[] = "vencimiento";
inline constexpr char CLAVE_STOCK_MIN[] = "stock_minimo";
inline constexpr char CLAVE_NOTAS[] = "notas";

// «Ganancia %» (2.4.0): es una columna propia (Número), así las versiones anteriores la muestran, la editan y
// la sincronizan como cualquier otra. Se la reconoce por este uuid fijo, el mismo en todos los dispositivos.
// Es el porcentaje que se le suma al costo: con 30, lo que cuesta $100 se vende a $130.
inline constexpr char UUID_COLUMNA_GANANCIA[] = "col-ganancia";

struct Columna {
    qint64 id = 0;
    QString uuid;              // el mismo en todos los dispositivos
    QString clave;             // las que trae el programa: "nombre", "codigo"...; vacío = columna propia
    QString nombre;            // el título que se ve
    TipoColumna tipo = TipoColumna::Texto;
    int orden = 0;
    bool visible = true;       // se ve en la tabla (PC) y en cada tarjeta (celular)

    bool propia() const { return clave.isEmpty(); }
    // Sin estas tres el programa no puede vender, comprar ni buscar: no se pueden eliminar
    bool esencial() const
    {
        return clave == QLatin1String(CLAVE_NOMBRE) || clave == QLatin1String(CLAVE_CANTIDAD) || clave == QLatin1String(CLAVE_PRECIOS);
    }
};

// ---------------------------------------------------------------------- productos

struct Producto {
    qint64 id = 0;
    QString uuid;              // lo completa la base: identifica al producto en todos los dispositivos
    QString codigo;            // vacío = sin código
    QString nombre;
    QString categoria;
    int cantidad = 0;
    int stockMinimo = 0;
    QString proveedor;
    QString vencimiento;       // "YYYY-MM-DD" o vacío
    QString medidaBolsa;       // dimensiones de la bolsa, ej.: "10x20/12x25"
    QString notas;
    QList<Precio> precios;
    // Lo que se cargó en las columnas propias: uuid de la columna -> valor tal como se guarda
    // (números con punto decimal, fechas "YYYY-MM-DD")
    QHash<QString, QString> extra;
};

// Lo que sale de leer la planilla de Excel (ver importarexcel.h)
struct ProductoImportado {
    QString nombre, categoria, proveedor;
    QString vencimiento;       // "YYYY-MM-DD" o vacío
    QString medidaBolsa, notas;
    QList<Precio> precios;
    int fila = 0;              // fila de la planilla, para los avisos
};

enum class TipoOperacion { Venta, Compra };

struct LineaOperacion {
    qint64 productoId = 0;
    int cantidad = 0;
    QString presentacion;      // qué presentación se vendió ("500 g")
    double precioUnitario = 0; // venta: precio de cada uno. Compra: cuánto costó cada uno (0 = no se cargó)
};

struct ItemOperacion {
    qint64 productoId = 0;
    QString nombre, presentacion;
    int cantidad = 0;
    double precioUnitario = 0;
    QString productoUuid;
};

// Lo opcional de una venta (2.10.0): medio de pago, cliente y descuento; desde la 2.11.0 también un recargo, y
// los dos en pesos o en porcentaje. Viajan al sincronizar como campos de más de cada venta, que las versiones
// anteriores ignoran (ver Stock::jsonOperacion). Se guardan siempre en pesos.
struct DatosVenta {
    QString medioPago;         // "Efectivo", "Transferencia"... (vacío = no se cargó)
    QString cliente;
    double descuento = 0;      // se resta del total
    bool descuentoEnPorcentaje = false;   // false: en pesos; true: % del subtotal
    double recargo = 0;        // se suma al total
    bool recargoEnPorcentaje = false;
    bool pendiente = false;    // 2.14.0: se lleva los productos y paga después (hace falta el cliente)
};

// Un descuento o recargo en pesos (redondeado a centavos). En porcentaje se calcula sobre el subtotal: si hay
// descuento y recargo los dos van sobre el mismo subtotal, no uno encima del otro.
inline double montoEnPesos(double valor, bool enPorcentaje, double subtotal)
{
    return std::round((enPorcentaje ? subtotal * valor / 100.0 : valor) * 100.0) / 100.0;
}

// Los que se ofrecen en la venta (se puede escribir otro)
inline QStringList mediosDePago()
{
    return {QStringLiteral("Efectivo"), QStringLiteral("Transferencia"), QStringLiteral("Débito"), QStringLiteral("Crédito"),
            QStringLiteral("Mercado Pago")};
}

struct Operacion {
    qint64 id = 0;
    QString uuid;
    TipoOperacion tipo = TipoOperacion::Venta;
    QString fecha;
    double total = 0;          // ya con el descuento y el recargo
    QString anulada;           // cuándo se anuló ("" = vigente). Anulada: el stock se devolvió y los reportes no la cuentan
    QString medioPago, cliente;
    double descuento = 0, recargo = 0;   // en pesos
    // 2.14.0: venta que se cobra después. «pendiente» no cambia más; al cobrarla se anota cuándo en «cobrada».
    // Hasta entonces bajó el stock pero no suma en los reportes, y después suma el día del cobro.
    bool pendiente = false;
    QString cobrada;
    // 2.15.0: anulada porque al cobrarla se reemplazó por otras (ver Stock::cobrar): «dividida» si quedó una parte
    // sin cobrar; si no, se cobró entera pero con recargo
    bool reemplazada = false, dividida = false;
    QList<ItemOperacion> items;

    bool estaAnulada() const { return !anulada.isEmpty(); }
    bool faltaCobrar() const { return pendiente && cobrada.isEmpty() && !estaAnulada(); }
};

// Qué se cobra de una venta pendiente (2.15.0): los renglones elegidos (posición en Operacion::items; vacío = todos)
struct CobroVenta {
    qint64 id = 0;
    QList<int> renglones;
};

// Lo que corresponde a unos renglones de una venta: el descuento y el recargo que tenía se reparten en proporción
struct ParteVenta {
    double total = 0, descuento = 0, recargo = 0;
};

inline ParteVenta parteDeVenta(const Operacion& o, const QList<int>& renglones)
{
    if (renglones.isEmpty() || renglones.size() >= o.items.size()) return {o.total, o.descuento, o.recargo};
    double subtotal = 0, elegido = 0;
    for (int i = 0; i < o.items.size(); ++i) {
        const double importe = o.items.at(i).cantidad * o.items.at(i).precioUnitario;
        subtotal += importe;
        if (renglones.contains(i)) elegido += importe;
    }
    ParteVenta p;
    if (subtotal > 0) {
        p.descuento = std::round(o.descuento * elegido / subtotal * 100.0) / 100.0;
        p.recargo = std::round(o.recargo * elegido / subtotal * 100.0) / 100.0;
    }
    p.total = std::round((elegido - p.descuento + p.recargo) * 100.0) / 100.0;
    return p;
}

// Qué ventas y compras mostrar en el historial (ver Stock::operaciones)
struct FiltroOperaciones {
    std::optional<TipoOperacion> tipo;   // sin valor = ventas y compras
    QDate desde, hasta;                  // inválidas = sin límite
    bool conAnuladas = true;
    int limite = 500;
    bool soloSinCobrar = false;          // las ventas pendientes de cobro
};

// Lo más vendido de un período
struct ProductoVendido {
    QString nombre;
    int cantidad = 0;
    double importe = 0;
};

// Reporte de un período (ver Stock::reporte)
struct Reporte {
    QDate desde, hasta;
    double ventas = 0;               // importe vendido
    double compras = 0;              // importe comprado (solo lo que tiene costo cargado)
    int cantidadVentas = 0;          // cuántas ventas (operaciones)
    int unidadesVendidas = 0;
    // Ganancia estimada: lo vendido menos lo que costó. El costo sale de la «Ganancia %» del producto o, si no tiene, del promedio de las compras de cada
    // producto. Lo vendido de productos sin costo cargado no entra (se avisa con unidadesSinCosto).
    double ventasConCosto = 0;
    double costoDeLoVendido = 0;
    double ganancia = 0;
    int unidadesSinCosto = 0;
    QList<QPair<QDate, double>> ventasPorDia;     // solo los días con ventas, en orden
    QList<QPair<QString, double>> ventasPorMes;   // "2026-11", en orden
    QList<ProductoVendido> masVendidos;           // los 10 con más unidades
};

// Lo cobrado en efectivo en un período (2.17.0, ver Stock::movimientoCaja)
struct MovimientoCaja {
    int ventas = 0;                  // cobradas en efectivo, en el momento en que se cobraron
    double cobrado = 0;
    int devoluciones = 0;            // de antes del período, anuladas en él: esa plata salió de la caja
    double devuelto = 0;
    int ventasSinMedio = 0;          // sin medio de pago: no se sabe si entraron en la caja, no se cuentan
    double sinMedio = 0;
    double efectivo() const { return std::round((cobrado - devuelto) * 100.0) / 100.0 + 0.0; }
};

// Un cierre de caja: lo que tendría que haber, lo que había y con cuánto se sigue. No cambia más; se puede borrar.
struct CierreCaja {
    qint64 id = 0;
    QString uuid;
    QString desde, fecha;            // cuenta lo cobrado después de «desde» y hasta «fecha» (cuándo se cerró)
    double inicial = 0;              // lo que había al empezar (el cambio)
    double efectivo = 0;             // lo cobrado menos lo devuelto, al cerrar
    double salidas = 0;              // lo que se sacó: pagos a proveedores, retiros
    double contado = 0;
    double queda = 0;                // lo que se deja: es el «inicial» del próximo
    QString nota;
    double efectivoAhora = 0;        // la misma cuenta hecha ahora: cambia si después llegaron ventas del otro equipo
    double esperado() const { return std::round((inicial + efectivo - salidas) * 100.0) / 100.0 + 0.0; }
    double diferencia() const { return std::round((contado - esperado()) * 100.0) / 100.0 + 0.0; }   // + sobra, − falta
};

// Un precio de un producto, para cambiar varios a la vez (2.18.0, ver Stock::preciosActuales)
struct CambioPrecio {
    qint64 productoId = 0;
    int orden = 0;                   // cuál de los precios del producto
    QString producto, presentacion;
    QString proveedor, otroProveedor;    // como en ProductoAPedir: «SOL/LUNA» va con SOL, y el otro es LUNA
    QString categoria;
    double antes = 0, despues = 0;
};

// El último cambio de precios hecho en este equipo, que se puede deshacer
struct CambioAnterior {
    QString fecha, detalle;          // vacía = no hay ninguno; "10 % más · Sol"
    int precios = 0;
};

struct PreciosDeshechos {
    bool ok = false;
    QString error;
    int vueltos = 0;
    int distintos = 0;               // se cambiaron o se borraron después: quedan como están
};

// Un producto que conviene pedir (2.16.0, ver Stock::queComprar)
struct ProductoAPedir {
    qint64 productoId = 0;
    QString nombre;
    QString proveedor;               // vacío = no tiene (o se quitó la columna)
    QString otroProveedor;           // «SOL/LUNA» va con SOL y acá queda LUNA
    int vendidas = 0;                // en los últimos DIAS_VENTAS_PEDIDO días
    int dias = 0;                    // en cuántos días se vendieron: solo cuentan los que tuvo stock
    int quedan = 0;
    int minimo = 0;                  // stock mínimo (0 = sin mínimo)
    int pedir = 0;
};

// Un producto vencido o por vencer, con la oferta que conviene hacer (2.19.0, ver Stock::porVencer)
struct ProductoPorVencer {
    qint64 productoId = 0;
    QString nombre, presentacion;    // la presentación del primer precio, que es el que se usa en la cuenta
    QString vence;                   // "YYYY-MM-DD"
    int dias = 0;                    // cuántos faltan (negativo = ya venció)
    int quedan = 0;
    int sobran = 0;                  // los que no se llegarían a vender antes de esa fecha, al ritmo de ahora
    double precio = 0;               // 0 = no tiene
    double costo = 0;                // 0 = no se sabe
    bool costoEstimado = false;      // salió de la ganancia habitual, no de este producto
    double oferta = 0;               // el precio sugerido, nunca menor que el costo (0 = ninguno: ver textoOferta)

    double enJuego() const { return std::round(sobran * precio * 100.0) / 100.0; }
};

// Avisos: poco stock, vencido o por vencer (ver Stock::alertas)
struct Alerta {
    enum class Tipo { StockBajo, Vencido, PorVencer };
    Tipo tipo = Tipo::StockBajo;
    qint64 productoId = 0;
    QString nombre;
    QString detalle;                 // "quedan 2 (mínimo 5)", "venció el 01/11/2026", "vence en 12 días"
};
