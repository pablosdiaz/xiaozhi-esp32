package com.pablosdiaz.asistentecelular;

import android.Manifest;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.ContactsContract;
import android.view.accessibility.AccessibilityNodeInfo;

import java.util.ArrayList;
import java.util.List;

/**
 * Manda un mensaje de WhatsApp que el usuario dictó y confirmó. Si hay un aviso de ese chat, lo
 * responde desde el aviso, lo que funciona aun con el celular bloqueado. Si no, abre el chat del
 * contacto con el texto escrito y toca Enviar.
 */
final class WhatsApp {
    static final String[] PAQUETES = {"com.whatsapp", "com.whatsapp.w4b"};
    private static final String[] PERFILES = {
        "vnd.android.cursor.item/vnd.com.whatsapp.profile",
        "vnd.android.cursor.item/vnd.com.whatsapp.w4b.profile",
    };
    private static final int MAX_TEXTO = 1500;
    private static final long ESPERA_CHAT_MS = 8000;
    private static final long ESPERA_ENVIO_MS = 4000;

    private WhatsApp() {}

    static boolean esWhatsApp(String paquete) {
        for (String nuestro : PAQUETES) {
            if (nuestro.equals(paquete)) return true;
        }
        return false;
    }

    /** `pedido`: el destinatario, un salto de línea y el texto. */
    static String enviar(ControlService servicio, String pedido) throws Servidor.Falla {
        int corte = pedido.indexOf('\n');
        String para = corte < 0 ? "" : pedido.substring(0, corte).trim();
        String texto = corte < 0 ? "" : pedido.substring(corte + 1).trim();
        if (para.isEmpty() || texto.isEmpty()) {
            throw new Servidor.Falla("Falta a quién mandarlo o qué decir.");
        }
        if (texto.length() > MAX_TEXTO) {
            throw new Servidor.Falla("El mensaje es demasiado largo.");
        }
        String respondido = MensajesService.responder(para, texto);
        if (respondido != null) return respondido;

        Contacto contacto = buscar(servicio, para);
        servicio.exigirDesbloqueado();
        Intent abrir = new Intent(Intent.ACTION_VIEW,
                Uri.parse(Textos.enlaceWhatsApp(contacto.numero, texto)))
                .setPackage(contacto.paquete)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            servicio.startActivity(abrir);
        } catch (RuntimeException e) {
            throw new Servidor.Falla("No se pudo abrir WhatsApp.");
        }
        return tocarEnviar(servicio, contacto, texto);
    }

    private static final class Contacto {
        final String nombre;
        final String numero;
        final String paquete;

        Contacto(String nombre, String numero, String paquete) {
            this.nombre = nombre;
            this.numero = numero;
            this.paquete = paquete;
        }
    }

    /** WhatsApp anota en los contactos del celular cuáles tienen WhatsApp y con qué número. */
    private static Contacto buscar(Context contexto, String para) throws Servidor.Falla {
        if (contexto.checkSelfPermission(Manifest.permission.READ_CONTACTS)
                != PackageManager.PERMISSION_GRANTED) {
            throw new Servidor.Falla("No hay un aviso de " + para + " para responder, y para "
                    + "escribirle a otros falta el permiso de contactos. Se activa en la aplicación "
                    + "Asistente Celular, en el botón de contactos.");
        }
        List<Contacto> contactos = new ArrayList<>();
        List<String> nombres = new ArrayList<>();
        ContentResolver datos = contexto.getContentResolver();
        String[] columnas = {ContactsContract.Data.DISPLAY_NAME, ContactsContract.Data.DATA1,
            ContactsContract.Data.MIMETYPE};
        try (Cursor fila = datos.query(ContactsContract.Data.CONTENT_URI, columnas,
                ContactsContract.Data.MIMETYPE + " IN (?, ?)", PERFILES, null)) {
            while (fila != null && fila.moveToNext()) {
                String nombre = fila.getString(0);
                String numero = Textos.numeroDeWhatsApp(fila.getString(1));
                if (nombre == null || numero == null) continue;
                String paquete = PERFILES[1].equals(fila.getString(2)) ? PAQUETES[1] : PAQUETES[0];
                if (!instalada(contexto, paquete)) continue;
                boolean repetido = false;
                for (Contacto otro : contactos) {
                    repetido |= otro.numero.equals(numero) && otro.nombre.equals(nombre);
                }
                if (repetido) continue;
                contactos.add(new Contacto(nombre, numero, paquete));
                nombres.add(nombre);
            }
        }
        List<Integer> hallados = Textos.buscar(nombres, para);
        if (hallados.isEmpty()) {
            throw new Servidor.Falla("No hay ningún contacto de WhatsApp llamado " + para + ".");
        }
        if (hallados.size() > 1) {
            StringBuilder lista = new StringBuilder("Hay varios contactos, preguntá cuál: ");
            for (int i = 0; i < hallados.size() && i < 6; i++) {
                Contacto uno = contactos.get(hallados.get(i));
                lista.append(i == 0 ? "" : ", ").append(uno.nombre)
                        .append(" (termina en ").append(Textos.finalDe(uno.numero)).append(")");
            }
            throw new Servidor.Falla(lista + ".");
        }
        return contactos.get(hallados.get(0));
    }

    private static boolean instalada(Context contexto, String paquete) {
        try {
            contexto.getPackageManager().getPackageInfo(paquete, 0);
            return true;
        } catch (PackageManager.NameNotFoundException e) {
            return false;
        }
    }

    /** Solo dice que se envió si el texto salió del cuadro de escribir. */
    private static String tocarEnviar(ControlService servicio, Contacto contacto, String texto)
            throws Servidor.Falla {
        String idCuadro = contacto.paquete + ":id/entry";
        String idEnviar = contacto.paquete + ":id/send";
        long limite = SystemClock.uptimeMillis() + ESPERA_CHAT_MS;
        AccessibilityNodeInfo cuadro = null;
        AccessibilityNodeInfo enviar = null;
        while (SystemClock.uptimeMillis() < limite) {
            SystemClock.sleep(250);
            AccessibilityNodeInfo raiz = servicio.getRootInActiveWindow();
            if (raiz == null || !contacto.paquete.contentEquals(ControlService.texto(
                    raiz.getPackageName()))) {
                continue;
            }
            cuadro = primero(raiz.findAccessibilityNodeInfosByViewId(idCuadro));
            if (cuadro == null) continue;
            if (!Textos.mismo(ControlService.texto(cuadro.getText()).toString(), texto)) {
                // A veces WhatsApp no completa el texto del enlace
                Bundle argumentos = new Bundle();
                argumentos.putCharSequence(
                        AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, texto);
                cuadro.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, argumentos);
                continue;
            }
            enviar = primero(raiz.findAccessibilityNodeInfosByViewId(idEnviar));
            if (enviar != null) break;
        }
        if (cuadro == null) {
            throw new Servidor.Falla("Se abrió WhatsApp pero no apareció el chat de "
                    + contacto.nombre + ". Puede que ese número no tenga WhatsApp.");
        }
        if (enviar == null || !enviar.performAction(AccessibilityNodeInfo.ACTION_CLICK)) {
            throw new Servidor.Falla("El mensaje quedó escrito en el chat de " + contacto.nombre
                    + ", pero no se pudo tocar Enviar. Hay que enviarlo a mano.");
        }
        limite = SystemClock.uptimeMillis() + ESPERA_ENVIO_MS;
        while (SystemClock.uptimeMillis() < limite) {
            SystemClock.sleep(250);
            cuadro.refresh();
            if (!Textos.mismo(ControlService.texto(cuadro.getText()).toString(), texto)) {
                return "Enviado por WhatsApp a " + contacto.nombre + ".";
            }
        }
        throw new Servidor.Falla("Se tocó Enviar en el chat de " + contacto.nombre
                + ", pero no se pudo confirmar que salió. Hay que revisar el celular.");
    }

    private static AccessibilityNodeInfo primero(List<AccessibilityNodeInfo> nodos) {
        return nodos == null || nodos.isEmpty() ? null : nodos.get(0);
    }
}
