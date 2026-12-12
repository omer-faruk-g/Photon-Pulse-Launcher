package com.hybridengine.core;

/**
 * Sol/sağ tık sayacı (son 1 saniye), yeni adaptörler için: fare düğmeleri her karede GLFW ile yoklanır (mixin yok).
 * 1.21.7-1.21.8 kendi mixin tabanlı sayacını kullanır (hud/CpsCounter).
 */
public final class CpsMeter {
    private final long[] left = new long[64], right = new long[64];
    private int li, ri;
    private boolean lDown, rDown;

    public void frame(long window) {
        if (window == 0) return;
        long now = System.nanoTime();
        boolean l = org.lwjgl.glfw.GLFW.glfwGetMouseButton(window, 0) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
        boolean r = org.lwjgl.glfw.GLFW.glfwGetMouseButton(window, 1) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
        if (l && !lDown) left[li++ & 63] = now;
        if (r && !rDown) right[ri++ & 63] = now;
        lDown = l;
        rDown = r;
    }

    public int left() {
        return count(left);
    }

    public int right() {
        return count(right);
    }

    private static int count(long[] a) {
        long cut = System.nanoTime() - 1_000_000_000L;
        int n = 0;
        for (long t : a)
            if (t != 0 && t > cut) n++;
        return n;
    }
}
