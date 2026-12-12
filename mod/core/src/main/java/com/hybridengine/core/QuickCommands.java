package com.hybridengine.core;

import java.util.List;

/**
 * v4.0 tek tuşlu sunucu komutları. İstemci tick'inde yalnızca tanımlı tuşlar yoklanır; hiç komut yoksa bu sınıf
 * yüklenmez (Features). Sohbet/menü açıkken çalışmaz; aynı komut saniyede en fazla bir kez gönderilir.
 */
final class QuickCommands {
    private final List<CoreConfig.Quick> list;
    private final boolean[] wasDown;
    private final long[] lastSent;

    QuickCommands(List<CoreConfig.Quick> list) {
        this.list = list;
        wasDown = new boolean[list.size()];
        lastSent = new long[list.size()];
    }

    void tick(Host h) {
        long w = h.window();
        boolean ready = h.inWorld() && !h.screenOpen();
        for (int i = 0; i < list.size(); i++) {
            boolean down = ready && KeyNames.down(w, list.get(i).key());
            if (down && !wasDown[i]) {
                long now = System.nanoTime();
                if (now - lastSent[i] >= 1_000_000_000L) {
                    lastSent[i] = now;
                    h.sendCommand(list.get(i).command());
                    h.notify("/" + list.get(i).command());
                }
            }
            wasDown[i] = down;
        }
    }
}
