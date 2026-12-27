package com.pablosdiaz.asistentecelular;

import android.content.Context;
import android.content.SharedPreferences;

/** La clave compartida con el asistente. Se guarda solo en la memoria privada de la aplicación. */
final class Ajustes {
    private Ajustes() {}

    private static SharedPreferences datos(Context contexto) {
        return contexto.getSharedPreferences("asistente", Context.MODE_PRIVATE);
    }

    static String clave(Context contexto) {
        String clave = datos(contexto).getString("clave", null);
        return Canal.esClave(clave) ? clave : null;
    }

    static void guardar(Context contexto, String clave) {
        datos(contexto).edit().putString("clave", clave).commit();
        ControlService servicio = ControlService.activo;
        if (servicio != null) servicio.reiniciar();
    }
}
