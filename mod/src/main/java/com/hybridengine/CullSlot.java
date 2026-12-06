package com.hybridengine;

/** Entity'ye mixin ile eklenen alanlar: AVX2 maskesindeki sırası ve son görüldüğü kare. */
public interface CullSlot {
    int hybridengine$slot();

    long hybridengine$slotFrame();

    void hybridengine$setSlot(int slot, long frame);

    long hybridengine$seenFrame();

    void hybridengine$setSeenFrame(long frame);
}
