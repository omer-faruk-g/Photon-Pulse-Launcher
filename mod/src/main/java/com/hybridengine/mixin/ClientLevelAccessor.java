package com.hybridengine.mixin;

import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.level.entity.TransientEntitySectionManager;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** entitiesForRendering() her çağrıda Iterator üretir; doğrudan depoya inip tahsissiz forEach kullanılır. */
@Mixin(ClientLevel.class)
public interface ClientLevelAccessor {
    @Accessor("entityStorage")
    TransientEntitySectionManager<Entity> hybridengine$entityStorage();
}
