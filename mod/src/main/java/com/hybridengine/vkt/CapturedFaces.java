package com.hybridengine.vkt;

/** Bir bölüm derlemesinde yakalanan yüzler (derleme iş parçacığında oluşur, render thread'inde yüklenir). */
public record CapturedFaces(int originX, int originY, int originZ, int[] palette, int nPal, long[] compact, int nCompact,
                            long[] wide, int nWide) {
    public static final CapturedFaces EMPTY = new CapturedFaces(0, 0, 0, new int[0], 0, new long[0], 0, new long[0], 0);

    public int faces() {
        return nCompact + nWide;
    }
}
