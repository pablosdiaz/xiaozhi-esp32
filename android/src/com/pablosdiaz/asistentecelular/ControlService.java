package com.pablosdiaz.asistentecelular;

import android.accessibilityservice.AccessibilityService;
import android.app.KeyguardManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/** Lee la pantalla y abre aplicaciones cuando lo pide el asistente vinculado. */
public class ControlService extends AccessibilityService implements Servidor.Acciones {
    private static final int MAX_TEXTO = 1800;
    private static final int MAX_NODOS = 3000;
    private static final long ESPERA_APP_MS = 3000;

    static volatile ControlService activo;

    private Servidor servidor;

    @Override
    protected void onServiceConnected() {
        activo = this;
        reiniciar();
    }

    @Override
    public void onDestroy() {
        activo = null;
        if (servidor != null) servidor.cerrar();
        super.onDestroy();
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent evento) {}

    @Override
    public void onInterrupt() {}

    /** Sin un asistente vinculado no se abre ningún puerto. */
    synchronized void reiniciar() {
        if (servidor != null) servidor.cerrar();
        servidor = null;
        String clave = Ajustes.clave(this);
        if (clave == null) return;
        try {
            servidor = new Servidor(new Canal(clave), this, Servidor.PUERTO);
        } catch (IOException e) {
            Log.e("AsistenteCelular", "No se pudo abrir el puerto", e);
        }
    }

    synchronized boolean escuchando() {
        return servidor != null;
    }

    @Override
    public String hacer(String accion, String dato) throws Servidor.Falla {
        switch (accion) {
            case "estado":
                return "Vinculado";
            case "abrir":
                return abrir(dato);
            case "pantalla":
                return leerPantalla();
            case "mensajes":
                return MensajesService.leer("whatsapp".equals(dato));
            case "whatsapp":
                return WhatsApp.enviar(this, dato);
            case "llamar":
                return WhatsApp.llamar(this, dato);
            case "telefono":
                return Telefono.llamar(this, dato);
            default:
                throw new Servidor.Falla(
                        "La aplicación del celular no conoce ese pedido: hay que actualizarla.");
        }
    }

    void exigirDesbloqueado() throws Servidor.Falla {
        boolean encendida = getSystemService(PowerManager.class).isInteractive();
        if (!encendida || getSystemService(KeyguardManager.class).isKeyguardLocked()) {
            throw new Servidor.Falla(
                    "El celular está bloqueado o con la pantalla apagada. El usuario tiene que "
                            + "desbloquearlo primero.");
        }
    }

    private String abrir(String pedido) throws Servidor.Falla {
        exigirDesbloqueado();
        PackageManager paquetes = getPackageManager();
        Intent inicio = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> apps = paquetes.queryIntentActivities(inicio, 0);
        List<String> nombres = new ArrayList<>();
        for (ResolveInfo app : apps) nombres.add(app.loadLabel(paquetes).toString());

        List<Integer> hallados = Textos.buscar(nombres, pedido);
        if (hallados.isEmpty()) {
            throw new Servidor.Falla("No hay ninguna aplicación llamada " + pedido + ".");
        }
        if (hallados.size() > 1) {
            StringBuilder lista = new StringBuilder("Hay varias, preguntá cuál: ");
            for (int i = 0; i < hallados.size() && i < 6; i++) {
                lista.append(i == 0 ? "" : ", ").append(nombres.get(hallados.get(i)));
            }
            throw new Servidor.Falla(lista + ".");
        }
        int elegida = hallados.get(0);
        ResolveInfo app = apps.get(elegida);
        String paquete = app.activityInfo.packageName;
        startActivity(new Intent(inicio)
                .setComponent(new ComponentName(paquete, app.activityInfo.name))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                        | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED));

        // Solo se confirma lo que de verdad quedó en pantalla
        long limite = SystemClock.uptimeMillis() + ESPERA_APP_MS;
        while (SystemClock.uptimeMillis() < limite) {
            SystemClock.sleep(150);
            AccessibilityNodeInfo raiz = getRootInActiveWindow();
            if (raiz != null && paquete.contentEquals(texto(raiz.getPackageName()))) {
                return "Se abrió " + nombres.get(elegida) + ".";
            }
        }
        throw new Servidor.Falla("Se pidió abrir " + nombres.get(elegida)
                + ", pero no se pudo confirmar que esté en pantalla.");
    }

    private String leerPantalla() throws Servidor.Falla {
        exigirDesbloqueado();
        AccessibilityNodeInfo raiz = getRootInActiveWindow();
        if (raiz == null) throw new Servidor.Falla("No se pudo leer la pantalla del celular.");
        List<String> lineas = new ArrayList<>();
        juntar(raiz, lineas, new int[] {MAX_NODOS});
        String app = nombreDe(this, texto(raiz.getPackageName()).toString());
        if (lineas.isEmpty()) {
            return "Aplicación: " + app + ". No hay texto que se pueda leer; puede ser una imagen.";
        }
        return Textos.recortar("Aplicación: " + app + "\n" + String.join("\n", lineas), MAX_TEXTO);
    }

    private static void juntar(AccessibilityNodeInfo nodo, List<String> lineas, int[] quedan) {
        if (nodo == null || quedan[0]-- <= 0 || !nodo.isVisibleToUser()) return;
        String linea;
        if (nodo.isPassword()) {
            linea = "(campo de contraseña)";  // Nunca sale del celular
        } else {
            linea = texto(nodo.getText()).toString().trim();
            if (linea.isEmpty()) linea = texto(nodo.getContentDescription()).toString().trim();
        }
        if (!linea.isEmpty() && (lineas.isEmpty() || !lineas.get(lineas.size() - 1).equals(linea))) {
            lineas.add(linea);
        }
        for (int i = 0; i < nodo.getChildCount(); i++) juntar(nodo.getChild(i), lineas, quedan);
    }

    static CharSequence texto(CharSequence valor) {
        return valor == null ? "" : valor;
    }

    static String nombreDe(Context contexto, String paquete) {
        PackageManager paquetes = contexto.getPackageManager();
        try {
            return paquetes.getApplicationLabel(paquetes.getApplicationInfo(paquete, 0)).toString();
        } catch (PackageManager.NameNotFoundException e) {
            return "desconocida";
        }
    }
}
