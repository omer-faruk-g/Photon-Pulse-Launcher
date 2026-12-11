package com.hybridengine;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.HashSet;
import java.util.Set;
import java.util.regex.Pattern;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.ServerData;
import net.minecraft.network.chat.Component;

/**
 * v3.5 SkinsRestorer köprüsü. Launcher'ın {@code look.properties} dosyasına yazdığı imzalı skin adresi
 * (MineSkin ya da Microsoft hesabı, yalnızca textures.minecraft.net) bir sunucuya girişte bir kez uygulanır:
 * sunucunun komut ağacında SkinsRestorer ({@code /skin} + {@code /skinsrestorer} ya da {@code /sr}) varsa
 * {@code /skin url <adres> <classic|slim>} gönderilir. SkinsRestorer skini sunucuda saklar ve o sunucudaki tüm
 * oyunculara (hangi launcher'ı kullanırlarsa kullansınlar) gösterir.
 *
 * Aynı sunucu + adres çifti bir daha gönderilmez ({@code sr_applied.txt}). Tek oyunculu dünyada ve SkinsRestorer
 * olmayan sunucularda hiçbir şey gönderilmez. Yalnızca girişten sonraki ilk ~15 sn, saniyede bir (tick'te) bakar;
 * render yolunda iş yok.
 */
final class SkinsRestorerBridge {
    private SkinsRestorerBridge() {}

    private static final Pattern URL = Pattern.compile("https://textures\\.minecraft\\.net/texture/[0-9a-fA-F]{1,128}");
    private static final int CHECK_EVERY = 20, GIVE_UP = 15 * 20;

    private static Path lookFile, appliedFile;
    private static ClientPacketListener seen;  // son incelenen bağlantı
    private static int sinceJoin;
    private static boolean done;

    static void init(Path dir) {
        lookFile = dir.resolve("look.properties");
        appliedFile = dir.resolve("sr_applied.txt");
    }

    /** İstemci tick'i. */
    static void tick(Minecraft mc) {
        ClientPacketListener conn = mc.getConnection();
        if (conn == null || lookFile == null) {
            seen = null;
            return;
        }
        if (conn != seen) {  // yeni bağlantı
            seen = conn;
            sinceJoin = 0;
            done = mc.isLocalServer();  // tek oyunculu / LAN ev sahibi: köprü gerekmez
        }
        if (done || ++sinceJoin % CHECK_EVERY != 0) return;
        if (sinceJoin > GIVE_UP) {
            done = true;
            return;
        }
        var root = conn.getCommands().getRoot();
        if (root.getChild("skin") == null || (root.getChild("skinsrestorer") == null && root.getChild("sr") == null))
            return;  // komut ağacı henüz gelmemiş olabilir; süre dolana kadar tekrar bakılır
        done = true;
        apply(mc, conn);
    }

    private static void apply(Minecraft mc, ClientPacketListener conn) {
        java.util.Properties p = new java.util.Properties();
        try (var r = Files.newBufferedReader(lookFile, StandardCharsets.UTF_8)) {
            p.load(r);
        } catch (IOException e) {
            return;  // launcher henüz görünüm kaydetmedi
        }
        if (!"true".equals(p.getProperty("srBridge", "true"))) return;
        String url = p.getProperty("skinUrl", "").trim();
        if (!URL.matcher(url).matches()) return;
        String model = "slim".equals(p.getProperty("model")) ? "slim" : "classic";
        ServerData sd = conn.getServerData();
        String server = sd != null ? sd.ip.toLowerCase(java.util.Locale.ROOT) : "?";
        String key = server + "|" + url + "|" + model;
        Set<String> applied = readApplied();
        if (applied.contains(key)) return;
        conn.sendCommand("skin url " + url + " " + model);
        try {
            Files.writeString(appliedFile, key + "\n", StandardCharsets.UTF_8, StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        } catch (IOException e) {
            HybridEngineClient.LOG.warn("sr_applied.txt yazilamadi: {}", e.toString());
        }
        HybridEngineClient.LOG.info("SkinsRestorer: imzali skin uygulandi ({}, {})", server, model);
        if (mc.player != null)
            mc.player.displayClientMessage(Component.translatableWithFallback("hybridengine.look.srApplied",
                    "PPL: Skinin SkinsRestorer ile bu sunucuya uygulandı. Diğer oyuncular da görür."), false);
    }

    private static Set<String> readApplied() {
        Set<String> s = new HashSet<>();
        try {
            if (Files.isRegularFile(appliedFile))
                for (String line : Files.readAllLines(appliedFile, StandardCharsets.UTF_8))
                    if (!line.isBlank()) s.add(line.trim());
        } catch (IOException ignored) {
            // okunamazsa yeniden gönderilir; SkinsRestorer aynı skini tekrar ayarlar
        }
        return s;
    }
}
