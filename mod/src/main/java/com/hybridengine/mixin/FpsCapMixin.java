package com.hybridengine.mixin;

import com.hybridengine.HardwareWatch;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;

import com.mojang.blaze3d.platform.FramerateLimitTracker;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * v7.1 donanım bekçisi: pil/ısı/uyarlanır hedef/VRR sınırı kullanıcının FPS sınırının üstüne (yalnızca daha düşükse)
 * uygulanır. Ayar dosyasına yazılmaz; bekçi kalkınca kullanıcının değeri aynen geçerli.
 */
@Mixin(FramerateLimitTracker.class)
public abstract class FpsCapMixin {
    @ModifyReturnValue(method = "getFramerateLimit", at = @At("RETURN"))
    private int hybridengine$watchCap(int limit) {
        int cap = HardwareWatch.cap();
        return cap > 0 && cap < limit ? cap : limit;
    }
}
