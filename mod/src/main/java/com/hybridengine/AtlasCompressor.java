package com.hybridengine;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

import com.hybridengine.core.Bc7;
import com.hybridengine.core.TexturePolicy;
import com.hybridengine.mixin.GlTextureAccessor;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.textures.GpuTexture;

import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL12;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL21;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GLCapabilities;
import org.lwjgl.system.MemoryUtil;

/**
 * 7.5 doku akışı + BC7. Blok atlası yüklendiğinde (kaynak paketi yükleme ekranı, TextureAtlas.upload sonu) büyük
 * atlaslar ({@link TexturePolicy}) BC7'ye çevrilir: VRAM 4'te 1, doku okuma bant genişliği de aynı oranda düşer
 * (büyük paketlerde GPU'nun doku önbelleği daha çok isabet eder, VRAM taşmasından gelen takılmalar kalkar).
 * <ol>
 * <li>Her mip seviyesi 256 satırlık şeritler hâlinde okunur (glReadPixels, bellek şerit kadar), şeritler iş
 * parçacığı havuzunda paralel kodlanır, biten şerit hemen yeni (sıkıştırılmış) dokuya yüklenir: akış boru hattı.</li>
 * <li>VRAM bütçesi: sürücü boş belleği bildiriyorsa ve atlas sığmıyorsa en büyük seviye GPU'ya hiç yüklenmez.</li>
 * <li>Hepsi bitince GlTexture'ın GL adı yenisiyle değiştirilir, eski RGBA doku silinir. Sodium ve vanilla her karede
 * glId() ile bağladığı için başka değişiklik gerekmez.</li>
 * <li>Animasyonlu dokular (su, lav, ateş) sonraki her yüklemede yakalanır ({@link #write}): blok hizalı bölge
 * doğrudan, hizasız küçük mip bölgeleri tutulan sıkıştırılmış veriden çözülüp yeniden kodlanarak güncellenir.</li>
 * </ol>
 * Hata ya da destek yoksa (BPTC yok: macOS, bazı mobil sürücüler) hiçbir şey değişmez. Render thread'i.
 */
public final class AtlasCompressor {
    private AtlasCompressor() {}

    private static final int BC7 = 0x8E8C;  // GL_COMPRESSED_RGBA_BPTC_UNORM
    private static final int BAND = 256;    // satır (4'ün katı)
    private static final long KEEP_MAX = 4L * 1024 * 1024;  // bu kadar doku pikseline kadar seviyeler RAM'de tutulur
    private static final int GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX = 0x9049, TEXTURE_FREE_MEMORY_ATI = 0x87FC;

    public static TexturePolicy.Mode mode = TexturePolicy.Mode.AUTO;

    private static GlTexture owned;  // sıkıştırılmış atlas (GL adı değiştirilmiş)
    private static int skip, levels;
    private static int[] lw, lh;
    private static byte[][] keep;    // seviye başına sıkıştırılmış veri (küçük seviyeler; hizasız güncellemeler için)
    private static boolean writeFailed;
    private static ExecutorService pool;
    private static final Bc7.Scratch scratch = new Bc7.Scratch();
    private static final int[] block = new int[16];
    public static String status = "kapali";
    public static long writes, dropped;

    /** TextureAtlas.upload sonu (yalnızca blok atlası). */
    public static void onUpload(GpuTexture tex) {
        owned = null;
        keep = null;
        writeFailed = false;
        if (!(tex instanceof GlTexture g)) return;
        GLCapabilities c = GL.getCapabilities();
        boolean bptc = c.OpenGL42 || c.GL_ARB_texture_compression_bptc;
        int w = tex.getWidth(0), h = tex.getHeight(0), n = tex.getMipLevels();
        if (!TexturePolicy.compress(mode, w, h, bptc)) {
            status = mode == TexturePolicy.Mode.OFF ? "kapali (ayar)" : !bptc ? "kapali (surucu BC7 desteklemiyor)"
                    : "gerekmedi (" + w + "x" + h + ", kucuk atlas birebir kalir)";
            HybridEngineClient.LOG.info("Doku sikistirma: {}", status);
            return;
        }
        long t0 = System.nanoTime();
        long freeKb = vramFreeKb(c);
        int sk = TexturePolicy.skipTop(w, h, n, freeKb);
        try {
            int id = build(g, w, h, n, sk);
            if (id == 0) return;
            int old = g.glId();
            GlTextureAccessor a = (GlTextureAccessor) g;
            for (int fb : a.hybridengine$fboCache().values()) GlStateManager._glDeleteFramebuffers(fb);
            a.hybridengine$fboCache().clear();
            a.hybridengine$setId(id);
            a.hybridengine$setModesDirty(true);
            GlStateManager._deleteTexture(old);
            owned = g;
            skip = sk;
            levels = n;
            long rgba = 0;
            for (int m = 0; m < n; m++) rgba += 4L * Math.max(1, w >> m) * Math.max(1, h >> m);
            long bc = TexturePolicy.compressedBytes(w, h, n, sk);
            status = String.format("BC7 %dx%d, %d seviye%s | VRAM %.1f MB -> %.1f MB | %.0f ms", w, h, n,
                    sk > 0 ? " (en buyuk seviye VRAM butcesi icin atlandi)" : "", rgba / 1048576.0, bc / 1048576.0,
                    (System.nanoTime() - t0) / 1e6);
            HybridEngineClient.LOG.info("Doku sikistirma: {}", status);
        } catch (Throwable t) {
            status = "kapali (hata: " + t + ")";
            GpuProfile.fallback("Doku sikistirma", t.toString());
        }
    }

    private static int build(GlTexture g, int w, int h, int n, int sk) throws Exception {
        if (pool == null) {
            int th = Math.max(1, Math.min(8, Runtime.getRuntime().availableProcessors() - 1));
            pool = Executors.newFixedThreadPool(th, r -> {
                Thread t = new Thread(r, "HybridEngine-BC7");
                t.setDaemon(true);
                t.setPriority(Thread.NORM_PRIORITY - 1);
                return t;
            });
        }
        GpuProfile.drainErrors();
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prevTex = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        int prevRead = GL11.glGetInteger(GL30.GL_READ_FRAMEBUFFER_BINDING);
        int prevPack = GL11.glGetInteger(GL21.GL_PIXEL_PACK_BUFFER_BINDING);
        int prevUnpack = GL11.glGetInteger(GL21.GL_PIXEL_UNPACK_BUFFER_BINDING);
        int[] pack = {GL11.glGetInteger(GL11.GL_PACK_ALIGNMENT), GL11.glGetInteger(GL11.GL_PACK_ROW_LENGTH),
                GL11.glGetInteger(GL11.GL_PACK_SKIP_ROWS), GL11.glGetInteger(GL11.GL_PACK_SKIP_PIXELS)};
        GL15.glBindBuffer(GL21.GL_PIXEL_PACK_BUFFER, 0);
        GL15.glBindBuffer(GL21.GL_PIXEL_UNPACK_BUFFER, 0);
        GL11.glPixelStorei(GL11.GL_PACK_ALIGNMENT, 4);
        GL11.glPixelStorei(GL11.GL_PACK_ROW_LENGTH, 0);
        GL11.glPixelStorei(GL11.GL_PACK_SKIP_ROWS, 0);
        GL11.glPixelStorei(GL11.GL_PACK_SKIP_PIXELS, 0);

        int id = GL11.glGenTextures();
        int fbo = GL30.glGenFramebuffers();
        int outLevels = n - sk;
        lw = new int[outLevels];
        lh = new int[outLevels];
        keep = new byte[outLevels][];
        boolean ok = false;
        try {
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, id);
            for (int m = 0; m < outLevels; m++) {
                int ww = Math.max(1, w >> (m + sk)), hh = Math.max(1, h >> (m + sk));
                lw[m] = ww;
                lh[m] = hh;
                GL13.nglCompressedTexImage2D(GL11.GL_TEXTURE_2D, m, BC7, ww, hh, 0, (int) Bc7.levelBytes(ww, hh), 0L);
                if ((long) ww * hh <= KEEP_MAX) keep[m] = new byte[(int) Bc7.levelBytes(ww, hh)];
            }
            // Süzgeç/sarma: eski dokudan birebir (Sodium bağlarken GlTexture.flushModeChanges çağırmayabilir).
            int[] par = {GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_TEXTURE_WRAP_S, GL11.GL_TEXTURE_WRAP_T};
            int[] val = new int[par.length];
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, g.glId());
            for (int i = 0; i < par.length; i++) val[i] = GL11.glGetTexParameteri(GL11.GL_TEXTURE_2D, par[i]);
            float bias = GL11.glGetTexParameterf(GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL14.GL_TEXTURE_LOD_BIAS);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, id);
            for (int i = 0; i < par.length; i++) GL11.glTexParameteri(GL11.GL_TEXTURE_2D, par[i], val[i]);
            GL11.glTexParameterf(GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL14.GL_TEXTURE_LOD_BIAS, bias);
            GL11.glTexParameteri(GL11.GL_TEXTURE_2D, GL12.GL_TEXTURE_BASE_LEVEL, 0);
            GL11.glTexParameteri(GL11.GL_TEXTURE_2D, GL12.GL_TEXTURE_MAX_LEVEL, outLevels - 1);
            GL11.glTexParameterf(GL11.GL_TEXTURE_2D, GL12.GL_TEXTURE_MIN_LOD, 0f);
            GL11.glTexParameterf(GL11.GL_TEXTURE_2D, GL12.GL_TEXTURE_MAX_LOD, outLevels - 1);

            GL30.glBindFramebuffer(GL30.GL_READ_FRAMEBUFFER, fbo);
            ArrayDeque<Band> inFlight = new ArrayDeque<>();
            int maxInFlight = 16;
            for (int m = 0; m < outLevels; m++) {
                int ww = lw[m], hh = lh[m];
                GL30.glFramebufferTexture2D(GL30.GL_READ_FRAMEBUFFER, GL30.GL_COLOR_ATTACHMENT0, GL11.GL_TEXTURE_2D, g.glId(), m + sk);
                int st = GL30.glCheckFramebufferStatus(GL30.GL_READ_FRAMEBUFFER);
                if (st != GL30.GL_FRAMEBUFFER_COMPLETE) throw new IllegalStateException("okuma FBO durumu 0x" + Integer.toHexString(st));
                GL11.glReadBuffer(GL30.GL_COLOR_ATTACHMENT0);
                for (int y = 0; y < hh; y += BAND) {
                    int rows = Math.min(BAND, hh - y);
                    ByteBuffer px = MemoryUtil.memAlloc(ww * rows * 4);
                    GL11.glReadPixels(0, y, ww, rows, GL11.GL_RGBA, GL11.GL_UNSIGNED_BYTE, px);
                    Band b = new Band(m, y, ww, rows, px);
                    b.future = pool.submit(b::encode);
                    inFlight.add(b);
                    while (inFlight.size() >= maxInFlight || (!inFlight.isEmpty() && inFlight.peek().future.isDone()))
                        upload(inFlight.poll(), id);
                }
            }
            while (!inFlight.isEmpty()) upload(inFlight.poll(), id);
            int err = GpuProfile.error();
            if (err != GL11.GL_NO_ERROR) throw new IllegalStateException("GL hatasi 0x" + Integer.toHexString(err));
            ok = true;
            return id;
        } finally {
            GL30.glBindFramebuffer(GL30.GL_READ_FRAMEBUFFER, prevRead);
            GL30.glDeleteFramebuffers(fbo);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex);
            GL13.glActiveTexture(prevActive);
            GL15.glBindBuffer(GL21.GL_PIXEL_PACK_BUFFER, prevPack);
            GL15.glBindBuffer(GL21.GL_PIXEL_UNPACK_BUFFER, prevUnpack);
            GL11.glPixelStorei(GL11.GL_PACK_ALIGNMENT, pack[0]);
            GL11.glPixelStorei(GL11.GL_PACK_ROW_LENGTH, pack[1]);
            GL11.glPixelStorei(GL11.GL_PACK_SKIP_ROWS, pack[2]);
            GL11.glPixelStorei(GL11.GL_PACK_SKIP_PIXELS, pack[3]);
            if (!ok) {
                GL11.glDeleteTextures(id);
                keep = null;
            }
        }
    }

    /** Biten şeridi yeni dokuya yükler (render thread, bağlı doku = id). */
    private static void upload(Band b, int id) throws Exception {
        byte[] data = b.future.get();
        MemoryUtil.memFree(b.px);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, id);
        ByteBuffer buf = MemoryUtil.memAlloc(data.length);
        try {
            buf.put(data).flip();
            GL13.glCompressedTexSubImage2D(GL11.GL_TEXTURE_2D, b.level, 0, b.y, b.w, b.rows, BC7, buf);
        } finally {
            MemoryUtil.memFree(buf);
        }
        byte[] k = keep[b.level];
        if (k != null) System.arraycopy(data, 0, k, (b.y >> 2) * ((b.w + 3) >> 2) * 16, data.length);
    }

    /** Okunan bir şerit (iş parçacığında kodlanır). */
    private static final class Band {
        final int level, y, w, rows;
        final ByteBuffer px;
        Future<byte[]> future;

        Band(int level, int y, int w, int rows, ByteBuffer px) {
            this.level = level;
            this.y = y;
            this.w = w;
            this.rows = rows;
            this.px = px.order(ByteOrder.LITTLE_ENDIAN);
        }

        byte[] encode() {
            int bw = (w + 3) >> 2, bh = (rows + 3) >> 2;
            byte[] out = new byte[bw * bh * 16];
            Bc7.Scratch s = new Bc7.Scratch();
            int[] blk = new int[16];
            for (int by = 0; by < bh; by++) {
                for (int bx = 0; bx < bw; bx++) {
                    for (int j = 0; j < 4; j++) {
                        int yy = Math.min(by * 4 + j, rows - 1);
                        for (int i = 0; i < 4; i++) {
                            int xx = Math.min(bx * 4 + i, w - 1);
                            blk[j * 4 + i] = px.getInt((yy * w + xx) * 4);
                        }
                    }
                    Bc7.encode(blk, out, (by * bw + bx) * 16, s);
                }
            }
            return out;
        }
    }

    /** Bu doku sıkıştırılmış atlas mı (GlCommandEncoder.writeToTexture başında). */
    public static boolean owns(GpuTexture t) {
        return owned != null && t == owned;
    }

    /**
     * Animasyon karesi yüklemesi: NativeImage'ın (srcX, srcY) noktasından w x h bölge, atlasın 'mip' seviyesinde
     * (x, y)'ye. Vanilla yüklemesinin yerine geçer (çağıran iptal eder).
     */
    public static void write(NativeImage img, int mip, int x, int y, int w, int h, int srcX, int srcY) {
        int m = mip - skip;
        if (m < 0 || m >= lw.length || writeFailed) {
            dropped++;
            return;
        }
        int ww = lw[m], hh = lh[m];
        int bx0 = x >> 2, by0 = y >> 2, bx1 = (Math.min(x + w, ww) + 3) >> 2, by1 = (Math.min(y + h, hh) + 3) >> 2;
        boolean aligned = (x & 3) == 0 && (y & 3) == 0 && ((w & 3) == 0 || x + w == ww) && ((h & 3) == 0 || y + h == hh);
        byte[] k = keep[m];
        if (!aligned && k == null) {
            dropped++;
            return;
        }
        int bw = bx1 - bx0, bh = by1 - by0, levelBw = (ww + 3) >> 2;
        byte[] out = new byte[bw * bh * 16];
        long ptr = img.getPointer();
        int iw = img.getWidth();
        for (int by = 0; by < bh; by++) {
            for (int bx = 0; bx < bw; bx++) {
                int gbx = bx0 + bx, gby = by0 + by;
                if (!aligned) Bc7.decode(k, (gby * levelBw + gbx) * 16, block);
                for (int j = 0; j < 4; j++) {
                    int py = gby * 4 + j;
                    for (int i = 0; i < 4; i++) {
                        int pxx = gbx * 4 + i;
                        if (pxx >= x && pxx < x + w && py >= y && py < y + h) {
                            block[j * 4 + i] = MemoryUtil.memGetInt(ptr + ((long) (srcY + py - y) * iw + (srcX + pxx - x)) * 4L);
                        } else if (aligned) {  // seviye kenarı: son geçerli pikseli tekrarla
                            int cx = Math.min(pxx, x + w - 1), cy = Math.min(py, y + h - 1);
                            block[j * 4 + i] = MemoryUtil.memGetInt(ptr + ((long) (srcY + cy - y) * iw + (srcX + cx - x)) * 4L);
                        }
                    }
                }
                Bc7.encode(block, out, (by * bw + bx) * 16, scratch);
                if (k != null) System.arraycopy(out, (by * bw + bx) * 16, k, (gby * levelBw + gbx) * 16, 16);
            }
        }
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prevTex = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        int prevUnpack = GL11.glGetInteger(GL21.GL_PIXEL_UNPACK_BUFFER_BINDING);
        if (prevUnpack != 0) GL15.glBindBuffer(GL21.GL_PIXEL_UNPACK_BUFFER, 0);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, owned.glId());
        ByteBuffer buf = MemoryUtil.memAlloc(out.length);
        boolean check = writes < GpuProfile.CHECKS;
        if (check) GpuProfile.drainErrors();
        try {
            buf.put(out).flip();
            int pw = Math.min(bw * 4, ww - bx0 * 4), ph = Math.min(bh * 4, hh - by0 * 4);
            GL13.glCompressedTexSubImage2D(GL11.GL_TEXTURE_2D, m, bx0 * 4, by0 * 4, pw, ph, BC7, buf);
        } finally {
            MemoryUtil.memFree(buf);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex);
            GL13.glActiveTexture(prevActive);
            if (prevUnpack != 0) GL15.glBindBuffer(GL21.GL_PIXEL_UNPACK_BUFFER, prevUnpack);
        }
        writes++;
        if (check) {
            int err = GpuProfile.error();
            if (err != GL11.GL_NO_ERROR) {
                writeFailed = true;
                GpuProfile.fallback("Doku sikistirma (animasyon)", "GL hatasi 0x" + Integer.toHexString(err));
            }
        }
    }

    private static long vramFreeKb(GLCapabilities c) {
        try {
            if (c.GL_NVX_gpu_memory_info) return GL11.glGetInteger(GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX);
            if (c.GL_ATI_meminfo) {
                int[] v = new int[4];
                GL11.glGetIntegerv(TEXTURE_FREE_MEMORY_ATI, v);
                return v[0];
            }
        } catch (Throwable ignored) {
            GpuProfile.drainErrors();
        }
        return 0;
    }
}
