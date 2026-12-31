package com.pablosdiaz.asistentecelular;

import java.io.UnsupportedEncodingException;
import java.net.URLEncoder;
import java.text.Normalizer;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Funciones de texto sin dependencias de Android, para poder probarlas en la computadora. */
final class Textos {
    private Textos() {}

    /** Minúsculas, sin acentos, espacios ni signos: el reconocimiento de voz varía. */
    static String normalizar(String texto) {
        return Normalizer.normalize(texto, Normalizer.Form.NFD)
                .replaceAll("\\p{M}", "")
                .toLowerCase(Locale.ROOT)
                .replaceAll("[^\\p{L}\\p{N}]", "");
    }

    /** Posiciones de los nombres que mejor coinciden: iguales, si no, los que empiezan así, etc. */
    static List<Integer> buscar(List<String> nombres, String pedido) {
        String buscado = normalizar(pedido);
        List<Integer> iguales = new ArrayList<>();
        List<Integer> empiezan = new ArrayList<>();
        List<Integer> contienen = new ArrayList<>();
        if (buscado.isEmpty()) return iguales;
        for (int i = 0; i < nombres.size(); i++) {
            String nombre = normalizar(nombres.get(i));
            if (nombre.equals(buscado)) iguales.add(i);
            else if (nombre.startsWith(buscado)) empiezan.add(i);
            else if (buscado.length() >= 3 && nombre.contains(buscado)) contienen.add(i);
        }
        if (!iguales.isEmpty()) return iguales;
        return empiezan.isEmpty() ? contienen : empiezan;
    }

    /** El número de "5493816616983@s.whatsapp.net", o null si no es de una persona. */
    static String numeroDeWhatsApp(String dato) {
        if (dato == null) return null;
        int arroba = dato.indexOf('@');
        if (arroba < 0 || !dato.substring(arroba).equals("@s.whatsapp.net")) return null;
        String numero = dato.substring(0, arroba);
        return numero.matches("[0-9]{8,15}") ? numero : null;
    }

    static String enlaceWhatsApp(String numero, String texto) {
        String codificado;
        try {
            // URLEncoder pone + en los espacios, que WhatsApp mostraría tal cual
            codificado = URLEncoder.encode(texto, "UTF-8").replace("+", "%20");
        } catch (UnsupportedEncodingException e) {
            throw new IllegalStateException(e);  // UTF-8 siempre existe
        }
        return "https://api.whatsapp.com/send?phone=" + numero + "&text=" + codificado;
    }

    /**
     * El número dictado, solo con cifras y un + adelante si lo tenía, o null si no parece un
     * teléfono. Acepta espacios, guiones, puntos y paréntesis.
     */
    static String numeroDeTelefono(String dictado) {
        if (dictado == null) return null;
        String limpio = dictado.trim().replaceAll("[\\s\\-.()]", "");
        String cifras = limpio.startsWith("+") ? limpio.substring(1) : limpio;
        if (!cifras.matches("[0-9]{3,15}")) return null;
        return limpio;
    }

    /** Si dos números de la agenda son el mismo, aunque uno tenga el código del país. */
    static boolean mismoTelefono(String a, String b) {
        String x = a.replace("+", "");
        String y = b.replace("+", "");
        int largo = Math.min(Math.min(x.length(), y.length()), 8);
        return x.endsWith(y.substring(y.length() - largo)) && largo >= 6;
    }

    /** "3816616983" como "3 8 1 6 6 1 6 9 8 3", para que se lea cifra por cifra. */
    static String cifras(String numero) {
        StringBuilder dicho = new StringBuilder();
        for (char c : numero.toCharArray()) {
            if (dicho.length() > 0) dicho.append(' ');
            dicho.append(c == '+' ? "más" : String.valueOf(c));
        }
        return dicho.toString();
    }

    /** Los últimos 4 números, para distinguir dos contactos con el mismo nombre. */
    static String finalDe(String numero) {
        return numero.length() <= 4 ? numero : numero.substring(numero.length() - 4);
    }

    /** Si el texto del cuadro de WhatsApp es el que se dictó, sin contar espacios de más. */
    static boolean mismo(String escrito, String texto) {
        return espacios(escrito).equals(espacios(texto));
    }

    private static String espacios(String texto) {
        return texto.trim().replaceAll("\\s+", " ");
    }

    static String recortar(String texto, int maximo) {
        if (texto.length() <= maximo) return texto;
        int fin = Character.isHighSurrogate(texto.charAt(maximo - 1)) ? maximo - 1 : maximo;
        return texto.substring(0, fin) + "… (sigue)";
    }
}
