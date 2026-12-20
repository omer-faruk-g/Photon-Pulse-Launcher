package com.hybridengine.fairplay;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.HexFormat;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;

import com.hybridengine.core.FairPlayPolicy;
import com.hybridengine.core.FairPlayStamps;
import com.hybridengine.core.ModStamp;
import com.mojang.authlib.GameProfile;
import com.mojang.brigadier.CommandDispatcher;
import com.mojang.brigadier.arguments.IntegerArgumentType;
import com.mojang.brigadier.arguments.StringArgumentType;
import com.mojang.brigadier.context.CommandContext;

import net.minecraft.ChatFormatting;
import net.minecraft.commands.CommandSourceStack;
import net.minecraft.commands.Commands;
import net.minecraft.network.chat.ClickEvent;
import net.minecraft.network.chat.Component;
import net.minecraft.network.chat.HoverEvent;
import net.minecraft.network.chat.MutableComponent;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.server.players.UserBanListEntry;

/**
 * v7.7 PPL Fair-Play hile damgası, dünya sahibi tarafı.
 *
 * Bilinmeyen bir modla katılan konuk için dünya sahibine sohbette tek soru sorulur: "Hile mi?" [HİLE] [DEĞİL].
 * HİLE: modun damgası hile olarak kaydedilir ve konuk yasaklanır; aynı damgalı mod (adı, kimliği, dosya adı ne olursa
 * olsun) bir dahaki sefere bağlanırken doğrudan yasaklanır. DEĞİL: damga temiz kaydedilir, bir daha sorulmaz.
 * Kararlar hybridengine/fairplay_stamps.txt dosyasında durur; /pplfp liste ve /pplfp sil ile yönetilir.
 */
final class StampBook {
    private StampBook() {}

    private record Question(UUID guest, GameProfile profile, String modId, ModStamp stamp) {}

    private static final SecureRandom RNG = new SecureRandom();
    private static final int MAX_QUESTIONS = 64;
    private static Path file;
    private static FairPlayStamps builtin;
    private static FairPlayStamps local;
    /** Cevap bekleyen sorular (jeton -> soru). Sınırlı: en eski düşer. */
    private static final LinkedHashMap<String, Question> questions = new LinkedHashMap<>();
    /** Konuk oyuna girince sorulacaklar (oyuncu -> jetonlar). */
    private static final Map<UUID, List<String>> waiting = new LinkedHashMap<>();

    static void init(Path stampsFile) { file = stampsFile; }

    private static synchronized FairPlayStamps local() {
        if (local == null) {
            local = new FairPlayStamps();
            try {
                if (file != null && Files.isRegularFile(file)) local.merge(Files.readString(file, StandardCharsets.UTF_8));
            } catch (Exception e) {
                FairPlay.LOG.warn("fairplay_stamps.txt okunamadi", e);
            }
        }
        return local;
    }

    private static synchronized FairPlayStamps merged() {
        if (builtin == null) builtin = FairPlayStamps.loadBuiltin();
        FairPlayStamps all = new FairPlayStamps();  // önce yerleşik, sonra dünya sahibinin kararları
        for (FairPlayStamps.Entry e : builtin.entries()) all.record(e.cheat(), e.name(), e.stamp());
        for (FairPlayStamps.Entry e : local().entries()) all.record(e.cheat(), e.name(), e.stamp());
        return all;
    }

    private static synchronized void save() {
        if (file == null) return;
        try {
            Path tmp = file.resolveSibling(file.getFileName() + ".tmp");
            Files.writeString(tmp, local().serialize(), StandardCharsets.UTF_8);
            Files.move(tmp, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        } catch (Exception e) {
            FairPlay.LOG.warn("fairplay_stamps.txt yazilamadi", e);
        }
    }

    static FairPlayStamps.Decision decide(List<FairPlayStamps.ReportMod> mods, FairPlayPolicy policy) {
        List<ModStamp> host = new ArrayList<>();
        var own = FairPlay.ownStamps();
        if (own.isDone() && !own.isCompletedExceptionally())  // hazır değilse beklenmez: aynı modlar yalnızca sorulur
            for (FairPlayStamps.ReportMod m : own.join()) if (m.stamp() != null) host.add(m.stamp());
        return FairPlayStamps.decide(mods, merged(), policy, host);
    }

    /** Engel listesine kimliğiyle takılan modların damgası hile olarak öğrenilir (yeniden adlandırılırsa yine tanınır). */
    static synchronized void learn(List<FairPlayStamps.ReportMod> mods) {
        FairPlayPolicy p = FairPlay.policy();
        for (FairPlayStamps.ReportMod m : mods) {
            List<String> names = p.blocked(List.of(m.id()));
            local().record(true, names.isEmpty() ? m.id() : names.get(0), m.stamp());
        }
        save();
    }

    static void ban(MinecraftServer server, GameProfile profile, List<String> names) {
        try {
            var bans = server.getPlayerList().getBans();
            bans.add(new UserBanListEntry(profile, null, "PPL Fair-Play", null, "Hile damgası / cheat stamp: " + String.join(", ", names)));
        } catch (Exception e) {
            FairPlay.LOG.warn("yasak listesine yazilamadi", e);
        }
    }

    static synchronized void queueQuestions(GameProfile profile, List<FairPlayStamps.ReportMod> mods) {
        List<String> tokens = new ArrayList<>();
        for (FairPlayStamps.ReportMod m : mods) {
            byte[] t = new byte[4];
            RNG.nextBytes(t);
            String token = HexFormat.of().formatHex(t);
            while (questions.size() >= MAX_QUESTIONS) questions.remove(questions.keySet().iterator().next());
            questions.put(token, new Question(profile.getId(), profile, m.id(), m.stamp()));
            tokens.add(token);
        }
        waiting.put(profile.getId(), tokens);
    }

    /** Konuk oyuna girdi: dünya sahibine bekleyen soruları sohbette sor. */
    static void askHost(MinecraftServer server, UUID guest) {
        List<String> tokens;
        synchronized (StampBook.class) {
            tokens = waiting.remove(guest);
        }
        if (tokens == null || tokens.isEmpty()) return;
        ServerPlayer host = hostPlayer(server);
        if (host == null) return;
        for (String token : tokens) {
            Question q;
            synchronized (StampBook.class) {
                q = questions.get(token);
            }
            if (q == null) continue;
            MutableComponent msg = Component.literal("[PPL Fair-Play] ").withStyle(ChatFormatting.AQUA)
                    .append(Component.literal(q.profile().getName() + " şu modla katıldı: ").withStyle(ChatFormatting.WHITE))
                    .append(Component.literal(q.modId()).withStyle(ChatFormatting.YELLOW))
                    .append(Component.literal(". Hile mi? ").withStyle(ChatFormatting.WHITE))
                    .append(button("[HİLE]", ChatFormatting.RED, "/pplfp hile " + token,
                            "Damgala ve yasakla: bu mod adı değişse de bir daha giremez"))
                    .append(Component.literal(" "))
                    .append(button("[DEĞİL]", ChatFormatting.GREEN, "/pplfp degil " + token, "Temiz say: bir daha sorulmaz"));
            host.sendSystemMessage(msg);
        }
    }

    private static MutableComponent button(String text, ChatFormatting color, String command, String hover) {
        return Component.literal(text).withStyle(s -> s.withColor(color).withBold(true)
                .withClickEvent(new ClickEvent.RunCommand(command))
                .withHoverEvent(new HoverEvent.ShowText(Component.literal(hover))));
    }

    private static ServerPlayer hostPlayer(MinecraftServer server) {
        for (ServerPlayer p : server.getPlayerList().getPlayers())
            if (server.isSingleplayerOwner(p.getGameProfile())) return p;
        return null;
    }

    private static boolean isHost(CommandSourceStack src) {
        ServerPlayer p = src.getPlayer();
        return p != null && src.getServer().isSingleplayerOwner(p.getGameProfile());
    }

    static void registerCommand(CommandDispatcher<CommandSourceStack> d) {
        d.register(Commands.literal("pplfp").requires(StampBook::isHost)
                .then(Commands.literal("hile").then(Commands.argument("jeton", StringArgumentType.word()).executes(c -> answer(c, true))))
                .then(Commands.literal("degil").then(Commands.argument("jeton", StringArgumentType.word()).executes(c -> answer(c, false))))
                .then(Commands.literal("liste").executes(StampBook::list))
                .then(Commands.literal("sil").then(Commands.argument("no", IntegerArgumentType.integer(1)).executes(c -> {
                    boolean ok;
                    synchronized (StampBook.class) {
                        ok = local().remove(IntegerArgumentType.getInteger(c, "no"));
                        if (ok) save();
                    }
                    c.getSource().sendSystemMessage(Component.literal(ok ? "[PPL Fair-Play] Karar silindi." : "[PPL Fair-Play] Böyle bir kayıt yok."));
                    return ok ? 1 : 0;
                }))));
    }

    private static int answer(CommandContext<CommandSourceStack> c, boolean cheat) {
        String token = StringArgumentType.getString(c, "jeton");
        Question q;
        synchronized (StampBook.class) {
            q = questions.remove(token);
            if (q != null) {
                local().record(cheat, q.modId(), q.stamp());
                save();
            }
        }
        var src = c.getSource();
        if (q == null) {
            src.sendSystemMessage(Component.literal("[PPL Fair-Play] Bu soru zaten cevaplandı ya da süresi geçti."));
            return 0;
        }
        if (!cheat) {
            src.sendSystemMessage(Component.literal("[PPL Fair-Play] " + q.modId() + " temiz olarak kaydedildi.").withStyle(ChatFormatting.GREEN));
            return 1;
        }
        List<String> names = List.of(q.modId());
        ban(src.getServer(), q.profile(), names);
        ServerPlayer guest = src.getServer().getPlayerList().getPlayer(q.guest());
        if (guest != null) guest.connection.disconnect(Component.literal(FairPlayStamps.banMessage(names)));
        FairPlay.LOG.info("[FairPlay] {} damgalandi (hile), {} yasaklandi", q.modId(), q.profile().getName());
        src.sendSystemMessage(Component.literal("[PPL Fair-Play] " + q.modId() + " hile olarak damgalandı, " + q.profile().getName()
                + " yasaklandı. Adı değişse de bu mod bir daha giremez. Geri almak için: /pplfp liste, /pardon "
                + q.profile().getName()).withStyle(ChatFormatting.RED));
        return 1;
    }

    private static int list(CommandContext<CommandSourceStack> c) {
        List<FairPlayStamps.Entry> es;
        synchronized (StampBook.class) {
            es = local().entries();
        }
        var src = c.getSource();
        if (es.isEmpty()) src.sendSystemMessage(Component.literal("[PPL Fair-Play] Henüz damga kararı yok."));
        for (int i = 0; i < es.size(); i++) {
            FairPlayStamps.Entry e = es.get(i);
            src.sendSystemMessage(Component.literal((i + 1) + ". " + (e.cheat() ? "HİLE  " : "temiz ") + e.name() + "  (sil: /pplfp sil " + (i + 1) + ")")
                    .withStyle(e.cheat() ? ChatFormatting.RED : ChatFormatting.GREEN));
        }
        return es.size();
    }
}
