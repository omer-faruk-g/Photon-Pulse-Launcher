package com.photonpulse.bench;

import java.util.List;
import java.util.Locale;
import java.util.Map;

/** pplbench/1 JSON şeması (Minecraft'tan bağımsız, birim testli). tools/fpsgate/fpsgate.py bunu okur. */
public final class Report {
    private Report() {}

    public static final String SCHEMA = "pplbench/1";

    public static String json(Map<String, String> info, Map<String, String> settings, List<String[]> mods, String[] names,
                              double[] seconds, Stats[] segs, Stats total, String error) {
        StringBuilder b = new StringBuilder(4096);
        b.append("{\n  \"schema\": ").append(q(SCHEMA));
        for (Map.Entry<String, String> e : info.entrySet()) b.append(",\n  ").append(q(e.getKey())).append(": ").append(q(e.getValue()));
        b.append(",\n  \"seed\": ").append(Scene.SEED);
        if (error != null) b.append(",\n  \"error\": ").append(q(error));
        b.append(",\n  \"settings\": {");
        int i = 0;
        for (Map.Entry<String, String> e : settings.entrySet()) {
            b.append(i++ == 0 ? "" : ", ").append(q(e.getKey())).append(": ").append(q(e.getValue()));
        }
        b.append("},\n  \"mods\": [");
        i = 0;
        for (String[] m : mods) b.append(i++ == 0 ? "\n    " : ",\n    ").append("{\"id\": ").append(q(m[0])).append(", \"version\": ").append(q(m[1])).append('}');
        b.append(mods.isEmpty() ? "]" : "\n  ]");
        b.append(",\n  \"segments\": [");
        for (int s = 0; s < segs.length; s++) {
            b.append(s == 0 ? "\n    " : ",\n    ");
            stats(b.append("{\"name\": ").append(q(names[s])).append(", \"plannedSeconds\": ").append(num(seconds[s])).append(", "), segs[s]).append('}');
        }
        b.append(segs.length == 0 ? "]" : "\n  ]");
        b.append(",\n  \"total\": {");
        stats(b, total).append("}\n}\n");
        return b.toString();
    }

    private static StringBuilder stats(StringBuilder b, Stats s) {
        return b.append("\"frames\": ").append(s.frames)
                .append(", \"seconds\": ").append(num(s.seconds))
                .append(", \"avgFps\": ").append(num(s.avgFps))
                .append(", \"p50Ms\": ").append(num(s.p50Ms))
                .append(", \"p99Ms\": ").append(num(s.p99Ms))
                .append(", \"low1Fps\": ").append(num(s.low1Fps))
                .append(", \"low01Fps\": ").append(num(s.low01Fps));
    }

    static String num(double v) {
        if (Double.isNaN(v) || Double.isInfinite(v)) return "0";
        return String.format(Locale.ROOT, "%.3f", v);
    }

    static String q(String s) {
        if (s == null) return "null";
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
                    if (c < 0x20) b.append(String.format(Locale.ROOT, "\\u%04x", (int) c));
                    else b.append(c);
                }
            }
        }
        return b.append('"').toString();
    }
}
