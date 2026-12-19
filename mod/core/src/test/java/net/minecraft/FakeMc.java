package net.minecraft;

import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/** LiteTest için sahte Minecraft sınıfları (intermediary adlarıyla): yalnızca yansıma çözümünü sınar. */
public final class FakeMc {
    public static final List<String> LOG = new ArrayList<>();

    private FakeMc() {}
}

interface class_1275 {
    class_2561 method_5477();
}

interface class_5568 {
    UUID method_5667();
}

class class_1297 implements class_1275, class_5568 {
    public class_2561 method_5477() {
        return class_2561.method_43470("Steve");
    }

    public UUID method_5667() {
        return new UUID(1, 2);
    }
}

class class_746 extends class_1297 {
    void method_3142(String s) {
        FakeMc.LOG.add("eski sohbet " + s);
    }
}

interface class_2561 {
    String method_10851();

    static class_2561 method_43470(String s) {
        return () -> s;
    }
}

class class_327 {}

class class_332 {
    void method_51433(class_327 font, String text, int x, int y, int color, boolean shadow) {
        FakeMc.LOG.add("ciz " + text + " " + x + "," + y + " " + Integer.toHexString(color) + " " + shadow);
    }

    void method_25294(int x1, int y1, int x2, int y2, int color) {  // fill (7.6 filigran)
        FakeMc.LOG.add("doldur " + x1 + "," + y1 + "-" + x2 + "," + y2 + " " + Integer.toHexString(color));
    }
}

class class_640 {
    int method_2959() {
        return 42;
    }
}

class class_634 {
    void method_45730(String cmd) {
        FakeMc.LOG.add("komut " + cmd);
    }

    class_640 method_2871(UUID id) {
        return id.equals(new UUID(1, 2)) ? new class_640() : null;
    }
}

class class_329 {
    void method_1758(class_2561 t, boolean tint) {
        FakeMc.LOG.add("eylem " + t.method_10851());
    }
}

class class_1041 {
    long method_4490() {
        return 77L;
    }

    int method_4502() {  // getScaledHeight (7.6 filigran)
        return 240;
    }
}

class class_340 {
    boolean method_53536() {
        return false;
    }
}

class class_315 {}

class class_437 {}

class class_310 {
    private static final class_310 INSTANCE = new class_310();
    class_437 field_1755;
    class_746 field_1724 = new class_746();
    class_327 field_1772 = new class_327();
    class_329 field_1705 = new class_329();
    class_315 field_1690 = new class_315();
    private final class_1041 window = new class_1041();
    private final class_634 net = new class_634();
    private final class_340 dbg = new class_340();

    static class_310 method_1551() {
        return INSTANCE;
    }

    class_1041 method_22683() {
        return window;
    }

    class_634 method_1562() {
        return net;
    }

    class_340 method_53526() {
        return dbg;
    }
}
