package com.pablosdiaz.asistentecelular;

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

    static String recortar(String texto, int maximo) {
        if (texto.length() <= maximo) return texto;
        int fin = Character.isHighSurrogate(texto.charAt(maximo - 1)) ? maximo - 1 : maximo;
        return texto.substring(0, fin) + "… (sigue)";
    }
}
