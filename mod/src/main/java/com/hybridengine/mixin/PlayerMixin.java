package com.hybridengine.mixin;

import com.hybridengine.PlayerFx;

import net.minecraft.world.entity.player.Player;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Oyuncu parçacık kesici: oyuncunun tick'i boyunca üretilen parçacıklar bu oyuncuya atfedilir (yalnızca istemci). */
@Mixin(Player.class)
public abstract class PlayerMixin {
    @Inject(method = "tick", at = @At("HEAD"))
    private void hybridengine$fxEnter(CallbackInfo ci) {
        PlayerFx.enter((Player) (Object) this);
    }

    @Inject(method = "tick", at = @At("RETURN"))
    private void hybridengine$fxExit(CallbackInfo ci) {
        PlayerFx.exit((Player) (Object) this);
    }
}
