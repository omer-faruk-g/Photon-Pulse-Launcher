package com.hybridengine.fairplay;

import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;

import com.hybridengine.core.MoveCheck;

import net.minecraft.network.chat.Component;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.effect.MobEffects;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.phys.Vec3;

/**
 * v6.3 Fair-Play sunucu tarafı hafif doğrulama: konuk başına MoveCheck (hız, uçma) ve vuruş menzili. Dünya sahibi,
 * yaratıcı/izleyici modu ve uçma izni olanlar muaftır. Fair-Play kapalıyken tick başına tek bir boolean okunur.
 */
final class FairPlayGuard {
    private FairPlayGuard() {}

    private record State(MoveCheck check, Vec3[] last) {}

    private static final Map<UUID, State> STATES = new ConcurrentHashMap<>();
    private static boolean on;
    private static int refresh;

    static void forget(UUID id) { STATES.remove(id); }

    static void tick(MinecraftServer server) {
        if (--refresh <= 0) {  // properties dosyası saniyede bir okunur (her tick değil)
            refresh = 20;
            on = FairPlay.active(server);
            if (!on) STATES.clear();
        }
        if (!on) return;
        for (ServerPlayer p : server.getPlayerList().getPlayers()) {
            if (server.isSingleplayerOwner(p.getGameProfile())) continue;
            State s = STATES.computeIfAbsent(p.getUUID(), k -> new State(new MoveCheck(), new Vec3[] {p.position(), p.position()}));
            Vec3 now = p.position(), prev = s.last()[0];
            boolean exempt = p.isCreative() || p.isSpectator() || p.getAbilities().mayfly || p.isFallFlying() || p.isPassenger()
                    || p.isAutoSpinAttack() || p.isInWater() || p.isInLava() || p.onClimbable() || p.hurtTime > 0 || p.isSleeping()
                    || p.hasEffect(MobEffects.SLOW_FALLING) || p.isDeadOrDying();
            var below = p.level().getBlockState(p.blockPosition().below()).getBlock();
            boolean ice = below == Blocks.ICE || below == Blocks.PACKED_ICE || below == Blocks.BLUE_ICE || below == Blocks.FROSTED_ICE;
            MoveCheck.Result r = s.check().tick(new MoveCheck.Tick(now.x - prev.x, now.y - prev.y, now.z - prev.z, p.onGround(), exempt,
                    p.getSpeed(), ice, p.hasEffect(MobEffects.LEVITATION)));
            switch (r) {
                case OK -> {
                    s.last()[1] = prev;  // son geçerli konum
                    s.last()[0] = now;
                }
                case SETBACK -> {
                    Vec3 back = s.last()[1];
                    p.teleportTo(back.x, back.y, back.z);
                    s.last()[0] = back;
                    FairPlay.LOG.info("[FairPlay] {} geri cekildi (hiz/ucma)", p.getGameProfile().getName());
                }
                case KICK -> kick(p);
            }
        }
    }

    static boolean allowAttack(Player player, Entity target) {
        if (!on || !(player instanceof ServerPlayer sp) || sp.getServer() == null || sp.getServer().isSingleplayerOwner(sp.getGameProfile()))
            return true;
        State s = STATES.computeIfAbsent(sp.getUUID(), k -> new State(new MoveCheck(), new Vec3[] {sp.position(), sp.position()}));
        Vec3 eye = sp.getEyePosition();
        double d = Math.sqrt(target.getBoundingBox().distanceToSqr(eye));
        if (s.check().reach(d, sp.isCreative())) return true;
        FairPlay.LOG.info("[FairPlay] {} vurusu reddedildi (menzil {} blok)", sp.getGameProfile().getName(), String.format("%.2f", d));
        if (s.check().shouldKick()) kick(sp);
        return false;
    }

    private static void kick(ServerPlayer p) {
        STATES.remove(p.getUUID());
        p.connection.disconnect(Component.literal("PPL Fair-Play: hareket ya da vuruş menzili denetimi tekrar tekrar aşıldı."
                + "\n\nPPL Fair-Play: movement or reach checks failed repeatedly."));
    }

}
