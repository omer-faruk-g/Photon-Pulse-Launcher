package com.hybridengine.core;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Locale;

/** Analiz ve benchmark dosyaları için küçük JSON yazıcı (bağımlılık yok). */
final class Json {
    private Json() {}

    static String q(String s) {
        StringBuilder b = new StringBuilder(s.length() + 2).append('"');
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            switch (c) {
                case '"' -> b.append("\\\"");
                case '\\' -> b.append("\\\\");
                case '\n' -> b.append("\\n");
                case '\r' -> b.append("\\r");
                case '\t' -> b.append("\\t");
                default -> {
                    if (c < 0x20) b.append(String.format("\\u%04x", (int) c));
                    else b.append(c);
                }
            }
        }
        return b.append('"').toString();
    }

    static String num(double v) {
        return Double.isFinite(v) ? String.format(Locale.ROOT, "%.3f", v) : "0";
    }

    /** v5.1: iki ondalık (kare süresi serisi; dosya küçük kalsın). */
    static String num2(double v) {
        return Double.isFinite(v) ? String.format(Locale.ROOT, "%.2f", v) : "0";
    }

    /** Kendi yazdığımız düz JSON'dan bir dizi alanı okur ("key":"..."); yoksa "". */
    static String field(String json, String key) {
        int i = json.indexOf("\"" + key + "\":\"");
        if (i < 0) return "";
        StringBuilder out = new StringBuilder();
        readString(json, i + key.length() + 3, out);
        return out.toString();
    }

    /** "key":["a","b"] dizisini okur; yoksa boş liste. */
    static java.util.List<String> strings(String json, String key) {
        java.util.List<String> l = new java.util.ArrayList<>();
        int i = json.indexOf("\"" + key + "\":[");
        if (i < 0) return l;
        i += key.length() + 4;
        while (i < json.length() && json.charAt(i) == '"') {
            StringBuilder out = new StringBuilder();
            i = readString(json, i, out);
            l.add(out.toString());
            if (i < json.length() && json.charAt(i) == ',') i++;
        }
        return l;
    }

    // json.charAt(i) == '"': dizinin sonundan sonraki konumu döndürür.
    private static int readString(String json, int i, StringBuilder out) {
        int n = json.length();
        for (i++; i < n; i++) {
            char c = json.charAt(i);
            if (c == '"') return i + 1;
            if (c == '\\' && i + 1 < n) {
                char e = json.charAt(++i);
                switch (e) {
                    case 'n' -> out.append('\n');
                    case 't' -> out.append('\t');
                    case 'r' -> out.append('\r');
                    case 'u' -> {
                        if (i + 4 < n) {
                            out.append((char) Integer.parseInt(json.substring(i + 1, i + 5), 16));
                            i += 4;
                        }
                    }
                    default -> out.append(e);
                }
            } else {
                out.append(c);
            }
        }
        return n;
    }

    /** Geçici dosya + taşıma: launcher yarım dosya görmez. */
    static boolean write(Path p, String text) {
        try {
            Files.createDirectories(p.getParent());
            Path tmp = p.resolveSibling(p.getFileName() + ".tmp");
            Files.writeString(tmp, text, StandardCharsets.UTF_8);
            Files.move(tmp, p, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            return true;
        } catch (IOException | RuntimeException e) {
            try {
                Files.writeString(p, text, StandardCharsets.UTF_8);
                return true;
            } catch (IOException e2) {
                return false;
            }
        }
    }
}
