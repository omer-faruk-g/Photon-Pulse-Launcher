package com.hybridengine.mixin;

import java.util.concurrent.CompletableFuture;

import com.mojang.authlib.minecraft.UserApiService;
import com.mojang.authlib.yggdrasil.ProfileResult;
import com.mojang.authlib.yggdrasil.YggdrasilAuthenticationService;
import net.minecraft.client.Minecraft;
import net.minecraft.client.User;
import net.minecraft.client.multiplayer.ProfileKeyPairManager;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Mutable;
import org.spongepowered.asm.mixin.gen.Accessor;

/** Oyun içi hesap değiştirme (yalnızca ana menü, {@link com.hybridengine.PplAccounts}): oturumla ilgili final alanlar. */
@Mixin(Minecraft.class)
public interface MinecraftUserAccessor {
    @Mutable
    @Accessor("user")
    void hybridengine$setUser(User user);

    @Mutable
    @Accessor("profileFuture")
    void hybridengine$setProfileFuture(CompletableFuture<ProfileResult> future);

    @Mutable
    @Accessor("userApiService")
    void hybridengine$setUserApiService(UserApiService service);

    @Mutable
    @Accessor("userPropertiesFuture")
    void hybridengine$setUserPropertiesFuture(CompletableFuture<UserApiService.UserProperties> future);

    @Mutable
    @Accessor("profileKeyPairManager")
    void hybridengine$setProfileKeyPairManager(ProfileKeyPairManager manager);

    @Accessor("authenticationService")
    YggdrasilAuthenticationService hybridengine$authenticationService();
}
