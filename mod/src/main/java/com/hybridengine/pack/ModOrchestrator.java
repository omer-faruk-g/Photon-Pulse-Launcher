package com.hybridengine.pack;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Predicate;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Modpack config kuralları: diğer modların ayarlarını motorumuzla çakışmayacak hâle getirir.
 * Config'ler tam kilitli olduğu için kurallar içe aktarmada (tools/import_modpack.ps1 → {@link #main}) paket kopyasına
 * yazılır; oyunda yalnızca {@link #audit} çalışır (dosya yazmaz). Minecraft sınıflarına bağımlı değil.
 */
public final class ModOrchestrator {
    private ModOrchestrator() {}

    private enum Kind { JSON, PROPS, TOML }

    private record Rule(String file, Kind kind, String key, String value, String why) {}

    // Her zaman geçerli kurallar.
    private static final Rule[] RULES = {
            new Rule("cullleaves.json", Kind.JSON, "enabled", "false",
                    "MoreCulling yaprak elemesiyle cift is; jar midnightlib icin kalir"),
            new Rule("sodium-options.json", Kind.JSON, "use_entity_culling", "true",
                    "Sodium'un section gorunurluk tabanli entity elemesi AVX2 frustum'u tamamlar"),
            new Rule("sodium-options.json", Kind.JSON, "use_fog_occlusion", "true", "sis arkasi section elemesi"),
            new Rule("sodium-options.json", Kind.JSON, "use_block_face_culling", "true", "yuz eleme"),
            new Rule("sodium-options.json", Kind.JSON, "animate_only_visible_textures", "true",
                    "gorunmeyen animasyonlu doku guncellenmez"),
    };

    // Entity Hi-Z occlusion (6.1 yalnızca terrain kapsıyor) gelene dek uygulanmaz: EntityCulling'in tek karşılığı o.
    private static final Rule[] ENTITY_HIZ_RULES = {
            new Rule("entityculling.json", Kind.JSON, "skipEntityCulling", "true", "entity occlusion Hi-Z'de"),
            new Rule("entityculling.json", Kind.JSON, "skipBlockEntityCulling", "true", "block entity occlusion Hi-Z'de"),
            new Rule("entityculling.json", Kind.JSON, "tickCulling", "false", "raycast sonucu olmadan tick eleme anlamsiz"),
    };

    /** İçe aktarma: {@code java -cp <classes> com.hybridengine.pack.ModOrchestrator <bundled_modpack> [--entity-hiz]} */
    public static void main(String[] args) throws IOException {
        if (args.length < 1) {
            System.err.println("kullanim: ModOrchestrator <paket klasoru> [--entity-hiz]");
            System.exit(2);
        }
        boolean entityHiZ = args.length > 1 && "--entity-hiz".equals(args[1]);
        List<String> log = new ArrayList<>();
        int changed = apply(Path.of(args[0]).resolve("config"), entityHiZ, log);
        log.forEach(System.out::println);
        System.out.println("ModOrchestrator: " + changed + " anahtar degisti");
    }

    /** Kuralları dosyalara yazar; değişen anahtar sayısını döndürür. Dosyası olmayan kural atlanır. */
    public static int apply(Path configDir, boolean entityHiZ, List<String> log) throws IOException {
        int n = 0;
        for (Rule r : rules(entityHiZ)) {
            Path f = configDir.resolve(r.file);
            if (!Files.isRegularFile(f)) {
                log.add("atlandi (dosya yok): " + r.file);
                continue;
            }
            String text = Files.readString(f, StandardCharsets.UTF_8);
            String cur = read(text, r);
            if (cur == null) {
                log.add("UYARI anahtar yok: " + r.file + " " + r.key);
                continue;
            }
            if (cur.equals(r.value)) continue;
            Files.writeString(f, write(text, r), StandardCharsets.UTF_8);
            log.add(r.file + " " + r.key + ": " + cur + " -> " + r.value + " (" + r.why + ")");
            n++;
        }
        return n;
    }

    /** Oyunda: kuralları okur, sapmaları ve mod örtüşmelerini log satırı olarak döndürür (yazmaz). */
    public static List<String> audit(Path configDir, Predicate<String> loaded) {
        List<String> out = new ArrayList<>();
        int ok = 0, bad = 0;
        for (Rule r : RULES) {
            Path f = configDir.resolve(r.file);
            if (!Files.isRegularFile(f)) continue;
            try {
                String cur = read(Files.readString(f, StandardCharsets.UTF_8), r);
                if (r.value.equals(cur)) ok++;
                else {
                    bad++;
                    out.add("Kural sapmasi: " + r.file + " " + r.key + "=" + cur + " (beklenen " + r.value + ")");
                }
            } catch (IOException e) {
                out.add("Okunamadi: " + r.file + " (" + e.getMessage() + ")");
            }
        }
        out.add("ModOrchestrator: " + ok + " kural tutuyor, " + bad + " sapma");
        if (loaded.test("entityculling"))
            out.add("EntityCulling acik: entity occlusion onda (AVX2 frustum + 6.1 terrain Hi-Z ile tamamlayici)");
        if (loaded.test("moreculling") || loaded.test("cullleaves"))
            out.add("Yaprak eleme MoreCulling'de; HybridEngine LeavesBlockMixin kapali");
        if (loaded.test("sodium-extra") || loaded.test("reeses-sodium-options"))
            out.add("sodium-extra / Reese's yuklu (0.6 icin yazilmis; Sodium 0.7.3 ile calistigi logdan izlenmeli)");
        return out;
    }

    private static Rule[] rules(boolean entityHiZ) {
        if (!entityHiZ) return RULES;
        Rule[] all = new Rule[RULES.length + ENTITY_HIZ_RULES.length];
        System.arraycopy(RULES, 0, all, 0, RULES.length);
        System.arraycopy(ENTITY_HIZ_RULES, 0, all, RULES.length, ENTITY_HIZ_RULES.length);
        return all;
    }

    // JSON: "key": değer | properties: key=değer / key: değer | TOML: key = değer (yalnızca basit skaler değerler).
    private static Pattern pattern(Rule r) {
        String k = Pattern.quote(r.key);
        return switch (r.kind) {
            case JSON -> Pattern.compile("(\"" + k + "\"\\s*:\\s*)(\"[^\"]*\"|[^,\\s}]+)");
            case PROPS -> Pattern.compile("(?m)^(\\s*" + k + "\\s*[=:]\\s*)(.*?)\\s*$");
            case TOML -> Pattern.compile("(?m)^(\\s*" + k + "\\s*=\\s*)(.*?)\\s*$");
        };
    }

    private static String read(String text, Rule r) {
        Matcher m = pattern(r).matcher(text);
        return m.find() ? m.group(2) : null;
    }

    private static String write(String text, Rule r) {
        Matcher m = pattern(r).matcher(text);
        if (!m.find()) return text;
        return text.substring(0, m.start(2)) + r.value + text.substring(m.end(2));
    }
}
