package com.hybridengine.mixin;

import java.util.ArrayList;
import java.util.List;

import com.hybridengine.HybridEngineClient;
import net.minecraft.client.gui.components.DebugScreenOverlay;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** F3 sol sütunu: HybridEngine ayrıntılı istatistikleri (p50/p99, LOD, LuaJIT, GPU, sunum sınırı). */
@Mixin(DebugScreenOverlay.class)
public abstract class DebugScreenOverlayMixin {
    @Inject(method = "getGameInformation", at = @At("RETURN"), cancellable = true)
    private void hybridengine$appendStats(CallbackInfoReturnable<List<String>> cir) {
        List<String> lines = cir.getReturnValue();
        if (!(lines instanceof ArrayList)) {  // vanilla ArrayList döndürür; başka mod değiştirmişse kopyala
            lines = new ArrayList<>(lines);
            cir.setReturnValue(lines);
        }
        HybridEngineClient.appendDebugLines(lines);
    }
}
