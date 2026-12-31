package com.pablosdiaz.asistentecelular;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Muestra qué falta activar y recibe la clave desde la página del asistente. */
public class MainActivity extends Activity {
    private TextView estado;
    private Button desvincular;

    @Override
    protected void onCreate(Bundle guardado) {
        super.onCreate(guardado);
        LinearLayout columna = new LinearLayout(this);
        columna.setOrientation(LinearLayout.VERTICAL);
        int margen = Math.round(20 * getResources().getDisplayMetrics().density);
        columna.setPadding(margen, margen, margen, margen);

        estado = new TextView(this);
        estado.setTextSize(20);
        estado.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        columna.addView(estado);
        boton(columna, "1. Permitir leer la pantalla y abrir aplicaciones",
                v -> startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        boton(columna, "2. Permitir leer mensajes",
                v -> startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)));
        boton(columna, "3. Permitir buscar contactos, para escribir por WhatsApp",
                v -> requestPermissions(new String[] {Manifest.permission.READ_CONTACTS}, 1));
        boton(columna, "4. Permitir llamar por teléfono",
                v -> requestPermissions(new String[] {Manifest.permission.CALL_PHONE}, 2));
        boton(columna, "Si Android no deja activarlos: abrir los datos de la aplicación",
                v -> startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.fromParts("package", getPackageName(), null))));
        desvincular = boton(columna, "Desvincular el asistente", v -> {
            Ajustes.guardar(this, null);
            actualizar();
        });
        ScrollView pagina = new ScrollView(this);
        pagina.addView(columna);
        setContentView(pagina);
        if (guardado == null) vincular(getIntent());
    }

    private Button boton(LinearLayout columna, String texto, View.OnClickListener accion) {
        Button boton = new Button(this);
        boton.setText(texto);
        boton.setTextSize(20);
        boton.setAllCaps(false);
        boton.setOnClickListener(accion);
        columna.addView(boton);
        return boton;
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        vincular(intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        actualizar();
    }

    /** Cualquier página puede abrir este enlace, así que siempre se le pregunta al usuario. */
    private void vincular(Intent intent) {
        Uri enlace = intent.getData();
        if (enlace == null || !"asistente".equals(enlace.getScheme())) return;
        String clave = enlace.getQueryParameter("clave");
        if (!Canal.esClave(clave)) return;
        new AlertDialog.Builder(this)
                .setTitle("¿Vincular con el asistente?")
                .setMessage("Va a poder abrir aplicaciones, leer la pantalla y los mensajes de "
                        + "este celular, y mandar los WhatsApp y hacer las llamadas que le pidas. Ese "
                        + "texto pasa por el "
                        + "servicio de inteligencia artificial del asistente. Aceptá solo si recién le dijiste «vincular celular».")
                .setPositiveButton("Vincular", (d, b) -> {
                    Ajustes.guardar(this, clave);
                    actualizar();
                })
                .setNegativeButton("Cancelar", null)
                .show();
    }

    @Override
    public void onRequestPermissionsResult(int pedido, String[] permisos, int[] resultados) {
        actualizar();
    }

    private boolean permiso(String permiso) {
        return checkSelfPermission(permiso) == PackageManager.PERMISSION_GRANTED;
    }

    private void actualizar() {
        boolean vinculado = Ajustes.clave(this) != null;
        ControlService control = ControlService.activo;
        String texto = "Pantalla y aplicaciones: " + (control != null ? "activado" : "falta activar")
                + "\nMensajes: " + (MensajesService.activo != null ? "activado" : "falta activar")
                + "\nContactos: " + (permiso(Manifest.permission.READ_CONTACTS) ? "activado"
                                                                                 : "falta activar")
                + "\nLlamadas: " + (permiso(Manifest.permission.CALL_PHONE) ? "activado"
                                                                             : "falta activar")
                + "\nAsistente: " + (vinculado ? "vinculado"
                        : "sin vincular. Decile «vincular celular»");
        if (vinculado && control != null && !control.escuchando()) {
            texto += "\nNo se pudo abrir la conexión. Reiniciá el celular.";
        }
        estado.setText(texto);
        desvincular.setVisibility(vinculado ? View.VISIBLE : View.GONE);
    }
}
