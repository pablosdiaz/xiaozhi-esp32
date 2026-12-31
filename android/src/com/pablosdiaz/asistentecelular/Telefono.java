package com.pablosdiaz.asistentecelular;

import android.Manifest;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.telecom.TelecomManager;

/** Llama por la línea del celular a un número que el usuario dictó, y pone el altavoz. */
final class Telefono {
    private static final long ESPERA_LLAMADA_MS = 10000;

    private Telefono() {}

    static String llamar(ControlService servicio, String dictado) throws Servidor.Falla {
        String numero = Textos.numeroDeTelefono(dictado);
        if (numero == null) {
            throw new Servidor.Falla("Ese número no se entiende. Tiene que tener entre 3 y 15 "
                    + "cifras.");
        }
        if (servicio.checkSelfPermission(Manifest.permission.CALL_PHONE)
                != PackageManager.PERMISSION_GRANTED) {
            throw new Servidor.Falla("Para llamar por teléfono falta el permiso de llamadas. Se "
                    + "activa en la aplicación Asistente Celular, en el botón de llamadas.");
        }
        servicio.exigirDesbloqueado();
        Bundle extras = new Bundle();
        extras.putBoolean(TelecomManager.EXTRA_START_CALL_WITH_SPEAKERPHONE, true);
        try {
            servicio.getSystemService(TelecomManager.class)
                    .placeCall(Uri.fromParts("tel", numero, null), extras);
        } catch (RuntimeException e) {
            throw new Servidor.Falla("El celular no dejó hacer la llamada.");
        }
        String dicho = Textos.cifras(numero);
        // Muchos celulares ya la empiezan en altavoz; si no, se toca el botón
        if (WhatsApp.ponerAltavoz(servicio, null, ESPERA_LLAMADA_MS)) {
            return "Llamando al " + dicho + ", con el altavoz puesto.";
        }
        return "Se pidió la llamada al " + dicho + ", pero no se pudo confirmar el altavoz. Puede "
                + "que la llamada no haya empezado: hay que revisar el celular.";
    }
}
