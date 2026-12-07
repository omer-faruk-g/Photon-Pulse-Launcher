package com.hybridengine.mixin.sodium;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;

/**
 * Boş işaretçi: Sodium'un MinecraftMixin'inden sonra uygulanır (öncelik 2000). Asıl iş HybridMixinPlugin.postApply'da:
 * Sodium'un birleştirilmiş preRender/postRender işleyicilerindeki GL çit çağrıları SodiumFence'e yönlendirilir.
 */
@Mixin(value = Minecraft.class, priority = 2000)
public abstract class SodiumFenceMixin {}
