package com.hybridengine.core;

/**
 * Ekran tazeleme hızı geçersiz kılması. Android'deki GLFW taklidi (Zalith/Pojav glfwstub) glfwGetVideoMode'da her
 * zaman 60 Hz döndürür; 120/144 Hz telefonda sunum sınırı bu yüzden ekrana yalnızca 60 kare gönderiyordu.
 * PPL Android istemcisi gerçek hızı {@code -Dhybridengine.displayHz=<Hz>} ile geçer (en yüksek tazeleme modu).
 */
public final class DisplayHz {
    private DisplayHz() {}

    public static final String PROPERTY = "hybridengine.displayHz";

    /** Geçerli değer (30-1000 Hz, ondalık yuvarlanır) ya da 0 (yok/geçersiz: GLFW'nin değeri kullanılır). */
    public static int parse(String s) {
        if (s == null || s.isBlank()) return 0;
        try {
            long hz = Math.round(Double.parseDouble(s.trim()));
            return hz >= 30 && hz <= 1000 ? (int) hz : 0;
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    /** Sistem özelliğinden okunan geçersiz kılma ya da 0. */
    public static int override() {
        return parse(System.getProperty(PROPERTY));
    }
}
