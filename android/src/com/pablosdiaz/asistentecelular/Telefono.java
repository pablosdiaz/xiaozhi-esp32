package com.pablosdiaz.asistentecelular;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.ContactsContract;
import android.telecom.TelecomManager;

import java.util.ArrayList;
import java.util.List;

/**
 * Llama por la línea del celular a un número que el usuario dictó o a un contacto de la agenda, y
 * pone el altavoz.
 */
final class Telefono {
    private static final long ESPERA_LLAMADA_MS = 10000;

    private Telefono() {}

    static String llamar(ControlService servicio, String dictado) throws Servidor.Falla {
        dictado = dictado.trim();
        if (dictado.isEmpty()) throw new Servidor.Falla("Falta a quién llamar.");
        String numero = Textos.numeroDeTelefono(dictado);
        String quien = null;
        if (numero == null) {
            if (dictado.matches(".*[0-9].*")) {
                throw new Servidor.Falla("Ese número no se entiende. Tiene que tener entre 3 y 15 "
                        + "cifras.");
            }
            String[] encontrado = buscar(servicio, dictado);
            quien = encontrado[0];
            numero = encontrado[1];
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
        String dicho = quien != null ? quien + ", al " + Textos.cifras(numero)
                                     : "al " + Textos.cifras(numero);
        // Muchos celulares ya la empiezan en altavoz; si no, se toca el botón
        if (WhatsApp.ponerAltavoz(servicio, null, ESPERA_LLAMADA_MS)) {
            return "Llamando a " + dicho + ", con el altavoz puesto.";
        }
        return "Se pidió la llamada a " + dicho + ", pero no se pudo confirmar el altavoz. Puede "
                + "que la llamada no haya empezado: hay que revisar el celular.";
    }

    /** Nombre y número de un contacto de la agenda; si hay varios, pide que el usuario elija. */
    private static String[] buscar(Context contexto, String nombre) throws Servidor.Falla {
        if (contexto.checkSelfPermission(Manifest.permission.READ_CONTACTS)
                != PackageManager.PERMISSION_GRANTED) {
            throw new Servidor.Falla("Para llamar a un contacto por el nombre falta el permiso de "
                    + "contactos. Se activa en la aplicación Asistente Celular, en el botón de "
                    + "contactos.");
        }
        List<String> nombres = new ArrayList<>();
        List<String> numeros = new ArrayList<>();
        String[] columnas = {ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME,
            ContactsContract.CommonDataKinds.Phone.NUMBER};
        try (Cursor fila = contexto.getContentResolver().query(
                ContactsContract.CommonDataKinds.Phone.CONTENT_URI, columnas, null, null, null)) {
            while (fila != null && fila.moveToNext()) {
                String uno = fila.getString(0);
                String numero = Textos.numeroDeTelefono(fila.getString(1));
                if (uno == null || numero == null) continue;
                boolean repetido = false;
                for (int i = 0; i < numeros.size(); i++) {
                    repetido |= nombres.get(i).equals(uno)
                            && Textos.mismoTelefono(numeros.get(i), numero);
                }
                if (repetido) continue;
                nombres.add(uno);
                numeros.add(numero);
            }
        }
        List<Integer> hallados = Textos.buscar(nombres, nombre);
        if (hallados.isEmpty()) {
            throw new Servidor.Falla("No hay ningún contacto llamado " + nombre + " en la agenda.");
        }
        if (hallados.size() > 1) {
            StringBuilder lista = new StringBuilder("Hay varios números, preguntá cuál: ");
            for (int i = 0; i < hallados.size() && i < 6; i++) {
                int uno = hallados.get(i);
                lista.append(i == 0 ? "" : ", ").append(nombres.get(uno)).append(": ")
                        .append(numeros.get(uno));
            }
            throw new Servidor.Falla(lista + ". Después llamá con el número elegido.");
        }
        return new String[] {nombres.get(hallados.get(0)), numeros.get(hallados.get(0))};
    }
}
