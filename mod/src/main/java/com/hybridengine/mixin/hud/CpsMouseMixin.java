package com.hybridengine.mixin.hud;

import com.hybridengine.hud.CpsCounter;

import net.minecraft.client.MouseHandler;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** v3.3 CPS sayacı: her fare düğmesi olayı (yalnızca hud.cps=true iken uygulanır). Tahsissiz. */
@Mixin(MouseHandler.class)
public abstract class CpsMouseMixin {
    @Inject(method = "onPress", at = @At("HEAD"))
    private void hybridengine$cps(long window, int button, int action, int modifiers, CallbackInfo ci) {
        CpsCounter.onPress(button, action);
    }
}
