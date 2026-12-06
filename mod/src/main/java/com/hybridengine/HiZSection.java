package com.hybridengine;

/** 6.1: Sodium RenderSection'a mixin ile eklenen Hi-Z durumu (ardışık gizli sonuç sayısı + son test karesi). */
public interface HiZSection {
    int hybridengine$streak();

    long hybridengine$testedFrame();

    void hybridengine$setResult(int streak, long frame);
}
