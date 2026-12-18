package com.hybridengine.lite;

import java.lang.reflect.Method;

/**
 * LWJGL 2 (Minecraft 1.12.2 ve öncesi) için tuş yoklaması: GLFW kodlarını (KeyNames) LWJGL 2 klavye kodlarına
 * çevirir, org.lwjgl.input.Keyboard / Mouse sınıflarını yansıma ile çağırır (LWJGL 3'te bu sınıflar yoktur).
 */
public final class LiteKeys {
    private static Method key, mouse;
    private static boolean tried;

    private LiteKeys() {}

    /** GLFW tuş kodu -> LWJGL 2 kodu; bilinmeyen: -1. Fare (negatif kod) değişmeden döner. */
    static int toLwjgl2(int glfw) {
        if (glfw < 0) return glfw;
        if (glfw >= '1' && glfw <= '9') return 2 + (glfw - '1');  // KEY_1 = 2
        if (glfw == '0') return 11;
        if (glfw >= 290 && glfw <= 299) return 59 + (glfw - 290);  // F1-F10 = 59-68
        if (glfw == 300) return 87;  // F11
        if (glfw == 301) return 88;  // F12
        if (glfw >= 'A' && glfw <= 'Z') return LETTERS[glfw - 'A'];
        return switch (glfw) {
            case 340 -> 42;   // LSHIFT
            case 341 -> 29;   // LCONTROL
            case 342 -> 56;   // LMENU
            case 344 -> 54;   // RSHIFT
            case 345 -> 157;  // RCONTROL
            case 346 -> 184;  // RMENU
            case 258 -> 15;   // TAB
            case 280 -> 58;   // CAPITAL
            case 96 -> 41;    // GRAVE
            default -> -1;
        };
    }

    private static final int[] LETTERS = {30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22,
            47, 17, 45, 21, 44};

    /** Tuş ya da fare düğmesi basılı mı (LWJGL 2 yoksa false). */
    public static boolean down(int glfw) {
        if (glfw == Integer.MIN_VALUE) return false;
        if (!tried) {
            tried = true;
            try {
                ClassLoader l = LiteKeys.class.getClassLoader();
                key = Class.forName("org.lwjgl.input.Keyboard", false, l).getMethod("isKeyDown", int.class);
                mouse = Class.forName("org.lwjgl.input.Mouse", false, l).getMethod("isButtonDown", int.class);
            } catch (Throwable t) {
                key = mouse = null;
            }
        }
        try {
            if (glfw < 0) return mouse != null && (boolean) mouse.invoke(null, -glfw - 1);
            int c = toLwjgl2(glfw);
            return c >= 0 && key != null && (boolean) key.invoke(null, c);
        } catch (Throwable t) {
            return false;
        }
    }
}
