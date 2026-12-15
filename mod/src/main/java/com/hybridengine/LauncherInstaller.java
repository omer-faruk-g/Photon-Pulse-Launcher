package com.hybridengine;

import java.io.IOException;
import java.io.InputStream;
import java.io.Reader;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.Properties;

import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.ConfirmScreen;
import net.minecraft.client.gui.screens.TitleScreen;
import net.minecraft.network.chat.Component;

/**
 * Tek seferlik onay: ilk ana menüde HybridLauncher'ı kurmak isteyip istemediğin sorulur. Evet: jar içindeki launcher
 * {@code <gameDir>/hybridengine/launcher/}'a çıkarılır, yanına launcher.json yazılır, masaüstüne kısayol konur.
 * Cevap ne olursa olsun bir daha sorulmaz (launcher.offered). Kendi launcher'ımızdan açıldıysa hiç sorulmaz.
 * Yalnızca .minecraft/versions/<sürüm>/<sürüm>.json düzeni bulunursa önerilir (Prism/Modrinth örnek klasörleri hariç;
 * mod orada da normal çalışır, yalnızca launcher kurulmaz).
 */
final class LauncherInstaller {
    private LauncherInstaller() {}

    private static Path dir, cfg;
    private static boolean pending;
    private static int ticks;

    static void init(Path hybridDir) {
        dir = hybridDir;
        cfg = hybridDir.resolve("hybridengine.properties");
        SkinOverride.init(hybridDir);
        pending = System.getProperty("hybridengine.launcher") == null && !"true".equals(read().getProperty("launcher.offered"));
        ClientTickEvents.END_CLIENT_TICK.register(LauncherInstaller::tick);
    }

    private static void tick(Minecraft mc) {
        SkinOverride.tick(++ticks);
        if (!pending || !(mc.screen instanceof TitleScreen title)) return;
        pending = false;
        Path mcDir = findMinecraftDir(mc.getLaunchedVersion());
        if (mcDir == null || resource() == null) {
            HybridEngineClient.LOG.info("HybridLauncher bu kurulumda onerilmiyor (surum JSON'u ya da platform uygun degil)");
            set("launcher.offered", "true");
            return;
        }
        mc.setScreen(new ConfirmScreen(yes -> {
            set("launcher.offered", "true");
            if (yes) install(mc, mcDir);
            mc.setScreen(title);
        }, Component.literal("HybridEngine: HybridLauncher kurulsun mu?"),
                Component.literal("Masaustune HybridLauncher kisayolu eklenir: skin editoru, isim degistirme ve tek tikla"
                        + " HybridEngine profilini baslatma. Launcher oyun klasorune cikarilir (hybridengine/launcher)."
                        + " Bu soru bir daha sorulmaz.")));
    }

    private static String resource() {
        String n = NativeBridge.nativeResource();
        // v7.0 macOS: launcher bir .app paketidir, jar'dan çıkarılmaz (indirme sayfasındaki zip'ten kurulur).
        if (n == null || n.endsWith(".dylib")) return null;
        return n.endsWith(".dll") ? "/launcher/win64/HybridLauncher.exe" : "/launcher/linux64/HybridLauncher";
    }

    /** gameDir'den yukarı doğru versions/<id>/<id>.json + libraries içeren klasörü arar. */
    private static Path findMinecraftDir(String versionId) {
        if (versionId == null || versionId.isBlank()) return null;
        for (Path p = FabricLoader.getInstance().getGameDir().toAbsolutePath(); p != null; p = p.getParent()) {
            if (Files.isRegularFile(p.resolve("versions").resolve(versionId).resolve(versionId + ".json"))
                    && Files.isDirectory(p.resolve("libraries")))
                return p;
        }
        return null;
    }

    private static void install(Minecraft mc, Path mcDir) {
        try {
            String res = resource();
            Path ldir = dir.resolve("launcher");
            Files.createDirectories(ldir);
            Path exe = ldir.resolve(res.substring(res.lastIndexOf('/') + 1));
            try (InputStream in = LauncherInstaller.class.getResourceAsStream(res)) {
                if (in == null) throw new IOException("Jar icinde " + res + " yok");
                byte[] data = in.readAllBytes();
                if (!Files.isRegularFile(exe) || !Arrays.equals(Files.readAllBytes(exe), data))
                    Files.write(exe, data);
            }
            if (!res.endsWith(".exe")) exe.toFile().setExecutable(true, false);

            String java = ProcessHandle.current().info().command().orElse("");
            Path jsonFile = ldir.resolve("launcher.json");
            String username = mc.getUser().getName();
            String model = "classic";
            Path modelFile = dir.resolve("skin_model.txt");
            if (Files.isRegularFile(modelFile)) model = Files.readString(modelFile).trim().equalsIgnoreCase("slim") ? "slim" : "classic";
            long xmx = Math.max(1024, Runtime.getRuntime().maxMemory() / (1024 * 1024));
            String json = "{\n"
                    + "  \"mcDir\": \"" + esc(mcDir.toString()) + "\",\n"
                    + "  \"versionId\": \"" + esc(mc.getLaunchedVersion()) + "\",\n"
                    + "  \"gameDir\": \"" + esc(FabricLoader.getInstance().getGameDir().toAbsolutePath().toString()) + "\",\n"
                    + "  \"java\": \"" + esc(java) + "\",\n"
                    + "  \"username\": \"" + esc(username) + "\",\n"
                    + "  \"skinModel\": \"" + model + "\",\n"
                    + "  \"xmxMb\": " + xmx + "\n}\n";
            Path tmp = ldir.resolve("launcher.json.tmp");
            Files.writeString(tmp, json, StandardCharsets.UTF_8);
            Files.move(tmp, jsonFile, StandardCopyOption.REPLACE_EXISTING);

            String shortcut = createShortcut(exe, ldir);
            set("launcher.installed", "true");
            HybridEngineClient.LOG.info("HybridLauncher kuruldu: {} | kisayol: {}", exe, shortcut);
        } catch (Throwable t) {
            HybridEngineClient.LOG.error("HybridLauncher kurulamadi", t);
        }
    }

    private static String createShortcut(Path exe, Path workDir) throws IOException {
        if (exe.toString().endsWith(".exe")) {
            int rc = NativeBridge.createShortcut(exe.toString(), workDir.toString(), "HybridLauncher");
            return rc == 0 ? "masaustu/HybridLauncher.lnk" : "olusturulamadi (hata " + Integer.toHexString(rc) + ")";
        }
        // Linux: uygulama menüsü + masaüstü (.desktop). Masaüstü klasörü xdg-user-dir'den, yoksa ~/Desktop.
        String desktop = "[Desktop Entry]\nType=Application\nName=HybridLauncher\nComment=HybridEngine baslaticisi\n"
                + "Exec=\"" + exe + "\"\nPath=" + workDir + "\nTerminal=false\nCategories=Game;\n";
        Path home = Path.of(System.getProperty("user.home"));
        Path apps = home.resolve(".local/share/applications");
        Files.createDirectories(apps);
        Files.writeString(apps.resolve("HybridLauncher.desktop"), desktop);
        Path desk = home.resolve("Desktop");
        try {
            Process p = new ProcessBuilder("xdg-user-dir", "DESKTOP").redirectErrorStream(true).start();
            String out = new String(p.getInputStream().readAllBytes(), StandardCharsets.UTF_8).trim();
            if (p.waitFor() == 0 && !out.isEmpty()) desk = Path.of(out);
        } catch (Exception ignored) {
            // xdg-user-dirs kurulu değil: ~/Desktop
        }
        if (!Files.isDirectory(desk)) return apps.resolve("HybridLauncher.desktop").toString();
        Path f = desk.resolve("HybridLauncher.desktop");
        Files.writeString(f, desktop);
        f.toFile().setExecutable(true, false);
        return f.toString();
    }

    private static String esc(String s) {
        StringBuilder b = new StringBuilder(s.length() + 8);
        for (char c : s.toCharArray()) {
            if (c == '"' || c == '\\') b.append('\\').append(c);
            else if (c < 0x20) b.append(String.format("\\u%04x", (int) c));
            else b.append(c);
        }
        return b.toString();
    }

    private static Properties read() {
        Properties p = new Properties();
        if (Files.isRegularFile(cfg)) {
            try (Reader r = Files.newBufferedReader(cfg)) {
                p.load(r);
            } catch (IOException e) {
                HybridEngineClient.LOG.warn("{} okunamadi: {}", cfg, e.toString());
            }
        }
        return p;
    }

    private static void set(String key, String value) {
        Properties p = read();
        p.setProperty(key, value);
        try {
            AtomicProps.store(cfg, p, "HybridEngine ayarlari");
        } catch (IOException e) {
            HybridEngineClient.LOG.warn("{} yazilamadi: {}", cfg, e.toString());
        }
    }
}
