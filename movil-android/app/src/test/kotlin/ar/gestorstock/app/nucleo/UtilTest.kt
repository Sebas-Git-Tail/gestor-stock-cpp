// Las mismas pruebas que tests/tst_util.cpp de la PC.
package ar.gestorstock.app.nucleo

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalDate

class UtilTest {
    @Test fun parsearPrecio() {
        val casos = listOf("4000" to 4000.0, "$ 4.000" to 4000.0, "1.500,50" to 1500.5, "1500,5" to 1500.5, "1500.5" to 1500.5,
            "" to null, "abc" to null, "-5" to null, "1,5,3" to null)
        for ((texto, valor) in casos) assertEquals(texto, valor, parsearPrecio(texto))
    }

    @Test fun formatearPrecio() {
        assertEquals("$ 4.000", formatearPrecio(4000.0))
        assertEquals("$ 1.500,50", formatearPrecio(1500.5))
        assertEquals("$ 0", formatearPrecio(0.0))
        assertEquals("$ 1.234.567", formatearPrecio(1234567.0))
        assertEquals("500 g: $ 4.000 · $ 2.200", textoPrecios(listOf(Precio("500 g", 4000.0), Precio("", 2200.0))))
        assertEquals("$ 1,00", formatearPrecio(1.004))
        assertEquals("$ 0,10", formatearPrecio(0.1))
    }

    @Test fun estadoVencimiento() {
        val hoy = LocalDate.of(2026, 10, 20)
        assertEquals(EstadoVencimiento.Ninguno, estadoVencimiento("", hoy))
        assertEquals(EstadoVencimiento.Vencido, estadoVencimiento("2026-10-19", hoy))
        assertEquals(EstadoVencimiento.PorVencer, estadoVencimiento("2026-10-20", hoy))
        assertEquals(EstadoVencimiento.PorVencer, estadoVencimiento("2026-11-19", hoy))
        assertEquals(EstadoVencimiento.Ok, estadoVencimiento("2026-11-20", hoy))
        assertEquals(5, diasParaVencer("2026-10-25", hoy))
    }

    @Test fun normalizarBusqueda() {
        assertEquals("azucar mascabo", normalizarBusqueda("AZÚCAR Mascabó"))
        assertEquals("pezuna", normalizarBusqueda("Pezuña"))
    }

    @Test fun filtroDePrecio() {
        assertTrue(interpretarFiltroPrecio("4000")!!.coincide(4000.0))
        assertFalse(interpretarFiltroPrecio("4000")!!.coincide(4001.0))
        assertFalse(interpretarFiltroPrecio("4000")!!.soloPrecio)
        val rango = interpretarFiltroPrecio("2000-5000")!!
        assertTrue(rango.soloPrecio && rango.coincide(2000.0) && rango.coincide(5000.0) && !rango.coincide(5001.0))
        assertTrue(interpretarFiltroPrecio("5000-2000")!!.coincide(3000.0))
        assertTrue(interpretarFiltroPrecio("<3000")!!.coincide(2999.0) && !interpretarFiltroPrecio("<3000")!!.coincide(3000.0))
        assertTrue(interpretarFiltroPrecio("<=3000")!!.coincide(3000.0))
        assertTrue(interpretarFiltroPrecio(">3000")!!.coincide(3001.0) && !interpretarFiltroPrecio(">3000")!!.coincide(3000.0))
        assertTrue(interpretarFiltroPrecio(">=3000")!!.coincide(3000.0))
        assertTrue(interpretarFiltroPrecio("$1.500,50")!!.coincide(1500.5))
        assertNull(interpretarFiltroPrecio("avena"))
        assertNull(interpretarFiltroPrecio("pan-dulce"))
    }

    @Test fun buscar() {
        val a = Producto(id = 1, nombre = "AZÚCAR MASCABO", categoria = "AZUCARES", proveedor = "ZUCCHI",
            precios = listOf(Precio("500 g", 4000.0), Precio("250 g", 2200.0)))
        val b = Producto(id = 2, nombre = "Avena instantánea 500 g", categoria = "AVENAS", proveedor = "SMILE", precios = listOf(Precio("", 1800.0)))
        val c = Producto(id = 3, nombre = "Miel", codigo = "M-4000")
        val todos = listOf(a, b, c)
        fun ids(q: String) = filtrarProductos(todos, q).map { it.id }
        assertEquals(listOf(1L, 2, 3), ids(""))
        assertEquals(listOf(1L), ids("azucar"))
        assertEquals(listOf(1L), ids("AZÚCAR"))
        assertEquals(listOf(1L), ids("zucchi"))
        assertEquals(listOf(1L, 3), ids("4000"))
        assertEquals(listOf(1L), ids("2200"))
        assertEquals(listOf(1L, 2), ids("1000-2500"))
        assertEquals(listOf(1L, 2), ids("1000 - 2500"))
        assertEquals(listOf(2L), ids("<2000"))
        assertEquals(listOf(1L), ids("> 3000"))
        assertEquals(listOf(2L), ids("500"))
        assertEquals(listOf(1L), ids("$ 4.000"))
        assertEquals(listOf(2L), ids("1800 $"))
        assertEquals(listOf(2L), ids("avena 1800"))
        assertEquals(emptyList<Long>(), ids("avena 4000"))
        assertEquals(emptyList<Long>(), ids("inexistente"))
    }

    @Test fun numerosConSigno() {
        assertEquals(-3.5, parsearNumero("-3,5"))
        assertEquals(-1500.0, parsearNumero("-1.500"))
        assertEquals(1234.5, parsearNumero("1.234,5"))
        assertEquals(7.0, parsearNumero("+7"))
        assertNull(parsearNumero("abc"))
        assertNull(parsearNumero(""))
        assertNull(parsearNumero("1,5,3"))
        assertNull(parsearPrecio("-5"))
        assertEquals(1500.5, parsearPrecio("1.500,50"))
    }

    @Test fun formatoDeNumeros() {
        assertEquals("12", formatearNumero(12.0))
        assertEquals("1.234,5", formatearNumero(1234.5))
        assertEquals("1.234.567,25", formatearNumero(1234567.25))
        assertEquals("-0,5", formatearNumero(-0.5))
        assertEquals("0", formatearNumero(0.0))
        assertEquals("2", formatearNumero(2.0))
        assertEquals("0,125", formatearNumero(0.125))
        assertEquals("0", formatearNumero(-0.0000001))
    }

    @Test fun numeroComoQt() {
        assertEquals("1234.5", numeroG15(1234.5))
        assertEquals("0.1", numeroG15(0.1))
        assertEquals("1e+20", numeroG15(1e20))
        assertEquals("1.5e-05", numeroG15(0.000015))
        assertEquals("0.0001", numeroG15(0.0001))
        assertEquals("-3.5", numeroG15(-3.5))
        assertEquals("123456789012345", numeroG15(123456789012345.0))
        assertEquals("1.23456789012346e+15", numeroG15(1234567890123456.0))
        assertEquals("2.5", numeroG(2.5, 6))
        assertEquals("1e+06", numeroG(1000000.0, 6))
    }

    @Test fun valoresDeColumnasSegunSuTipo() {
        assertEquals("1234.5", normalizarValorColumna(TipoColumna.Numero, " 1.234,5 "))
        assertEquals("", normalizarValorColumna(TipoColumna.Numero, ""))
        assertNull(normalizarValorColumna(TipoColumna.Numero, "mucho"))
        assertEquals("12", normalizarValorColumna(TipoColumna.Entero, "12"))
        assertNull(normalizarValorColumna(TipoColumna.Entero, "1,5"))
        assertEquals("2026-11-01", normalizarValorColumna(TipoColumna.Fecha, "01/11/2026"))
        assertEquals("2026-11-01", normalizarValorColumna(TipoColumna.Fecha, "1/11/26"))
        assertEquals("2026-11-01", normalizarValorColumna(TipoColumna.Fecha, "2026-11-01"))
        assertEquals("2026-11-01", normalizarValorColumna(TipoColumna.Fecha, "1-11-2026"))
        assertNull(normalizarValorColumna(TipoColumna.Fecha, "31/02/2026"))
        assertNull(normalizarValorColumna(TipoColumna.Fecha, "ayer"))
        assertEquals("hola  mundo", normalizarValorColumna(TipoColumna.Texto, "  hola  mundo "))

        assertEquals("1.234,5", textoValorColumna(TipoColumna.Numero, "1234.5"))
        assertEquals("1,234", textoValorColumna(TipoColumna.Numero, "1.234"))
        assertEquals("texto raro", textoValorColumna(TipoColumna.Numero, "texto raro"))
        assertEquals("01/11/2026", textoValorColumna(TipoColumna.Fecha, "2026-11-01"))
        assertEquals("hola", textoValorColumna(TipoColumna.Texto, "hola"))
        assertEquals("", textoValorColumna(TipoColumna.Fecha, ""))
    }

    @Test fun laBusquedaEntiendeLosNumerosComoSeEscriben() {
        val a = Producto(id = 1, nombre = "Avena", extra = mapOf("u1" to "1234.5"))
        assertTrue(productoCoincide(a, "1234.5"))
        assertTrue(productoCoincide(a, "1.234,5"))
        assertTrue(productoCoincide(a, "1234,5"))
        assertFalse(productoCoincide(a, "1.234,6"))
    }

    @Test fun laBusquedaMiraLasColumnasPropias() {
        val a = Producto(id = 1, nombre = "Avena", extra = mapOf("u1" to "Krocante"))
        val b = Producto(id = 2, nombre = "Sal", extra = mapOf("u1" to "Celusal", "u2" to "2026-11-01"))
        assertTrue(productoCoincide(a, "krocante"))
        assertFalse(productoCoincide(b, "krocante"))
        assertTrue(productoCoincide(b, "celusal sal"))
        assertTrue(productoCoincide(b, "2026-11-01"))
    }

    @Test fun csvComoLaPc() {
        val p = Producto(codigo = "A1", nombre = "Avena; fina", cantidad = 3, precios = listOf(Precio("500 g", 4000.0), Precio("", 1500.5)),
            extra = mapOf("u1" to "2026-11-01"))
        val csv = String(csvDeProductos(listOf(p), listOf(Columna(uuid = "u1", nombre = "Llega", tipo = TipoColumna.Fecha))))
        assertEquals("﻿Código;Nombre;Categoría;Proveedor;Cantidad;Precios;Medida bolsa;Vencimiento;Stock mínimo;Notas;Llega\n" +
            "A1;\"Avena; fina\";;;3;500 g: 4000 | 1500.5;;;0;;01/11/2026\n", csv)
    }

    @Test fun elRitmoYElPedido() {
        assertEquals("sin ventas", textoRitmo(0, 0))
        assertEquals("4 por semana", textoRitmo(28, 56))               // 3,5
        assertEquals("1 por semana", textoRitmo(9, 56))
        assertEquals("1 por semana", textoRitmo(7, 56))                // 0,875
        assertEquals("1 cada 4 semanas", textoRitmo(2, 56))
        assertEquals("1 cada 8 semanas", textoRitmo(1, 56))
        assertEquals("3 por semana", textoRitmo(6, 15))
        assertEquals("Hola, te paso el pedido:\n• 3 × Avena x 500 g\n• 12 × Nuez mariposa",
            textoPedido(listOf("Avena x 500 g" to 3, "Sal" to 0, " Nuez  mariposa " to 12)))
        assertEquals("", textoPedido(listOf("Sal" to 0)))
        assertEquals("", textoPedido(emptyList()))
    }

    @Test fun laDiferenciaYElInicioDeCaja() {
        assertEquals("Justo", textoDiferencia(0.0))
        assertEquals("Sobran $ 500", textoDiferencia(500.0))
        assertEquals("Faltan $ 1.200,50", textoDiferencia(-1200.5))
        assertEquals("2026-12-27T00:00:00", inicioDeCaja("", "2026-12-27T20:40:00"))
        assertEquals("2026-12-27T13:05:10", inicioDeCaja("2026-12-27T13:05:10", "2026-12-27T20:40:00"))
        assertEquals("2026-12-20T20:00:00", inicioDeCaja("2026-12-20T20:00:00", "2026-12-27T20:40:00"))
        assertEquals("2026-12-27T00:00:00", inicioDeCaja("2026-12-19T23:00:00", "2026-12-27T20:40:00"))
    }

    @Test fun laOfertaDeLoQueVence() {
        assertEquals(1500.0, ofertaSugerida(2000.0, 1500.0, 7), 0.0)
        assertEquals(1700.0, ofertaSugerida(2000.0, 1500.0, 8), 0.0)
        assertEquals(1800.0, ofertaSugerida(2000.0, 1500.0, 30), 0.0)
        assertEquals(1900.0, ofertaSugerida(2000.0, 1500.0, 31), 0.0)
        assertEquals(970.0, ofertaSugerida(1000.0, 961.54, 3), 0.0)
        assertEquals(900.0, ofertaSugerida(1000.0, 769.23, 60), 0.0)
        assertEquals(250.0, ofertaSugerida(300.0, 230.77, 5), 0.0)
        assertEquals(0.0, ofertaSugerida(1000.0, 995.0, 5), 0.0)
        assertEquals(0.0, ofertaSugerida(1000.0, 1200.0, 5), 0.0)
        assertEquals(0.0, ofertaSugerida(1000.0, 0.0, 5), 0.0)
        assertEquals(0.0, ofertaSugerida(2000.0, 1500.0, -1), 0.0)
    }

    @Test fun elPrecioNuevo() {
        assertEquals(3500.0, precioNuevo(3200.0, 10.0, 100.0), 0.0)
        assertEquals(3900.0, precioNuevo(3500.0, 10.0, 100.0), 0.0)          // 3850: la mitad, para arriba
        assertEquals(3749.63, precioNuevo(3333.0, 12.5, 0.0), 0.0)
        assertEquals(2900.0, precioNuevo(3200.0, -10.0, 100.0), 0.0)
        assertEquals(300.0, precioNuevo(300.0, 10.0, 100.0), 0.0)
        assertEquals(3240.0, precioNuevo(3240.0, 0.1, 100.0), 0.0)           // un aumento no baja el precio
        assertEquals(3260.0, precioNuevo(3260.0, -0.1, 100.0), 0.0)
        assertEquals(150.0, precioNuevo(300.0, -50.0, 1000.0), 0.0)          // redondeado daría 0
        assertEquals(0.01, precioNuevo(0.01, -99.0, 0.0), 0.0)
        assertEquals("10 % más · Sol", textoCambioPrecios(10.0, "Sol", ""))
        assertEquals("12,5 % menos", textoCambioPrecios(-12.5, "", ""))
        assertEquals("Volvieron 34 precios a los de antes.", textoDeshecho(PreciosDeshechos(true, "", 34, 0)))
        assertEquals("Volvió 1 precio al de antes. 2 quedaron como están porque se cambiaron después.", textoDeshecho(PreciosDeshechos(true, "", 1, 2)))
        assertEquals("No volvió ningún precio. 1 quedó como está porque se cambió después.", textoDeshecho(PreciosDeshechos(true, "", 0, 1)))
    }

    @Test fun redondeaComoStdRound() {
        assertEquals(2.0, redondearComoC(1.5), 0.0)
        assertEquals(3.0, redondearComoC(2.5), 0.0)
        assertEquals(-3.0, redondearComoC(-2.5), 0.0)
        assertEquals(0.0, redondearComoC(0.49999999999999994), 0.0)
        assertEquals(0.13, aCentavos(0.125), 0.0)
        assertEquals(125.13, montoEnPesos(12.5, true, 1001.0), 0.0)
    }
}
