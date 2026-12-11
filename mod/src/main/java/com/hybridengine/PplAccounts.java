package com.hybridengine;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.Optional;
import java.util.UUID;
import java.util.concurrent.CompletableFuture;

import javax.crypto.SecretKeyFactory;
import javax.crypto.spec.PBEKeySpec;

import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import com.hybridengine.mixin.MinecraftUserAccessor;
import com.mojang.authlib.minecraft.UserApiService;
import net.fabricmc.fabric.api.client.screen.v1.ScreenEvents;
import net.fabricmc.fabric.api.client.screen.v1.Screens;
import net.minecraft.Util;
import net.minecraft.client.Minecraft;
import net.minecraft.client.User;
import net.minecraft.client.gui.components.Button;
import net.minecraft.client.gui.screens.TitleScreen;
import net.minecraft.client.multiplayer.ProfileKeyPairManager;
import net.minecraft.network.chat.Component;

/**
 * Oyun içi hesap değiştirme (PPL v3). Launcher HybridEngine profilini {@code -Dppl.accounts=<accounts.bin>} ile açar;
 * ana menüye "Hesap" butonu eklenir. Dosya yalnızca hesap ekranı açılınca okunur ve native motorda çözülür
 * ({@link NativeBridge#vaultOpen}); render döngüsüne, tick'e ya da arka plan iş parçacığına hiçbir yük eklenmez.
 * Şifreli/Mail hesaplarında yerel şifre PBKDF2-HMAC-SHA256 ile doğrulanır (launcher ile aynı: 100000 tur, tuz = hex metin).
 */
public final class PplAccounts {
    private PplAccounts() {}

    static final int PBKDF2_ITER = 100000;

    /** accounts.bin'deki bir hesap (yalnızca oyun içi geçiş için gereken alanlar). */
    public record Entry(String id, String type, String name, String uuid, String salt, String hash, String mcToken,
                        String xuid, long mcExpires, String detail) {
        boolean locked() { return type.equals("password") || type.equals("mail"); }
        boolean microsoft() { return type.equals("microsoft"); }
    }

    private static Path file;

    static void init() {
        String p = System.getProperty("ppl.accounts");
        if (p == null || p.isBlank()) return;
        file = Path.of(p);
        ScreenEvents.AFTER_INIT.register((client, screen, w, h) -> {
            if (!(screen instanceof TitleScreen) || !Files.isRegularFile(file)) return;
            Component label = Component.translatableWithFallback("hybridengine.accounts.button", "Hesap: %s",
                    client.getUser().getName());
            // Menü butonlarının (200 px, ortada) solundaki boş alan, "Tek Oyunculu" satırı hizasında: logoya ve
            // alttaki dil/erişilebilirlik butonlarına binmez.
            int bw = Math.max(60, Math.min(160, w / 2 - 100 - 12));
            Screens.getButtons(screen).add(Button.builder(label, b -> client.setScreen(new AccountScreen(screen)))
                    .bounds(6, h / 4 + 48, bw, 20).build());
        });
    }

    /** Hesap listesini okur (ana menüde, kullanıcı ekranı açtığında). Hata olursa err[0] dolar ve liste boş döner. */
    static List<Entry> load(String[] err) {
        List<Entry> out = new ArrayList<>();
        try {
            byte[] blob = Files.readAllBytes(file);
            byte[] plain = NativeBridge.vaultOpen(blob);
            if (plain == null) {
                err[0] = "accounts.bin";
                return out;
            }
            JsonObject root = JsonParser.parseString(new String(plain, StandardCharsets.UTF_8)).getAsJsonObject();
            java.util.Arrays.fill(plain, (byte) 0);
            JsonArray arr = root.getAsJsonArray("accounts");
            if (arr == null) return out;
            for (JsonElement e : arr) {
                JsonObject o = e.getAsJsonObject();
                String type = str(o, "type");
                String detail = switch (type) {
                    case "mail" -> str(o, "email");
                    case "photonchat" -> "PhotonChat: " + str(o, "pcOwnerName");
                    case "microsoft" -> "Microsoft";
                    case "password" -> "";
                    default -> "";
                };
                Entry en = new Entry(str(o, "id"), type, str(o, "name"), str(o, "uuid"), str(o, "salt"), str(o, "hash"),
                        str(o, "mcToken"), str(o, "xuid"), o.has("mcExpires") ? o.get("mcExpires").getAsLong() : 0, detail);
                if (!en.id().isEmpty() && !en.name().isEmpty()) out.add(en);
            }
        } catch (UnsatisfiedLinkError t) {
            err[0] = "engine";
        } catch (Exception t) {
            HybridEngineClient.LOG.warn("PPL hesaplari okunamadi", t);
            err[0] = String.valueOf(t.getMessage());
        }
        return out;
    }

    private static String str(JsonObject o, String k) {
        JsonElement e = o.get(k);
        return e == null || e.isJsonNull() ? "" : e.getAsString();
    }

    static boolean checkPassword(Entry e, char[] pass) {
        if (e.salt().isEmpty() || e.hash().length() != 64) return false;
        try {
            PBEKeySpec spec = new PBEKeySpec(pass, e.salt().getBytes(StandardCharsets.UTF_8), PBKDF2_ITER, 256);
            byte[] h = SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(spec).getEncoded();
            spec.clearPassword();
            return MessageDigest.isEqual(hex(h).getBytes(StandardCharsets.US_ASCII), e.hash().getBytes(StandardCharsets.US_ASCII));
        } catch (Exception ex) {
            HybridEngineClient.LOG.warn("PBKDF2 kullanilamadi", ex);
            return false;
        }
    }

    static String hex(byte[] b) {
        StringBuilder sb = new StringBuilder(b.length * 2);
        for (byte x : b) sb.append(Character.forDigit((x >> 4) & 15, 16)).append(Character.forDigit(x & 15, 16));
        return sb.toString();
    }

    static UUID uuid(String hex32) {
        String h = hex32.replace("-", "");
        if (h.length() != 32) return UUID.nameUUIDFromBytes(("OfflinePlayer:" + hex32).getBytes(StandardCharsets.UTF_8));
        return new UUID(Long.parseUnsignedLong(h.substring(0, 16), 16), Long.parseUnsignedLong(h.substring(16), 16));
    }

    /** Microsoft oturumu süresi dolmuşsa true (launcher'da OYNA ile yenilenir). */
    static boolean expired(Entry e) {
        return e.microsoft() && (e.mcToken().isEmpty() || e.mcExpires() - System.currentTimeMillis() / 1000 < 60);
    }

    /** Oturumu değiştirir. Yalnızca ana menüde (dünya/sunucu yokken) çağrılır. */
    static void apply(Minecraft mc, Entry e) {
        MinecraftUserAccessor acc = (MinecraftUserAccessor) mc;
        UUID id = uuid(e.uuid());
        User user;
        UserApiService api;
        if (e.microsoft()) {
            user = new User(e.name(), id, e.mcToken(), e.xuid().isEmpty() ? Optional.empty() : Optional.of(e.xuid()),
                    Optional.empty(), User.Type.MSA);
            api = acc.hybridengine$authenticationService().createUserApiService(e.mcToken());
        } else {
            user = new User(e.name(), id, e.uuid().replace("-", ""), Optional.empty(), Optional.empty(), User.Type.LEGACY);
            api = UserApiService.OFFLINE;
        }
        acc.hybridengine$setUser(user);
        acc.hybridengine$setUserApiService(api);
        // Profil (ad + skin özellikleri) yeniden istenmez: getGameProfile() user'dan kurar.
        acc.hybridengine$setProfileFuture(CompletableFuture.completedFuture(null));
        final UserApiService api2 = api;
        acc.hybridengine$setUserPropertiesFuture(e.microsoft()
                ? CompletableFuture.supplyAsync(() -> {
                    try {
                        return api2.fetchProperties();
                    } catch (Exception ex) {
                        return UserApiService.OFFLINE_PROPERTIES;
                    }
                }, Util.nonCriticalIoPool())
                : CompletableFuture.completedFuture(UserApiService.OFFLINE_PROPERTIES));
        acc.hybridengine$setProfileKeyPairManager(e.microsoft()
                ? ProfileKeyPairManager.create(api, user, mc.gameDirectory.toPath())
                : ProfileKeyPairManager.EMPTY_KEY_MANAGER);
        HybridEngineClient.LOG.info("PPL hesap: {} ({})", e.name(), e.type());
    }
}
