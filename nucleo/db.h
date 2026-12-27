#pragma once
#include "base.h"          // Par, ResultadoAplicar y BaseSinc (comun/sinc)
#include "modelos.h"
#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QPair>
#include <QSqlDatabase>
#include <QStringList>
#include <optional>

struct Resultado {
    bool ok = true;
    QString error;
    qint64 id = 0;
};

struct ResultadoOperacion {
    bool ok = false;
    QString error;
    qint64 id = 0;
    double total = 0;          // suma de las ventas (en compras queda en 0)
};

/**
 * Capa de datos (SQLite). La usan la versión de escritorio y la del celular.
 *
 * Esquema 4 (la 2.2.0). Para poder sincronizar, cada producto, columna, venta/compra y ajuste de stock tiene:
 *   uuid        el mismo en todos los dispositivos
 *   modificado  cuándo se cambió por última vez (milisegundos) y autor = qué dispositivo
 *   cambio      número de cambio local (1, 2, 3...): «mandame lo que cambió después del 120»
 *   borrado     (productos y columnas) no se borra de verdad: se marca, así el otro dispositivo se entera
 * Si el mismo producto o columna se cambió en los dos lados, gana el cambio más nuevo.
 *
 * La CANTIDAD de cada producto no se sincroniza como un dato más (si se vende en el celular y se compra en la PC
 * antes de sincronizar, «gana el último» perdería una de las dos): se calcula sumando todos los movimientos de
 * stock (ajustes manuales + compras - ventas), que sí viajan completos y nunca se pisan.
 */
class Stock : public BaseSinc
{
public:
    static QString rutaPorDefecto();                 // Linux: ~/.local/share/gestor-stock/stock.db
    static constexpr int VERSION_ESQUEMA = 4;

    explicit Stock(const QString& ruta);             // ":memory:" para pruebas
    ~Stock() override;
    Stock(const Stock&) = delete;
    Stock& operator=(const Stock&) = delete;

    QString ruta() const { return ruta_; }
    bool abierta() const { return abierta_; }
    QString errorApertura() const { return errorApertura_; }

    // ---- columnas (la estructura de la tabla)
    QList<Columna> columnas() const;                         // las que están puestas, en orden (visibles u ocultas)
    QList<Columna> columnasQuitadas() const;                 // las que trae el programa y se quitaron (se pueden volver a poner)
    std::optional<Columna> columna(qint64 id) const;
    std::optional<Columna> columnaPorClave(const QString& clave) const;
    bool columnaActiva(const char* clave) const;             // ¿una de las que trae el programa sigue puesta?
    Resultado agregarColumna(const QString& nombre, TipoColumna tipo);        // propia: Texto, Numero o Fecha
    Resultado renombrarColumna(qint64 id, const QString& nombre);
    Resultado cambiarTipoColumna(qint64 id, TipoColumna tipo);                // solo las propias
    Resultado mostrarColumna(qint64 id, bool visible);
    Resultado moverColumna(qint64 id, int posicion);                          // posición 0, 1, 2... entre las puestas
    Resultado ordenarColumnas(const QList<qint64>& ids);                      // el orden completo (las que falten van al final)
    Resultado eliminarColumna(qint64 id);                    // propia: borra también lo cargado; las demás: se quitan
    Resultado restaurarColumna(qint64 id);                   // vuelve a poner una que trae el programa

    // ---- productos (las filas)
    QList<Producto> listar(const QString& filtro = QString()) const;   // el filtro busca también por precio
    std::optional<Producto> obtener(qint64 id) const;
    std::optional<Producto> obtenerPorUuid(const QString& uuid) const;
    QStringList categorias() const;
    QStringList proveedores() const;

    Resultado crear(const Producto& p);              // p.cantidad es el stock inicial; error si el código ya existe
    Resultado actualizar(const Producto& p);         // todo menos la cantidad (para eso: fijarCantidad)
    Resultado eliminar(qint64 id);
    Resultado restaurar(const Producto& p);         // deshace eliminar con los datos que tenía (también llega al otro dispositivo)
    std::optional<Producto> obtenerPorCodigo(const QString& codigo) const;   // el código exacto (lector de códigos de barras)
    Resultado fijarCantidad(qint64 id, int cantidad);  // corrección manual: queda anotada como un movimiento de stock
    Resultado ajustar(qint64 id, int delta);         // lo mismo, sumando o restando

    // ---- la foto de cada producto (2.20.0): un JPG ya achicado, uno por producto
    static constexpr int MAX_FOTO = 400 * 1024;
    static bool fotoValida(const QByteArray& jpg);
    QByteArray foto(qint64 id) const;                // vacía si no tiene (o todavía no llegó del otro equipo)
    Resultado fijarFoto(qint64 id, const QByteArray& jpg);     // vacía = quitarla
    QHash<qint64, qint64> conFoto() const;           // los productos que tienen -> un número que cambia cuando cambia la foto

    // ---- ventas y compras: todo o nada
    // datos: medio de pago, cliente, descuento y recargo (solo en las ventas; en las compras se ignoran)
    ResultadoOperacion registrarOperacion(TipoOperacion tipo, const QList<LineaOperacion>& lineas, const DatosVenta& datos = {});
    QList<Operacion> operaciones(int limite = 100) const;                    // las últimas, de la más nueva a la más vieja
    QList<Operacion> operaciones(const FiltroOperaciones& filtro) const;     // historial: por tipo y fechas
    // Anular (también sirve para una devolución): devuelve el stock con movimientos inversos y la deja marcada como
    // anulada; no se borra. Los reportes ya no la cuentan. Todo o nada.
    Resultado anularOperacion(qint64 id);
    // Ventas pendientes de cobro (2.14.0), de la más vieja a la más nueva. Cobrar es todo o nada: anota cuándo y
    // cómo pagó, y desde ahí suman en los reportes (el stock ya había bajado al llevárselas).
    QList<Operacion> pendientesDeCobro() const;
    int cantidadSinCobrar() const;
    Resultado cobrarOperaciones(const QList<qint64>& ids, const QString& medioPago);
    // Lo mismo, pero eligiendo productos y con un recargo opcional sobre lo que se paga (2.15.0). Una venta no cambia
    // nunca: si se cobra una parte, o con recargo, se anula y la reemplazan otras con la misma fecha y cliente (lo
    // cobrado y lo que falta). El stock queda igual y las versiones anteriores lo entienden.
    Resultado cobrar(const QList<CobroVenta>& cobros, const QString& medioPago, double recargo = 0, bool recargoEnPorcentaje = false);
    QStringList clientes() const;                                            // los ya usados, para no escribirlos distinto

    // ---- reportes y avisos
    Reporte reporte(const QDate& desde, const QDate& hasta) const;     // ventas, compras y ganancia del período
    QList<Alerta> alertas(int diasVencimiento = 30, const QDate& hoy = QDate::currentDate()) const;
    // Qué pedirle a cada proveedor (2.16.0) para que lo que se vende alcance esas semanas y nada quede en su stock
    // mínimo. Ordenado por proveedor (los que no tienen, al final) y por nombre.
    static constexpr int DIAS_VENTAS_PEDIDO = 56;                      // se miran las ventas de las últimas 8 semanas
    static constexpr int DIAS_MINIMOS_PEDIDO = 14;                     // con menos días, una venta suelta parecería un montón
    QList<ProductoAPedir> queComprar(int semanas, const QDate& hoy = QDate::currentDate()) const;
    // ---- rescatar lo que vence (2.19.0)
    // Lo vencido y lo que vence en esos días y todavía está, por fecha: cuánto sobraría y a cuánto ofrecerlo
    QList<ProductoPorVencer> porVencer(int dias, const QDate& hoy = QDate::currentDate()) const;
    // Cuánto se le suma al costo en general (30 = 30 %; 0 = no se cargó). Solo para los productos que no tienen
    // «Ganancia %» ni compras con costo. Queda en este equipo
    double gananciaHabitual() const;
    Resultado fijarGananciaHabitual(double porcentaje);
    // ---- cambiar precios en tanda (2.18.0)
    QList<CambioPrecio> preciosActuales() const;                       // los que no están en 0, por nombre; «despues» = «antes»
    // Todo o nada: si algún precio ya no es el «antes» que se mostró, no cambia ninguno. «detalle», para el deshacer
    Resultado cambiarPrecios(const QList<CambioPrecio>& cambios, const QString& detalle);
    CambioAnterior ultimoCambioPrecios() const;                        // solo los de este equipo
    PreciosDeshechos deshacerCambioPrecios();
    // ---- cierre de caja (2.17.0). Las fechas, como en las ventas: «2026-12-27T20:40:00»
    MovimientoCaja movimientoCaja(const QString& desde, const QString& hasta) const;   // después de «desde» y hasta «hasta»
    // De «c» se usan desde, fecha (vacía = ahora), inicial, salidas, contado, queda y nota; el efectivo lo calcula acá
    Resultado cerrarCaja(const CierreCaja& c);
    QList<CierreCaja> cierresDeCaja(int limite = 100) const;           // del más nuevo al más viejo
    Resultado borrarCierre(qint64 id);
    double costoPromedio(qint64 productoId) const;                     // de las compras con costo; 0 si no hay

    // ---- importación desde Excel
    QPair<int, int> previsualizarImportacion(const QList<ProductoImportado>& productos) const;  // (nuevos, existentes)
    QPair<int, int> importar(const QList<ProductoImportado>& productos);                         // (nuevos, actualizados)

    Resultado backup(const QString& destino);
    // Copia automática de cada día en backups/ (al lado de la base): automatica_AAAA-MM-DD.db. Si la del día ya
    // está no hace nada; quedan las últimas «conservar» (las copias hechas a mano no se tocan). id = 1 si hizo una.
    Resultado copiaDiaria(const QDate& hoy = QDate::currentDate(), int conservar = 7);
    QString carpetaCopias() const;

    // ---- sincronización
    QString dispositivo() const override { return dispositivo_; }
    QString nombreDispositivo() const override;
    void setNombreDispositivo(const QString& nombre);
    qint64 secuencia() const override;                                     // último número de cambio local
    QJsonArray cambiosDesde(qint64 desde) const override;                  // todo lo que cambió después de ese número
    QJsonArray filasPorUuid(const QStringList& uuids) const override;
    ResultadoAplicar aplicarCambios(const QJsonArray& filas) override;     // lo que mandó el otro (gana lo más nuevo)

    QList<Par> pares() const;
    std::optional<Par> par(const QString& dispositivo) const override;
    void guardarPar(const Par& p) override;
    void eliminarPar(const QString& dispositivo);

private:
    void crearEsquema();
    void llevarAEsquema3();                                       // bases de versiones muy viejas
    void migrarDesdeEsquema3();                                   // 2.1.0 -> 2.2.0: uuid, marcas de cambio, columnas, movimientos
    void crearColumnasBase();
    void asegurarColumnaGanancia();
    void pedirLoAnterior(const char* tabla);                      // lo que el otro equipo mandó antes de actualizar este
    void asegurarColumnasOperaciones();                           // 2.10.0: anulada, medio de pago, cliente y descuento
    bool existeTabla(const QString& nombre) const;
    QString config(const QString& clave, const QString& porDefecto = QString()) const;
    void fijarConfigLocal(const QString& clave, const QString& valor);
    qint64 siguienteCambio();
    void marcar(const char* tabla, qint64 id);                    // cambio local: fecha, autor y número de cambio
    qint64 insertarProducto(const Producto& p);                   // sin cantidad: el stock inicial va como movimiento
    void anotarAjuste(const QString& productoUuid, qint64 delta, const QString& motivo);
    qint64 sumaMovimientos(const QString& productoUuid) const;    // ajustes + compras - ventas (puede dar negativo)
    void recalcularCantidad(const QString& productoUuid);        // cantidad = max(0, suma de movimientos)
    // Las dos, dentro de una transacción ya abierta
    QString anularSinConfirmar(qint64 id, QStringList* ajustes = nullptr);   // devuelve el error ("" = bien)
    void resolverDivisiones(const QStringList& divididas, ResultadoAplicar* r);
    QJsonObject jsonProducto(qint64 id) const;
    QJsonObject jsonColumna(qint64 id) const;
    QJsonObject jsonAjuste(qint64 id) const;
    QJsonObject jsonOperacion(qint64 id) const;
    QJsonObject jsonCierre(qint64 id) const;
    QJsonObject jsonFoto(qint64 id, qint64* libre) const;         // la foto va solo si entra en lo que queda libre del mensaje
    QJsonObject jsonPideFotos() const;                            // las que faltan (vacío si no falta ninguna)
    QHash<QString, qint64> indiceExistentes() const;
    static QString claveProducto(const QString& nombre, const QString& categoria);
    QStringList distintos(const QString& columna) const;

    QString ruta_;
    QString conexion_;
    mutable QSqlDatabase db_;
    bool abierta_ = false;
    QString errorApertura_;
    QString dispositivo_;
};
