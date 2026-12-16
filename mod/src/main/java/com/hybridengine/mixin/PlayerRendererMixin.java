package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;
import com.hybridengine.core.PlayerLodPolicy;

import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.renderer.entity.player.PlayerRenderer;
import net.minecraft.client.renderer.entity.state.PlayerRenderState;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * capeFreeze: pelerin salınımı (hız/dönüş/yürüme sallantısından trigonometrik açı) hiç hesaplanmaz, pelerin vanilla'nın
 * duran oyuncu pozunda kalır. Elytra kanatları da sabit dinlenme pozuna (eğilirken eğilme pozuna) sabitlenir.
 * Yalnızca render durumu: oyuncunun konumu ve hareketi etkilenmez.
 * <p>
 * 7.1.1 oyuncu LOD ({@code feature.playerLod}): uzak oyuncuların pelerini, saplanmış okları/arı iğneleri, omuz
 * papağanları ve (daha uzakta) isim etiketi + skor satırı render durumundan çıkarılır; ilgili katmanlar hiç çizim
 * yapmaz. Model, zırh ve eldeki eşya her uzaklıkta çizilir. Eşikler {@link PlayerLodPolicy}.
 */
@Mixin(PlayerRenderer.class)
public abstract class PlayerRendererMixin {
    // ElytraAnimationState hedef açıları (radyan): ayakta ve eğilirken.
    @Unique private static final float REST_X = 0.2617994f, REST_Z = -0.2617994f;
    @Unique private static final float CROUCH_X = 0.6981317f, CROUCH_Y = 0.08726646f, CROUCH_Z = -0.7853982f;

    @Inject(method = "extractCapeState", at = @At("HEAD"), cancellable = true)
    private static void hybridengine$freezeCape(AbstractClientPlayer player, PlayerRenderState state, float partialTick,
                                                CallbackInfo ci) {
        if (!HybridFlags.capeFreeze) return;
        // Render durumu entity'ler arasında yeniden kullanılır: değerler her seferinde yazılmalı.
        state.capeFlap = 0f;
        state.capeLean = 0f;
        state.capeLean2 = 0f;
        ci.cancel();
    }

    @Inject(method = "extractRenderState(Lnet/minecraft/client/player/AbstractClientPlayer;Lnet/minecraft/client/renderer/entity/state/PlayerRenderState;F)V",
            at = @At("TAIL"))
    private void hybridengine$freezeElytra(AbstractClientPlayer player, PlayerRenderState state, float partialTick,
                                           CallbackInfo ci) {
        if (!HybridFlags.capeFreeze) return;
        if (state.isCrouching) {
            state.elytraRotX = CROUCH_X;
            state.elytraRotY = CROUCH_Y;
            state.elytraRotZ = CROUCH_Z;
        } else {
            state.elytraRotX = REST_X;
            state.elytraRotY = 0f;
            state.elytraRotZ = REST_Z;
        }
    }

    @Inject(method = "extractRenderState(Lnet/minecraft/client/player/AbstractClientPlayer;Lnet/minecraft/client/renderer/entity/state/PlayerRenderState;F)V",
            at = @At("TAIL"))
    private void hybridengine$playerLod(AbstractClientPlayer player, PlayerRenderState state, float partialTick,
                                        CallbackInfo ci) {
        if (!HybridFlags.playerLod) return;
        int cut = PlayerLodPolicy.cuts(state.distanceToCameraSq, HybridFlags.pressure);
        if (cut == 0) return;
        if ((cut & PlayerLodPolicy.DETAIL) != 0) {
            state.showCape = false;  // pelerin katmanı (elytra ayrı: zırh yuvası, PvP bilgisi)
            state.arrowCount = 0;    // saplanmış oklar: her biri tam ok modeli
            state.stingerCount = 0;
            state.parrotOnLeftShoulder = null;
            state.parrotOnRightShoulder = null;
        }
        if ((cut & PlayerLodPolicy.NAME) != 0) {
            state.nameTag = null;    // isim etiketi (iki geçiş: duvar arkası + normal)
            state.scoreText = null;  // isim altı skor satırı
        }
        HybridFlags.playerLodCut++;
    }
}
