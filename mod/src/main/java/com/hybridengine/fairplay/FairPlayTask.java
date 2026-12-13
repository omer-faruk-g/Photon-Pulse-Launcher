package com.hybridengine.fairplay;

import java.util.function.Consumer;

import net.fabricmc.fabric.api.networking.v1.ServerConfigurationNetworking;
import net.minecraft.network.protocol.Packet;
import net.minecraft.server.network.ConfigurationTask;

/** Configuration aşamasında konuk istemciye nonce gönderir; yanıt doğrulanınca FairPlay görevi tamamlar. */
record FairPlayTask(byte[] nonce) implements ConfigurationTask {
    static final Type KEY = new Type("hybridengine:fairplay");

    @Override
    public void start(Consumer<Packet<?>> sender) {
        sender.accept(ServerConfigurationNetworking.createS2CPacket(new FairPlayPayloads.Challenge(nonce)));
    }

    @Override
    public Type type() { return KEY; }
}
