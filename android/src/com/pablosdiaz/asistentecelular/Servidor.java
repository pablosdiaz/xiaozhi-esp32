package com.pablosdiaz.asistentecelular;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;

/**
 * Servidor HTTP mínimo para el asistente. Solo atiende dos direcciones: GET /desafio y
 * POST /orden. Sin la clave no se obtiene ningún dato del celular ni se puede hacer nada.
 */
final class Servidor {
    static final int PUERTO = 7345;
    private static final int ESPERA_MS = 4000;
    private static final int MAX_CABECERA = 4096;
    private static final int MAX_PEDIDO = 4096;

    interface Acciones {
        /** Devuelve el texto para el asistente. */
        String hacer(String accion, String dato) throws Falla;
    }

    /** Un problema que el asistente tiene que contarle al usuario. */
    static final class Falla extends Exception {
        Falla(String mensaje) {
            super(mensaje);
        }
    }

    private final Canal canal;
    private final Acciones acciones;
    private final ServerSocket socket;

    Servidor(Canal canal, Acciones acciones, int puerto) throws IOException {
        this.canal = canal;
        this.acciones = acciones;
        socket = new ServerSocket();
        socket.setReuseAddress(true);
        socket.bind(new InetSocketAddress(puerto), 8);
        // Un pedido por vez: el asistente nunca manda dos juntos.
        Thread hilo = new Thread(this::atender, "asistente");
        hilo.setDaemon(true);
        hilo.start();
    }

    void cerrar() {
        try {
            socket.close();
        } catch (IOException ignorada) {
            // Ya estaba cerrado
        }
    }

    private void atender() {
        while (!socket.isClosed()) {
            try (Socket cliente = socket.accept()) {
                cliente.setSoTimeout(ESPERA_MS);
                responder(cliente);
            } catch (IOException | RuntimeException e) {
                // Un pedido mal hecho no tiene que frenar a los siguientes
            }
        }
    }

    private void responder(Socket cliente) throws IOException {
        InputStream entrada = cliente.getInputStream();
        long limite = System.nanoTime() + ESPERA_MS * 1_000_000L;
        String[] cabecera = leerCabecera(entrada, limite).split("\r\n");
        OutputStream salida = cliente.getOutputStream();

        if (cabecera[0].startsWith("GET /desafio ")) {
            enviar(salida, "200 OK", canal.nuevoDesafio().getBytes(StandardCharsets.US_ASCII));
            return;
        }
        if (!cabecera[0].startsWith("POST /orden ")) {
            enviar(salida, "404 Not Found", new byte[0]);
            return;
        }
        int largo = 0;
        for (String linea : cabecera) {
            if (linea.regionMatches(true, 0, "Content-Length:", 0, 15)) {
                largo = Integer.parseInt(linea.substring(15).trim());
            }
        }
        if (largo <= 0 || largo > MAX_PEDIDO) {
            enviar(salida, "400 Bad Request", new byte[0]);
            return;
        }
        byte[] cuerpo = new byte[largo];
        for (int leidos = 0; leidos < largo; ) {
            int cantidad = entrada.read(cuerpo, leidos, largo - leidos);
            if (cantidad < 0 || System.nanoTime() > limite) throw new IOException("incompleto");
            leidos += cantidad;
        }
        Canal.Pedido pedido = canal.abrir(cuerpo);
        if (pedido == null) {
            enviar(salida, "403 Forbidden", new byte[0]);
            return;
        }
        int corte = pedido.texto.indexOf('\n');
        String accion = corte < 0 ? pedido.texto : pedido.texto.substring(0, corte);
        String dato = corte < 0 ? "" : pedido.texto.substring(corte + 1);
        String respuesta;
        try {
            respuesta = "ok\n" + acciones.hacer(accion, dato);
        } catch (Falla e) {
            respuesta = "error\n" + e.getMessage();
        } catch (RuntimeException e) {
            respuesta = "error\nLa aplicación del celular tuvo un problema.";
        }
        try {
            enviar(salida, "200 OK", canal.cerrarRespuesta(pedido.desafio, respuesta));
        } catch (GeneralSecurityException e) {
            enviar(salida, "500 Internal Server Error", new byte[0]);
        }
    }

    private static String leerCabecera(InputStream entrada, long limite) throws IOException {
        ByteArrayOutputStream datos = new ByteArrayOutputStream();
        int fin = 0;  // Cuántos caracteres de "\r\n\r\n" llegaron seguidos
        while (fin < 4) {
            int b = entrada.read();
            if (b < 0 || datos.size() >= MAX_CABECERA || System.nanoTime() > limite) {
                throw new IOException("cabecera");
            }
            datos.write(b);
            fin = b == "\r\n\r\n".charAt(fin) ? fin + 1 : (b == '\r' ? 1 : 0);
        }
        return new String(datos.toByteArray(), StandardCharsets.ISO_8859_1);
    }

    private static void enviar(OutputStream salida, String estado, byte[] cuerpo)
            throws IOException {
        String cabecera = "HTTP/1.1 " + estado + "\r\nContent-Type: application/octet-stream\r\n"
                + "Content-Length: " + cuerpo.length + "\r\nConnection: close\r\n\r\n";
        salida.write(cabecera.getBytes(StandardCharsets.US_ASCII));
        salida.write(cuerpo);
        salida.flush();
    }
}
