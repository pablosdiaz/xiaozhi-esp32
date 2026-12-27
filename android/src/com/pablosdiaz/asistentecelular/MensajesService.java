package com.pablosdiaz.asistentecelular;

import android.app.Notification;
import android.os.Bundle;
import android.os.Parcelable;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/** Lee los mensajes que están sin leer en los avisos. No los guarda, no los borra ni responde. */
public class MensajesService extends NotificationListenerService {
    private static final int MAX_CHATS = 5;
    private static final int MAX_POR_CHAT = 5;
    private static final int MAX_TEXTO = 1800;

    static volatile MensajesService activo;

    @Override
    public void onListenerConnected() {
        activo = this;
    }

    @Override
    public void onListenerDisconnected() {
        activo = null;
    }

    static String leer() throws Servidor.Falla {
        MensajesService servicio = activo;
        StatusBarNotification[] avisos = null;
        try {
            if (servicio != null) avisos = servicio.getActiveNotifications();
        } catch (SecurityException e) {
            // Se quitó el permiso recién
        }
        if (avisos == null) {
            throw new Servidor.Falla("Falta el permiso para leer mensajes. Se activa en la "
                    + "aplicación Asistente Celular, en el botón de leer mensajes.");
        }
        Arrays.sort(avisos, (a, b) -> Long.compare(b.getPostTime(), a.getPostTime()));
        List<String> chats = new ArrayList<>();
        for (StatusBarNotification aviso : avisos) {
            String chat = describir(servicio, aviso);
            if (chat != null && !chats.contains(chat)) chats.add(chat);
            if (chats.size() == MAX_CHATS) break;
        }
        if (chats.isEmpty()) return "No hay mensajes sin leer en los avisos del celular.";
        return Textos.recortar(String.join("\n", chats), MAX_TEXTO);
    }

    /** null si el aviso no es de un mensaje. */
    private static String describir(MensajesService servicio, StatusBarNotification aviso) {
        Notification notificacion = aviso.getNotification();
        if ((notificacion.flags & Notification.FLAG_GROUP_SUMMARY) != 0) return null;
        Bundle extras = notificacion.extras;
        Parcelable[] mensajes = extras.getParcelableArray(Notification.EXTRA_MESSAGES);
        boolean conMensajes = mensajes != null && mensajes.length > 0;
        if (!conMensajes && !Notification.CATEGORY_MESSAGE.equals(notificacion.category)) {
            return null;
        }
        String quien = ControlService.texto(extras.getCharSequence(Notification.EXTRA_TITLE))
                .toString();
        List<String> textos = new ArrayList<>();
        if (conMensajes) {
            // Android los guarda del más viejo al más nuevo
            for (int i = mensajes.length - 1; i >= 0 && textos.size() < MAX_POR_CHAT; i--) {
                if (!(mensajes[i] instanceof Bundle)) continue;
                Bundle mensaje = (Bundle) mensajes[i];
                String texto = ControlService.texto(mensaje.getCharSequence("text")).toString();
                String autor = ControlService.texto(mensaje.getCharSequence("sender")).toString();
                if (texto.isEmpty()) continue;
                // En los grupos el título es el grupo
                boolean otro = !autor.isEmpty() && !quien.contains(autor);
                textos.add(otro ? autor + ": " + texto : texto);
            }
        }
        if (textos.isEmpty()) {
            CharSequence largo = extras.getCharSequence(Notification.EXTRA_BIG_TEXT);
            CharSequence corto = extras.getCharSequence(Notification.EXTRA_TEXT);
            String texto = ControlService.texto(largo != null ? largo : corto).toString();
            if (texto.isEmpty()) return null;
            textos.add(texto);
        }
        return "- " + ControlService.nombreDe(servicio, aviso.getPackageName()) + ", de " + quien
                + ", del más nuevo al más viejo: " + String.join(" | ", textos);
    }
}
