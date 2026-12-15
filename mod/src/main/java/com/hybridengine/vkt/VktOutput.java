package com.hybridengine.vkt;

/** Sodium ChunkBuildOutput'a eklenen alan (mixin ile). null: bu derleme yakalama yapmadı (hat kapalıydı). */
public interface VktOutput {
    CapturedFaces hybridengine$faces();

    void hybridengine$setFaces(CapturedFaces faces);
}
