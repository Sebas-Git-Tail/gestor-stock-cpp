// Lo propio del gestor en la sincronización con la PC (el protocolo está en comun-android, igual que comun-qt).
package ar.gestorstock.app.nucleo

import com.sebastian.comun.sinc.PerfilSinc

const val PUERTO_SINC = 45464
const val PUERTO_BUSQUEDA = 45465

/** Igual que sinc::perfil() de nucleo/sincronizacion.h. */
val PERFIL_GESTOR = PerfilSinc("Gestor de Stock", "GS", "gs", PUERTO_SINC, PUERTO_BUSQUEDA)
