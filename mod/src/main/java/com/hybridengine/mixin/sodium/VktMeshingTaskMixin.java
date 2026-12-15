package com.hybridengine.mixin.sodium;

import com.hybridengine.vkt.CaptureContext;
import com.hybridengine.vkt.VktOutput;

import net.caffeinemc.mods.sodium.client.render.chunk.RenderSection;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.ChunkBuildContext;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.ChunkBuildOutput;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.tasks.ChunkBuilderMeshingTask;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.tasks.ChunkBuilderTask;
import net.caffeinemc.mods.sodium.client.util.task.CancellationToken;

import org.joml.Vector3dc;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** v7.1 hibrit Vulkan: bölüm derlemesinin başında yakalama bağlamını kurar, sonunda yakalananları çıktıya ekler. */
@Mixin(value = ChunkBuilderMeshingTask.class, remap = false)
public abstract class VktMeshingTaskMixin extends ChunkBuilderTask<ChunkBuildOutput> {
    protected VktMeshingTaskMixin(RenderSection render, int time, Vector3dc pos) {
        super(render, time, pos);
    }

    @Inject(method = "execute(Lnet/caffeinemc/mods/sodium/client/render/chunk/compile/ChunkBuildContext;Lnet/caffeinemc/mods/sodium/client/util/task/CancellationToken;)Lnet/caffeinemc/mods/sodium/client/render/chunk/compile/ChunkBuildOutput;",
            at = @At("HEAD"))
    private void hybridengine$vktBegin(ChunkBuildContext ctx, CancellationToken token,
                                       CallbackInfoReturnable<ChunkBuildOutput> cir) {
        CaptureContext.begin(this.render.getOriginX(), this.render.getOriginY(), this.render.getOriginZ());
    }

    @Inject(method = "execute(Lnet/caffeinemc/mods/sodium/client/render/chunk/compile/ChunkBuildContext;Lnet/caffeinemc/mods/sodium/client/util/task/CancellationToken;)Lnet/caffeinemc/mods/sodium/client/render/chunk/compile/ChunkBuildOutput;",
            at = @At("RETURN"))
    private void hybridengine$vktFinish(ChunkBuildContext ctx, CancellationToken token,
                                        CallbackInfoReturnable<ChunkBuildOutput> cir) {
        var faces = CaptureContext.finish();
        ChunkBuildOutput out = cir.getReturnValue();
        if (out != null) ((VktOutput) out).hybridengine$setFaces(faces);
    }
}
