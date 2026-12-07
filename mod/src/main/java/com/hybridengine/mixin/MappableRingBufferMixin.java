package com.hybridengine.mixin;

import com.hybridengine.SharedFence;
import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.buffers.GpuFence;
import com.mojang.blaze3d.systems.CommandEncoder;

import net.minecraft.client.renderer.MappableRingBuffer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** Ultra Benchmark: halka döndürmesi kendi çitini koymaz, karenin paylaşılan çitine bağlanır (SharedFence). */
@Mixin(MappableRingBuffer.class)
public abstract class MappableRingBufferMixin {
    @WrapOperation(method = "rotate", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;createFence()Lcom/mojang/blaze3d/buffers/GpuFence;"))
    private GpuFence hybridengine$sharedFence(CommandEncoder enc, Operation<GpuFence> op) {
        return SharedFence.use() ? SharedFence.handle() : op.call(enc);
    }
}
