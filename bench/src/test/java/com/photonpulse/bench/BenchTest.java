package com.photonpulse.bench;

import static org.junit.jupiter.api.Assertions.*;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import org.junit.jupiter.api.Test;

class BenchTest {
    @Test
    void sceneSegmentsAndTotal() {
        assertEquals(60.0, Scene.totalSeconds(), 1e-9);
        assertEquals(0, Scene.segment(0));
        assertEquals(0, Scene.segment(14.999));
        assertEquals(1, Scene.segment(15));
        assertEquals(2, Scene.segment(35));
        assertEquals(3, Scene.segment(60));
    }

    @Test
    void poseIsTimeBasedAndDeterministic() {
        assertArrayEquals(Scene.pose(-5), Scene.pose(0), 1e-12);
        assertArrayEquals(Scene.pose(37.25), Scene.pose(37.25), 1e-12);
        double[] fly = Scene.pose(35 + 10);  // 10 s uçuş = 100 blok +X
        assertEquals(Scene.CX + 100, fly[0], 1e-9);
        assertEquals(-90.0, fly[3], 1e-9);
    }

    @Test
    void orbitLooksAtCentre() {
        for (double t = 15; t < 35; t += 1.7) {
            double[] p = Scene.pose(t);
            double r = Math.hypot(p[0] - Scene.CX, p[2] - Scene.CZ);
            assertEquals(Scene.ORBIT_R, r, 1e-9);
            double yaw = Math.toRadians(p[3]);
            double dx = -Math.sin(yaw), dz = Math.cos(yaw);  // Minecraft bakış yönü
            assertEquals(Scene.CX, p[0] + dx * r, 1e-6);
            assertEquals(Scene.CZ, p[2] + dz * r, 1e-6);
        }
    }

    @Test
    void minecraftYawConvention() {
        assertEquals(-90.0, Scene.yawTowards(1, 0), 1e-9);   // +X = doğu
        assertEquals(0.0, Scene.yawTowards(0, 1), 1e-9);     // +Z = güney
        assertEquals(90.0, Scene.yawTowards(-1, 0), 1e-9);   // -X = batı
    }

    @Test
    void stats() {
        double[] ms = new double[1000];
        for (int i = 0; i < ms.length; i++) ms[i] = 10.0;
        ms[0] = 100.0;  // tek takılma
        Stats s = Stats.of(ms, ms.length);
        assertEquals(1000, s.frames);
        assertEquals(10.09, s.seconds, 1e-9);
        assertEquals(1000 / 10.09, s.avgFps, 1e-9);
        assertEquals(10.0, s.p50Ms, 1e-9);
        assertEquals(10.0, s.p99Ms, 1e-9);
        assertEquals(1000.0 / ((100 + 9 * 10) / 10.0), s.low1Fps, 1e-9);  // en yavaş 10 kare
        assertEquals(10.0, s.low01Fps, 1e-9);                             // en yavaş 1 kare = 100 ms
        assertEquals(0, Stats.of(new double[0], 0).frames);
    }

    @Test
    void reportJson() {
        Map<String, String> info = new LinkedHashMap<>();
        info.put("glRenderer", "llvmpipe \"x\"\n");
        Map<String, String> set = new LinkedHashMap<>();
        set.put("renderDistance", "12");
        Stats s = Stats.of(new double[] {5, 5}, 2);
        String j = Report.json(info, set, List.<String[]>of(new String[] {"hybridengine", "7.1.2"}), Scene.NAMES, Scene.SECONDS,
                new Stats[] {s, s, s}, s, null);
        assertTrue(j.contains("\"schema\": \"pplbench/1\""));
        assertTrue(j.contains("\"glRenderer\": \"llvmpipe \\\"x\\\"\\n\""));
        assertTrue(j.contains("\"avgFps\": 200.000"));
        assertTrue(j.contains("{\"id\": \"hybridengine\", \"version\": \"7.1.2\"}"));
        assertFalse(j.contains("\"error\""));
        assertTrue(Report.json(info, set, List.of(), new String[0], new double[0], new Stats[0], s, "zaman").contains("\"error\": \"zaman\""));
    }
}
