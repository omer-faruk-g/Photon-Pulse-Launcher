package com.hybridengine.core;

/**
 * Launcher'daki valid_zoom_key ile aynı tuş adları -> GLFW kodu. Fare düğmeleri negatif: MOUSE3 = -3 (GLFW 2).
 * Bilinmeyen ya da boş ad: Integer.MIN_VALUE.
 */
public final class KeyNames {
    private KeyNames() {}

    public static int code(String k) {
        if (k == null || k.isEmpty()) return Integer.MIN_VALUE;
        if (k.length() == 1) {
            char c = k.charAt(0);
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : Integer.MIN_VALUE;
        }
        if (k.length() <= 3 && k.charAt(0) == 'F') {
            try {
                int n = Integer.parseInt(k.substring(1));
                if (n >= 1 && n <= 12 && k.equals("F" + n)) return 289 + n;  // GLFW_KEY_F1 = 290
            } catch (NumberFormatException ignored) {
                return Integer.MIN_VALUE;
            }
            return Integer.MIN_VALUE;
        }
        return switch (k) {
            case "LEFT_SHIFT" -> 340;
            case "LEFT_CONTROL" -> 341;
            case "LEFT_ALT" -> 342;
            case "RIGHT_SHIFT" -> 344;
            case "RIGHT_CONTROL" -> 345;
            case "RIGHT_ALT" -> 346;
            case "TAB" -> 258;
            case "CAPS_LOCK" -> 280;
            case "GRAVE_ACCENT" -> 96;
            case "MOUSE3" -> -3;
            case "MOUSE4" -> -4;
            case "MOUSE5" -> -5;
            default -> Integer.MIN_VALUE;
        };
    }

    /** Tuş ya da fare düğmesi basılı mı (GLFW yoklaması; olay geri çağrısı kurmaz). */
    public static boolean down(long window, int code) {
        if (window == 0 || code == Integer.MIN_VALUE) return false;
        if (code < 0) return org.lwjgl.glfw.GLFW.glfwGetMouseButton(window, -code - 1) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
        return org.lwjgl.glfw.GLFW.glfwGetKey(window, code) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
    }
}
