package com.hybridengine.fairplay;

import net.minecraft.network.FriendlyByteBuf;
import net.minecraft.network.codec.StreamCodec;
import net.minecraft.network.protocol.common.custom.CustomPacketPayload;
import net.minecraft.resources.ResourceLocation;

/** v6.3 PPL Fair-Play el sıkışma paketleri (yalnızca configuration aşamasında, yalnızca LAN dünyasında). */
final class FairPlayPayloads {
    private FairPlayPayloads() {}

    static final int MAX_LIST = 64 * 1024;

    /** Sunucu -> istemci: 16 baytlık rastgele nonce. */
    record Challenge(byte[] nonce) implements CustomPacketPayload {
        static final Type<Challenge> TYPE = new Type<>(ResourceLocation.fromNamespaceAndPath("hybridengine", "fairplay_challenge"));
        static final StreamCodec<FriendlyByteBuf, Challenge> CODEC = CustomPacketPayload.codec(Challenge::write, Challenge::new);

        Challenge(FriendlyByteBuf buf) { this(buf.readByteArray(64)); }

        void write(FriendlyByteBuf buf) { buf.writeByteArray(nonce); }

        @Override
        public Type<? extends CustomPacketPayload> type() { return TYPE; }
    }

    /** İstemci -> sunucu: kanonik mod listesi (kimlik satırları + jar özeti) ve HMAC-SHA256. */
    record Report(String canonical, byte[] mac) implements CustomPacketPayload {
        static final Type<Report> TYPE = new Type<>(ResourceLocation.fromNamespaceAndPath("hybridengine", "fairplay_report"));
        static final StreamCodec<FriendlyByteBuf, Report> CODEC = CustomPacketPayload.codec(Report::write, Report::new);

        Report(FriendlyByteBuf buf) { this(buf.readUtf(MAX_LIST), buf.readByteArray(64)); }

        void write(FriendlyByteBuf buf) {
            buf.writeUtf(canonical, MAX_LIST);
            buf.writeByteArray(mac);
        }

        @Override
        public Type<? extends CustomPacketPayload> type() { return TYPE; }
    }
}
