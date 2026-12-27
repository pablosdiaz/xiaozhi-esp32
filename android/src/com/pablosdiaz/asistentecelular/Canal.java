package com.pablosdiaz.asistentecelular;

import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.Map;

import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/**
 * Cifra lo que se habla con el asistente (AES-128-GCM). Tiene que coincidir con phone_crypto.h.
 * Cada desafío sirve una sola vez, para que nadie pueda repetir un pedido grabado de la red.
 */
final class Canal {
    private static final int IV = 12;
    private static final int MARCA_BITS = 128;
    private static final int MAX_DESAFIOS = 8;
    private static final long VIGENCIA_NS = 15_000_000_000L;

    private final SecretKeySpec clave;
    private final SecureRandom azar = new SecureRandom();
    private final Map<String, Long> desafios = new LinkedHashMap<>();

    Canal(String claveHex) {
        clave = new SecretKeySpec(deHex(claveHex), "AES");
    }

    static boolean esClave(String texto) {
        return texto != null && texto.matches("[0-9a-f]{32}");
    }

    synchronized String nuevoDesafio() {
        byte[] bytes = new byte[16];
        azar.nextBytes(bytes);
        StringBuilder texto = new StringBuilder();
        for (byte b : bytes) texto.append(String.format("%02x", b & 0xff));
        if (desafios.size() >= MAX_DESAFIOS) {
            desafios.remove(desafios.keySet().iterator().next());
        }
        desafios.put(texto.toString(), System.nanoTime());
        return texto.toString();
    }

    /** Un pedido auténtico y el desafío con el que hay que cifrar la respuesta. */
    static final class Pedido {
        final String texto;
        final String desafio;

        Pedido(String texto, String desafio) {
            this.texto = texto;
            this.desafio = desafio;
        }
    }

    /** Devuelve null si el pedido no viene del asistente vinculado, es viejo o está repetido. */
    synchronized Pedido abrir(byte[] datos) {
        desafios.values().removeIf(creado -> System.nanoTime() - creado > VIGENCIA_NS);
        for (String desafio : desafios.keySet()) {
            byte[] texto = descifrar("orden" + desafio, datos);
            if (texto != null) {
                desafios.remove(desafio);
                return new Pedido(new String(texto, StandardCharsets.UTF_8), desafio);
            }
        }
        return null;
    }

    byte[] cerrarRespuesta(String desafio, String texto) throws GeneralSecurityException {
        byte[] iv = new byte[IV];
        azar.nextBytes(iv);
        Cipher cifrador = Cipher.getInstance("AES/GCM/NoPadding");
        cifrador.init(Cipher.ENCRYPT_MODE, clave, new GCMParameterSpec(MARCA_BITS, iv));
        cifrador.updateAAD(("respuesta" + desafio).getBytes(StandardCharsets.UTF_8));
        byte[] cifrado = cifrador.doFinal(texto.getBytes(StandardCharsets.UTF_8));
        byte[] salida = Arrays.copyOf(iv, IV + cifrado.length);
        System.arraycopy(cifrado, 0, salida, IV, cifrado.length);
        return salida;
    }

    private byte[] descifrar(String contexto, byte[] datos) {
        if (datos.length < IV + MARCA_BITS / 8) return null;
        try {
            Cipher cifrador = Cipher.getInstance("AES/GCM/NoPadding");
            cifrador.init(Cipher.DECRYPT_MODE, clave, new GCMParameterSpec(MARCA_BITS, datos, 0, IV));
            cifrador.updateAAD(contexto.getBytes(StandardCharsets.UTF_8));
            return cifrador.doFinal(datos, IV, datos.length - IV);
        } catch (GeneralSecurityException e) {
            return null;
        }
    }

    private static byte[] deHex(String texto) {
        if (!esClave(texto)) throw new IllegalArgumentException("clave inválida");
        byte[] bytes = new byte[texto.length() / 2];
        for (int i = 0; i < bytes.length; i++) {
            bytes[i] = (byte) Integer.parseInt(texto.substring(2 * i, 2 * i + 2), 16);
        }
        return bytes;
    }
}
