package com.hybridengine;

/** 7.8: entity'ye mixin ile eklenen, paralel çıkarılmış render durumu yuvası (EntityMixin). */
public interface ExtractSlot {
    Object hybridengine$xState();

    Object hybridengine$xRenderer();

    long hybridengine$xFrame();

    void hybridengine$xSet(Object state, Object renderer, long frame);
}
