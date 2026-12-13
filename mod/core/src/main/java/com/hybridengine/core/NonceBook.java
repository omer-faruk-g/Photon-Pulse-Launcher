package com.hybridengine.core;

import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * v6.4 PPL Fair-Play: bağlantı başına bekleyen nonce defteri (dünya sahibi tarafı). Sınırlıdır: en çok CAPACITY kayıt,
 * her kayıt TTL_MS sonra geçersiz. Yapılandırma aşamasında bağlantısını koparan ya da hiç yanıt vermeyen konuklar
 * (internete açık UPnP dünyasında bağlantı yağmuru) belleği büyütemez. Anahtar oyuncu kimliği (UUID) metnidir.
 */
public final class NonceBook {
    public static final int CAPACITY = 256;
    public static final long TTL_MS = 60_000;

    private record Slot(byte[] nonce, long at) {}

    private final LinkedHashMap<String, Slot> map = new LinkedHashMap<>();

    public synchronized void put(String key, byte[] nonce, long nowMs) {
        prune(nowMs);
        map.remove(key);
        while (map.size() >= CAPACITY) {
            Iterator<String> it = map.keySet().iterator();
            it.next();
            it.remove();  // en eski kayıt düşer
        }
        map.put(key, new Slot(nonce.clone(), nowMs));
    }

    /** Nonce'u alır ve siler (tek kullanımlık). Yoksa ya da süresi geçtiyse null. */
    public synchronized byte[] take(String key, long nowMs) {
        prune(nowMs);
        Slot s = map.remove(key);
        return s == null ? null : s.nonce();
    }

    public synchronized void forget(String key) { map.remove(key); }

    public synchronized int size() { return map.size(); }

    private void prune(long nowMs) {
        for (Iterator<Map.Entry<String, Slot>> it = map.entrySet().iterator(); it.hasNext(); )
            if (nowMs - it.next().getValue().at() > TTL_MS) it.remove();
    }
}
