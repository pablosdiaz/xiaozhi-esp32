package com.pablosdiaz.asistentecelular;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.RemoteInput;
import android.content.Intent;
import android.os.Bundle;
import android.os.Parcelable;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Lee los mensajes que están sin leer en los avisos y responde los de WhatsApp cuando el usuario lo
 * pide. No los guarda ni los borra.
 */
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

    private static StatusBarNotification[] avisos(MensajesService servicio)
            throws Servidor.Falla {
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
        return avisos;
    }

    static String leer(boolean soloWhatsApp) throws Servidor.Falla {
        MensajesService servicio = activo;
        StatusBarNotification[] avisos = avisos(servicio);
        Arrays.sort(avisos, (a, b) -> Long.compare(b.getPostTime(), a.getPostTime()));
        List<String> chats = new ArrayList<>();
        for (StatusBarNotification aviso : avisos) {
            if (soloWhatsApp && !WhatsApp.esWhatsApp(aviso.getPackageName())) continue;
            String chat = describir(servicio, aviso);
            if (chat != null && !chats.contains(chat)) chats.add(chat);
            if (chats.size() == MAX_CHATS) break;
        }
        if (chats.isEmpty()) {
            return soloWhatsApp ? "No hay mensajes de WhatsApp sin leer."
                                : "No hay mensajes sin leer en los avisos del celular.";
        }
        return Textos.recortar(String.join("\n", chats), MAX_TEXTO);
    }

    /**
     * Responde desde el aviso de WhatsApp de ese chat, si hay uno solo que coincida. Devuelve null
     * si no hay ninguno, para que se escriba desde el chat.
     */
    static String responder(String para, String texto) throws Servidor.Falla {
        MensajesService servicio = activo;
        if (servicio == null) return null;
        List<String> chats = new ArrayList<>();
        List<Notification.Action> respuestas = new ArrayList<>();
        for (StatusBarNotification aviso : avisos(servicio)) {
            Notification notificacion = aviso.getNotification();
            if (!WhatsApp.esWhatsApp(aviso.getPackageName())
                    || (notificacion.flags & Notification.FLAG_GROUP_SUMMARY) != 0) {
                continue;
            }
            Notification.Action respuesta = accionDeResponder(notificacion);
            if (respuesta == null) continue;
            Bundle extras = notificacion.extras;
            CharSequence grupo = extras.getCharSequence(Notification.EXTRA_CONVERSATION_TITLE);
            String chat = ControlService.texto(grupo != null ? grupo
                    : extras.getCharSequence(Notification.EXTRA_TITLE)).toString();
            if (chat.isEmpty() || chats.contains(chat)) continue;
            chats.add(chat);
            respuestas.add(respuesta);
        }
        List<Integer> hallados = Textos.buscar(chats, para);
        if (hallados.size() != 1) return null;
        Notification.Action respuesta = respuestas.get(hallados.get(0));
        Bundle resultado = new Bundle();
        for (RemoteInput entrada : respuesta.getRemoteInputs()) {
            resultado.putCharSequence(entrada.getResultKey(), texto);
        }
        Intent datos = new Intent();
        RemoteInput.addResultsToIntent(respuesta.getRemoteInputs(), datos, resultado);
        try {
            respuesta.actionIntent.send(servicio, 0, datos);
        } catch (PendingIntent.CanceledException e) {
            return null;  // El aviso ya no está: se escribe desde el chat
        }
        return "Respondido por WhatsApp a " + chats.get(hallados.get(0)) + ".";
    }

    private static Notification.Action accionDeResponder(Notification notificacion) {
        if (notificacion.actions == null) return null;
        for (Notification.Action accion : notificacion.actions) {
            RemoteInput[] entradas = accion.getRemoteInputs();
            if (entradas != null && entradas.length > 0 && accion.actionIntent != null) {
                return accion;
            }
        }
        return null;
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
