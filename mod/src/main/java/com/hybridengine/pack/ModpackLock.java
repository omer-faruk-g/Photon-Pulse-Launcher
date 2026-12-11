package com.hybridengine.pack;

import java.io.InputStream;
import java.io.Reader;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.util.HashSet;
import java.util.HexFormat;
import java.util.Set;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;

import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.entrypoint.PreLaunchEntrypoint;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Kilitli modpack denetimi (TLauncher'dan doğrudan açılışlar için; asıl garanti HybridLauncher'ın başlatma öncesi
 * onarımı). Manifest: {@code <gameDir>/hybridengine/modpack/manifest.json}, kopyalar: {@code .../modpack/files/<path>}.
 * Config'ler bu açılışta düzelir; Fabric jar'ları preLaunch'tan önce yüklediği için jar onarımı bir sonraki açılışta
 * etkili olur (yüklü jar Windows'ta kilitliyse hiç yazılamaz). Yalnızca açılışta çalışır.
 */
public final class ModpackLock implements PreLaunchEntrypoint {
    private static final Logger LOG = LoggerFactory.getLogger("HybridEngine");

    private static volatile String status = "modpack yok";
    private static volatile boolean needsRestart;

    /** Action bar / HUD için kısa durum (ör. "kilitli 34/34"). */
    public static String status() {
        return status;
    }

    /** Jar düzeyinde değişiklik oldu ya da yapılamadı: oyun yeniden başlatılmalı. */
    public static boolean needsRestart() {
        return needsRestart;
    }

    @Override
    public void onPreLaunch() {
        Path game = FabricLoader.getInstance().getGameDir();
        Path pack = game.resolve("hybridengine").resolve("modpack");
        Path manifest = pack.resolve("manifest.json");
        if (!Files.isRegularFile(manifest)) {
            LOG.info("ModpackLock: manifest yok ({}), kilit kapali", manifest);
            return;
        }
        try {
            run(game, pack, manifest);
        } catch (Exception e) {
            status = "kilit HATASI";
            LOG.error("ModpackLock: manifest okunamadi", e);
        }
        for (String line : ModOrchestrator.audit(game.resolve("config"), FabricLoader.getInstance()::isModLoaded))
            LOG.info(line);
    }

    private static void run(Path game, Path pack, Path manifest) throws Exception {
        JsonObject root;
        try (Reader r = Files.newBufferedReader(manifest)) {
            root = JsonParser.parseReader(r).getAsJsonObject();
        }
        MessageDigest sha = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[1 << 16];
        Set<String> jars = new HashSet<>();
        int total = 0, ok = 0, fixedCfg = 0, fixedJar = 0, failed = 0;
        for (JsonElement el : root.getAsJsonArray("files")) {
            JsonObject f = el.getAsJsonObject();
            String rel = f.get("path").getAsString();
            String hash = f.get("sha256").getAsString();
            long size = f.get("size").getAsLong();
            boolean seed = f.has("seed") && f.get("seed").getAsBoolean();  // yalnızca eksikse geri yazılır
            boolean jar = rel.startsWith("mods/");
            if (jar) jars.add(rel.substring(5).toLowerCase());
            total++;
            Path dst = game.resolve(rel).normalize();
            if (!dst.startsWith(game)) {  // manifest oyun klasörü dışına yazdıramaz
                LOG.error("ModpackLock: gecersiz yol atlandi: {}", rel);
                failed++;
                continue;
            }
            if (Files.isRegularFile(dst)
                    && (seed || (Files.size(dst) == size && hash.equalsIgnoreCase(sha256(dst, sha, buf))))) {
                ok++;
                continue;
            }
            Path src = pack.resolve("files").resolve(rel);
            try {
                Files.createDirectories(dst.getParent());
                Files.copy(src, dst, StandardCopyOption.REPLACE_EXISTING);
                if (jar) fixedJar++;
                else fixedCfg++;
                LOG.warn("ModpackLock: onarildi {}", rel);
            } catch (Exception e) {
                failed++;
                if (jar) needsRestart = true;
                LOG.error("ModpackLock: onarilamadi {} ({})", rel, e.toString());
            }
        }
        int[] extra = disableExtraJars(game.resolve("mods"), jars);  // {taşınan, taşınamayan}
        failed += extra[1];
        if (fixedJar > 0 || extra[0] > 0 || extra[1] > 0) needsRestart = true;
        status = (failed == 0 && fixedJar == 0 && fixedCfg == 0 && extra[0] == 0)
                ? "kilitli " + ok + "/" + total
                : "onarim " + (fixedJar + fixedCfg + extra[0]) + " | hata " + failed + " | " + ok + "/" + total;
        LOG.info("ModpackLock {} | config onarim {} | jar onarim {} | fazla jar kapatildi {} | hata {}{}", ok + "/" + total,
                fixedCfg, fixedJar, extra[0], failed, needsRestart ? " | YENIDEN BASLAT gerekli" : "");
    }

    // Manifestte olmayan jar'lar silinmez, mods/.hybrid_disabled/ altına taşınır. Döner: {taşınan, taşınamayan (yüklü)}.
    private static int[] disableExtraJars(Path mods, Set<String> allowed) throws Exception {
        if (!Files.isDirectory(mods)) return new int[2];
        int moved = 0, stuck = 0;
        Path off = mods.resolve(".hybrid_disabled");
        Set<String> user = syncedUserJars(mods);
        try (DirectoryStream<Path> ds = Files.newDirectoryStream(mods, "*.jar")) {
            for (Path p : ds) {
                String n = p.getFileName().toString().toLowerCase();
                if (allowed.contains(n) || user.contains(n)) continue;
                try {
                    Files.createDirectories(off);
                    Files.move(p, off.resolve(p.getFileName()), StandardCopyOption.REPLACE_EXISTING);
                    moved++;
                    LOG.warn("ModpackLock: manifest disi jar kapatildi: {}", p.getFileName());
                } catch (Exception e) {
                    stuck++;
                    LOG.error("ModpackLock: manifest disi jar tasinamadi (yuklu): {}", p.getFileName());
                }
            }
        }
        return new int[] {moved, stuck};
    }

    // Launcher'ın mod klasöründen eşitlediği kullanıcı jar'ları: "ppl-user-" önekli ve mods/.ppl_synced listesinde.
    private static Set<String> syncedUserJars(Path mods) {
        Set<String> s = new HashSet<>();
        Path list = mods.resolve(".ppl_synced");
        if (!Files.isRegularFile(list)) return s;
        try {
            for (String l : Files.readAllLines(list, java.nio.charset.StandardCharsets.UTF_8)) {
                l = l.strip().toLowerCase();
                if (l.startsWith("ppl-user-")) s.add(l);
            }
        } catch (Exception e) {
            LOG.error("ModpackLock: .ppl_synced okunamadi ({})", e.toString());
        }
        return s;
    }

    private static String sha256(Path p, MessageDigest md, byte[] buf) throws Exception {
        md.reset();
        try (InputStream in = Files.newInputStream(p)) {
            for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n);
        }
        return HexFormat.of().formatHex(md.digest());
    }
}
