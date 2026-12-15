package com.hybridengine;

import java.io.IOException;
import java.io.InputStream;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

/**
 * Java <-> engine.dll köprüsü. Minecraft sınıflarına bağımlı değildir (Minecraft'sız test edilebilir).
 * Veri yolu: tek bir Direct ByteBuffer; C++ aynı belleğe doğrudan yazar (sıfır kopya).
 */
public final class NativeBridge {
    /** Paylaşılan bellek boyutu: [int32 uzunluk][UTF-8 HUD metni]. */
    public static final int SHARED_BYTES = 256;

    private NativeBridge() {}

    /** Paylaşılan belleği bağlar ve gömülü boot.lua'yı çalıştırır. 0 = başarı. */
    public static native int init(ByteBuffer shared);

    /** Lua durumunu kapatır. */
    public static native int shutdown();  // dönüş: geri bırakılan HW_* adımları

    /**
     * Süreç önceliği HIGH, çağıran thread HIGHEST, en hızlı çekirdek ipucu, güç kısıtlaması kapalı, 0.5 ms zamanlayıcı.
     * Render thread'inden bir kez çağır. Dönüş: başarılı adımların bit maskesi (HW_* sabitleri).
     */
    public static native int hwBoost();

    public static final int HW_PRIORITY = 1, HW_THREAD = 2, HW_CORE = 4, HW_NO_THROTTLE = 8, HW_TIMER = 16,
            HW_PERIOD = 32;  // timeBeginPeriod(1) / timeEndPeriod(1)

    /**
     * GL_RENDERER metnini {@code out}'a (HUD yerleşimi) yazar; {@code vsyncOff} ise ve swap interval 0 değilse
     * wglSwapIntervalEXT(0) ile zorlar. GL bağlamı olan Render thread'inden çağır.
     * Dönüş: &gt;=0 swap interval, -1 GL bağlamı yok, -2 glGetString yok, -3 buffer geçersiz.
     */
    public static native int renderProbe(ByteBuffer out, boolean vsyncOff);

    /** 1 = AVX2+FMA culling yolu, 2 = NEON (ARM64), 0 = skaler yol. */
    public static native int cpuPath();

    /**
     * v5.0 grafik arka ucu seçimi (native/src/gfx_jni.cpp). kind: 1 OpenGL, 2 Vulkan, 3 VulkanMod. probeVulkan: oyun
     * Vulkan'da çalışıyorsa sürücü yoklanır. out: direct buffer, sıfır sonlu UTF-8 JSON. Dönüş: izinli bitler, <0 hata.
     */
    public static native int gfxSelect(int kind, int requested, int glMajor, int glMinor, int glExtra, String glRenderer,
                                       String deviceName, boolean probeVulkan, ByteBuffer out);

    /** Frustum buffer boyutu: 4 x 8 float (nx, ny, nz, d; 6 düzlem + 2 dolgu). */
    public static final int FRUSTUM_BYTES = 128;

    /**
     * AABB frustum culling. {@code boxes}: 6 ardışık float dizisi (minX,minY,minZ,maxX,maxY,maxZ),
     * her biri {@code stride} eleman; stride 16'nın katı. {@code mask} bit i = 1 → kutu i görünür.
     * Dönüş: yazılan bayt sayısı ya da negatif hata kodu.
     */
    public static native int cull(ByteBuffer frustum, ByteBuffer boxes, int count, ByteBuffer mask);

    /** v7.1 pil: (prizde ? 1 : 0) &lt;&lt; 8 | yüzde; -1 bilinmiyor/pil yok (yalnızca Windows'ta dolu). */
    public static native int powerStatus();

    // ---- v7.1 hibrit Vulkan arazi hattı (native/src/vkt/vkt_jni.cpp). Hepsi render thread'inden (GL bağlamı). ----
    /** vktInit flags: GL semaforu olsa da CPU çiti; CPU (yazılım) Vulkan sürücüsüne izin. */
    public static final int VKT_FENCE = 1, VKT_SOFTWARE = 2;
    /** vktFrame parametre tamponu (bayt) ve vktStats çıktı tamponu (bayt). */
    public static final int VKT_FRAME_BYTES = 160, VKT_STATS_BYTES = 80;
    /** Native hat bu platformda yok (macOS/Android ya da glslang'sız derleme). */
    public static final int VKT_UNSUPPORTED = -100;

    /**
     * Vulkan cihazını açar ve GL paylaşımını hazırlar. glGetProcAddress: GLFW.Functions.GetProcAddress.
     * cacheDir: VkPipelineCache klasörü (UTF-8). out: direct buffer, sıfır sonlu JSON (neden, cihaz, VRAM...).
     * Dönüş: 0 hazır; &gt;0 InitCode; -3 GL paylaşımı yok; {@link #VKT_UNSUPPORTED}.
     */
    public static native int vktInit(long glGetProcAddress, String cacheDir, int flags, ByteBuffer out);
    public static native void vktShutdown();
    /** uv: count x (u0 v0 u1 v1) float, yerel bayt sırası. */
    public static native int vktSprites(ByteBuffer uv, int count, float shrinkU, float shrinkV);
    public static native int vktAtlas(int width, int height, int levels);
    /** data: FacePacker.writeUpload yerleşimi (8 bayt hizalı direct buffer). Dönüş 0 ya da -hata. */
    public static native int vktUpload(long key, int ox, int oy, int oz, ByteBuffer data, int nPal, int nCompact, int nWide);
    public static native boolean vktRemove(long key);
    public static native void vktClear();
    /** O an bağlı FBO'ya Vulkan arazisini bindirir. params: {@link #VKT_FRAME_BYTES}. */
    public static native int vktFrame(ByteBuffer params, int glAtlas, int glLight, boolean atlasDirty);
    public static native int vktStats(ByteBuffer out);

    /** {@link SpscRing} tamponundaki yayınlanmış kayıtları C++'ta tüketir. Dönüş: kayıt sayısı, &lt;0 hata. */
    public static native int ringDrain(ByteBuffer ring);

    /** Tipin son tüketilen değeri (ringDrain ile aynı thread'den çağır). */
    public static native double ringLast(int type);

    // ---- LOD kontrolcüsü (native/src/controller.h ile aynı yerleşim) ----
    /** Halka kayıt tipleri (controller.lua ile aynı). */
    public static final int REC_FRAME_MS = 1, REC_TARGET_MS = 2;
    public static final int CTL_LOD = 0, CTL_EMA = 8, CTL_FRAMES = 16, CTL_ERROR = 20, CTL_BYTES = 64;
    /** Kare istatistikleri (2 s'lik pencere, seqlock): p50/p99/max ms, ortalama FPS, seq. */
    public static final int CTL_P50 = 24, CTL_P99 = 28, CTL_MAX = 32, CTL_FPS = 36, CTL_STAT_SEQ = 40;
    /** Baskı 0-3 (ani kare süresi artışı), gerçek 1% low (ms, seqlock içinde), arka plan kısıcı sayaçları. */
    public static final int CTL_PRESSURE = 44, CTL_LOW1 = 48, CTL_BG_THROTTLED = 52, CTL_BG_SUSPENDED = 56;
    /** {@link #readStats} çıktı dizisi indeksleri. */
    public static final int STAT_P50 = 0, STAT_P99 = 1, STAT_MAX = 2, STAT_FPS = 3, STAT_LOW1 = 4, STAT_COUNT = 5;

    private static final VarHandle INT =
            MethodHandles.byteBufferViewVarHandle(int[].class, ByteOrder.nativeOrder());

    /**
     * controller.lua'yı yükler ve native worker thread'ini başlatır; worker {@code ring}'i tüketip {@code state}'e yazar.
     * {@code state}: {@link #allocateAligned}({@link #CTL_BYTES}). Dönüş: 0 başarı, &lt;0 hata.
     * Sonrasında aynı halka için {@link #ringDrain} çağrılmamalı (tek tüketici).
     */
    public static native int controllerStart(ByteBuffer ring, ByteBuffer state);

    /** Worker'ı durdurur ve bekler. */
    public static native void controllerStop();

    /** Worker'ın yayınladığı LOD (acquire okuma; tahsis yok, JNI geçişi yok). */
    public static int lod(ByteBuffer state) {
        return (int) INT.getAcquire(state, CTL_LOD);
    }

    /** Son EMA kare süresi (ms); lod()'dan sonra okununca o LOD ile tutarlıdır. */
    public static double emaMs(ByteBuffer state) {
        return state.getDouble(CTL_EMA);
    }

    /** Worker'ın tükettiği kayıt sayısı. */
    public static int frames(ByteBuffer state) {
        return (int) INT.getAcquire(state, CTL_FRAMES);
    }

    /** 0 = çalışıyor, &lt;0 = Lua hatası (kontrolcü durdu). */
    public static int controllerError(ByteBuffer state) {
        return (int) INT.getAcquire(state, CTL_ERROR);
    }

    /** İstatistik pencere sayacı: 0 = henüz yok, her pencerede +2 (tek = worker yazıyor). */
    public static int statsSeq(ByteBuffer state) {
        return (int) INT.getAcquire(state, CTL_STAT_SEQ);
    }

    /**
     * Seqlock okuma: tutarlı kopya alınırsa {@code out}'u (STAT_COUNT eleman) doldurur ve seq'i döner.
     * Worker o an yazıyorsa veya henüz pencere yoksa 0 döner, {@code out} değişmez. Tahsis yok.
     */
    public static int readStats(ByteBuffer state, float[] out) {
        int s1 = statsSeq(state);
        if (s1 == 0 || (s1 & 1) != 0) return 0;
        float p50 = state.getFloat(CTL_P50), p99 = state.getFloat(CTL_P99);
        float max = state.getFloat(CTL_MAX), fps = state.getFloat(CTL_FPS), low1 = state.getFloat(CTL_LOW1);
        VarHandle.loadLoadFence();  // alan okumaları ikinci seq okumasından önce tamamlansın
        if ((int) INT.getOpaque(state, CTL_STAT_SEQ) != s1) return 0;
        out[STAT_P50] = p50;
        out[STAT_P99] = p99;
        out[STAT_MAX] = max;
        out[STAT_FPS] = fps;
        out[STAT_LOW1] = low1;
        return s1;
    }

    /** Baskı seviyesi 0-3: hedeften bağımsız ani yavaşlama (controller.lua hızlı/yavaş EMA oranı). Acquire okuma. */
    public static int pressure(ByteBuffer state) {
        return (int) INT.getAcquire(state, CTL_PRESSURE);
    }

    /** Arka plan kısıcının o an kıstığı süreç sayısı (gösterim). */
    public static int bgThrottled(ByteBuffer state) {
        return (int) INT.getOpaque(state, CTL_BG_THROTTLED);
    }

    /** Arka plan kısıcının askıya aldığı süreç sayısı (gösterim). */
    public static int bgSuspended(ByteBuffer state) {
        return (int) INT.getOpaque(state, CTL_BG_SUSPENDED);
    }

    /**
     * Arka plan süreç kısıcı (yalnızca açılışta bir kez). {@code eco}/{@code suspend}: virgülle ayrılmış exe adları;
     * {@code statePath}: çökme kurtarma dosyası; {@code state}: ctlState (sayaçlar). Önceki çalışmadan kalan
     * kısıtları geri alır, ön plan izleme thread'ini başlatır. Dönüş: &lt;0 hata, aksi halde
     * (geri alınan &lt;&lt; 8) | kabul edilen ad sayısı.
     */
    public static native int bgStart(String eco, String suspend, String statePath, ByteBuffer state);

    /**
     * Windows: masaüstüne {@code name}.lnk kısayolu (IShellLinkW). 0 = başarı, aksi halde HRESULT/hata kodu.
     * Linux'ta native karşılığı yok (-100); kısayol Java tarafında .desktop dosyasıyla yapılır.
     */
    public static native int createShortcut(String target, String workDir, String name);

    /**
     * accounts.bin içeriğini çözer (launcher ile aynı vault kodu: Windows DPAPI, Linux ChaCha20-Poly1305).
     * Yalnızca ana menüdeki hesap ekranı açılırken çağrılır. Çözülemezse null.
     */
    public static native byte[] vaultOpen(byte[] blob);

    /** İzleme thread'ini durdurur ve tüm süreçleri geri alır ({@link #shutdown} da çağırır). */
    public static native void bgStop();

    /** 64 bayt (cache line) hizalı direct buffer. allocateDirect hizayı garanti etmez. Sadece başlangıçta çağır. */
    public static ByteBuffer allocateAligned(int bytes) {
        return ByteBuffer.allocateDirect(bytes + 63).alignedSlice(64).limit(bytes).slice()
                .order(ByteOrder.nativeOrder());
    }

    /** {@code sections} kutu için SoA buffer boyutu (stride 16'ya yuvarlanır). */
    public static int boxesBytes(int sections) {
        int stride = (sections + 15) & ~15;
        return stride * 6 * Float.BYTES;
    }

    /** Native tarafın kullandığı bayt sırasıyla (x64: little-endian) direct buffer ayırır. */
    public static ByteBuffer allocateShared() {
        return ByteBuffer.allocateDirect(SHARED_BYTES).order(ByteOrder.nativeOrder());
    }

    /** HUD metnini okur. Yalnızca değiştiğinde çağrılmalı (String tahsis eder). */
    public static String readHud(ByteBuffer shared) {
        int len = shared.getInt(0);
        if (len <= 0 || len > SHARED_BYTES - 4) return "";
        byte[] tmp = new byte[len];
        shared.get(4, tmp);
        return new String(tmp, StandardCharsets.UTF_8);
    }

    /** Pojav / Zalith gibi Android başlatıcılarında true (JVM bionic üzerinde, os.name yine "Linux"). */
    public static boolean isAndroid() {
        return System.getenv("ANDROID_ROOT") != null || System.getenv("POJAV_NATIVEDIR") != null
                || java.nio.file.Files.isRegularFile(java.nio.file.Path.of("/system/build.prop"));
    }

    /** Bu işletim sistemi/mimari için jar içindeki motor kütüphanesi; desteklenmiyorsa null. */
    public static String nativeResource() {
        return nativeResourceFor(System.getProperty("os.name", ""), System.getProperty("os.arch", ""), isAndroid());
    }

    /** Saf eşleme (CoreTest): os.name / os.arch / Android -> jar içi yol ya da null. */
    public static String nativeResourceFor(String osName, String osArch, boolean android) {
        String os = osName.toLowerCase(java.util.Locale.ROOT);
        String arch = osArch.toLowerCase(java.util.Locale.ROOT);
        boolean arm64 = arch.equals("aarch64") || arch.equals("arm64");
        // v4.0: Android (Pojav / Zalith, bionic) ARM64. Masaüstü Linux ARM64 için ayrı derleme yok.
        if (arm64 && android) return "/natives/android-arm64/libengine.so";
        // v7.0: macOS Universal dylib (arm64 NEON + x86_64 AVX2 dilimleri tek dosyada).
        if (os.startsWith("mac") && (arm64 || arch.equals("x86_64") || arch.equals("amd64")))
            return "/natives/macos/libhybridengine.dylib";
        if (!arch.equals("amd64") && !arch.equals("x86_64")) return null;
        if (os.startsWith("windows")) return "/natives/win64/engine.dll";
        if (os.startsWith("linux")) return "/natives/linux64/libengine.so";
        return null;
    }

    /**
     * Motor kütüphanesini (Windows: engine.dll, Linux: libengine.so, macOS: libhybridengine.dylib) jar içinden {@code dir} klasörüne çıkarır ve yükler.
     * Diskteki kopya birebir aynıysa yeniden yazmaz. Desteklenmeyen OS/mimaride IOException (oyun motorsuz açılır).
     */
    public static Path extractAndLoad(Path dir) throws IOException {
        String res = nativeResource();
        if (res == null)
            throw new IOException("Desteklenmeyen platform: " + System.getProperty("os.name") + " / " + System.getProperty("os.arch"));
        byte[] dll;
        try (InputStream in = NativeBridge.class.getResourceAsStream(res)) {
            if (in == null) throw new IOException("Jar icinde " + res + " yok");
            dll = in.readAllBytes();
        }
        // Android: oyun klasörü paylaşılan depolamada (noexec) olabilir; .so uygulamanın iç önbelleğine
        // (Pojav/Zalith java.io.tmpdir'i oraya ayarlar) çıkarılır, oradan yüklenebilir.
        if (isAndroid()) {
            String tmp = System.getProperty("java.io.tmpdir");
            if (tmp != null && !tmp.isBlank()) dir = Path.of(tmp).resolve("hybridengine");
        }
        Files.createDirectories(dir);
        Path target = dir.resolve(res.substring(res.lastIndexOf('/') + 1));
        boolean same = Files.isRegularFile(target)
                && Files.size(target) == dll.length
                && Arrays.equals(Files.readAllBytes(target), dll);
        if (!same) Files.write(target, dll);
        System.load(target.toAbsolutePath().toString());
        return target;
    }
}
