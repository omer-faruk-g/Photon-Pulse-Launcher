package com.hybridengine.mixin;

import it.unimi.dsi.fastutil.ints.Int2ObjectMap;

import net.minecraft.world.entity.Entity;
import net.minecraft.world.level.entity.EntityLookup;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** byId: Int2ObjectLinkedOpenHashMap; values().forEach bağlı listeyi tahsissiz gezer (fastutil 8.5, ölçüldü: 0 B). */
@Mixin(EntityLookup.class)
public interface EntityLookupAccessor {
    @Accessor("byId")
    Int2ObjectMap<Entity> hybridengine$byId();
}
