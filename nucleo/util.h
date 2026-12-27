#pragma once
#include "modelos.h"
#include <QDate>
#include <QVariant>
#include <optional>

constexpr int DIAS_AVISO_VENCIMIENTO = 30;   // desde cuántos días antes se marca "por vencer"

enum class EstadoVencimiento { Ninguno, Ok, PorVencer, Vencido };

// ---- precios
bool parsearPrecio(const QString& texto, double* valor);   // '4000', '$ 4.000', '1.500,50', '1500.5'
QString formatearPrecio(double valor);                      // 4000 -> "$ 4.000" | 1500.5 -> "$ 1.500,50"
QString textoPrecios(const QList<Precio>& precios);         // "500 g: $ 4.000 · 250 g: $ 2.200"

// ---- valores de las columnas propias
bool parsearNumero(const QString& texto, double* valor);   // como parsearPrecio pero acepta negativos: '12', '1.234,5', '-3,5'
QString formatearNumero(double valor);                      // 12 -> "12" | 1234.5 -> "1.234,5"
// Pasa lo que escribió la persona a como se guarda: números con punto decimal ("1234.5"), fechas "YYYY-MM-DD".
// Un texto vacío es válido (queda sin valor). Si no se entiende, devuelve false.
bool normalizarValorColumna(TipoColumna tipo, const QString& texto, QString* guardado);
// Lo contrario: cómo se muestra lo guardado ("1.234,5", "01/11/2026"). Si no encaja con el tipo, se muestra tal cual.
QString textoValorColumna(TipoColumna tipo, const QString& guardado);
// Valor para ordenar una columna (los números como números, las fechas como "YYYY-MM-DD", el texto en minúsculas)
QVariant valorOrdenColumna(TipoColumna tipo, const QString& guardado);

// ---- vencimientos
std::optional<int> diasParaVencer(const QString& vencimiento, const QDate& hoy = QDate::currentDate());
EstadoVencimiento estadoVencimiento(const QString& vencimiento, const QDate& hoy = QDate::currentDate());

// ---- búsqueda
QString normalizarBusqueda(const QString& texto);          // sin mayúsculas ni tildes: "AZÚCAR" -> "azucar"

struct FiltroPrecio {
    double minimo = 0, maximo = 0;
    bool minimoInclusivo = true, maximoInclusivo = true;
    bool soloPrecio = false;    // true en rangos y comparaciones; false en un número suelto (que también busca como texto)
    bool coincide(double precio) const;
};
// '4000' | '2000-5000' | '<3000' | '>=2000'  ->  filtro; si no es una expresión de precio, nullopt
std::optional<FiltroPrecio> interpretarFiltroPrecio(const QString& token);

// Cada palabra de la consulta tiene que coincidir (con el nombre, código, categoría, proveedor, lo cargado en las
// columnas propias o algún precio)
bool productoCoincide(const Producto& p, const QString& consulta);
QList<Producto> filtrarProductos(const QList<Producto>& todos, const QString& consulta);

// ---- qué comprar
QString textoRitmo(int vendidas, int dias);                 // "3 por semana", "1 cada 4 semanas", "sin ventas"
// El pedido para pegar en WhatsApp, con cada producto y cuántos (los que tienen 0 no van). Vacío si no queda ninguno
QString textoPedido(const QList<QPair<QString, int>>& productos);

// ---- rescatar lo que vence
// A cuánto ofrecerlo para que se venda antes de vencer: cuanto menos falta, más cerca del costo (la última semana, al
// costo). Va redondeado y siempre queda por debajo del precio y nunca por debajo del costo; 0 si no hay forma
double ofertaSugerida(double precio, double costo, int dias);
QString textoVence(const ProductoPorVencer& p);            // "Venció el 20/12", "Hoy", "Mañana", "En 9 días (05/01)"
QString textoCosto(const ProductoPorVencer& p);            // "$ 1.250,50", "$ 1.539 aprox." (para arriba) o vacío
QString textoOferta(const ProductoPorVencer& p);           // "$ 1.600 (20 % menos)" o por qué no hay
QString textoRescate(const QList<ProductoPorVencer>& lista);   // cuánta plata está en juego y cuánta se puede rescatar

// ---- cambiar precios
// El precio con el porcentaje (negativo = baja), redondeado al múltiplo más cercano de «redondeo» (0 = a centavos).
// El redondeo nunca da vuelta el cambio (un aumento no baja el precio) ni deja un precio en 0.
double precioNuevo(double precio, double porcentaje, double redondeo);
QString textoCambioPrecios(double porcentaje, const QString& proveedor, const QString& categoria);   // "10 % más · Sol · Harinas"
QString textoDeshecho(const PreciosDeshechos& r);          // "Volvieron 34 precios. 2 quedaron como están…"

// ---- cierre de caja
QString textoDiferencia(double diferencia);                 // "Sobran $ 500", "Faltan $ 1.200", "Justo"
// Desde cuándo contar: el último cierre o, si no hay o pasó más de una semana, hoy desde las 0 (fechas ISO con hora)
QString inicioDeCaja(const QString& ultimoCierre, const QString& ahora);

// ---- exportar (la PC y el celular)
QString campoCsv(const QString& s);                         // entre comillas si tiene ; " o un salto de línea
// La lista en CSV para Excel/LibreOffice: separado con «;», en UTF-8 con BOM (para que respete las tildes),
// las columnas del programa y después las propias
QByteArray csvDeProductos(const QList<Producto>& productos, const QList<Columna>& propias);
