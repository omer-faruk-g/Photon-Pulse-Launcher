package com.hybridengine.core;

import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GLCapabilities;

/**
 * v5.0: OpenGL adaptörlerinin (1.21.4, 1.21.7-1.21.8, 1.21.11) FeatureGate'e verdiği GL bilgisi. Yalnızca GL bağlamı
 * olan render thread'inden ve yalnızca çizici OpenGL iken çağrılır (VulkanMod'da bu sınıf hiç yüklenmez).
 */
public final class GlQuery {
    private GlQuery() {}

    public static FeatureGate.GlInfo read() {
        try {
            String v = GL11.glGetString(GL11.GL_VERSION), r = GL11.glGetString(GL11.GL_RENDERER);
            int[] mm = GraphicsBackendDetector.parseGlVersion(v);
            int extra = 0;
            try {
                GLCapabilities c = GL.getCapabilities();
                if (c.GL_ARB_copy_image && c.GL_ARB_texture_storage) extra |= FeatureGate.CAP_GL_COPY_IMAGE;
                if (c.GL_ARB_compute_shader && c.GL_ARB_shader_storage_buffer_object) extra |= FeatureGate.CAP_GL_COMPUTE;
            } catch (IllegalStateException e) {
                // bu thread'de yetenek tablosu yok: yalnızca sürüm numarasına göre karar verilir
            }
            return new FeatureGate.GlInfo(mm[0], mm[1], extra, r == null ? "" : r);
        } catch (Throwable t) {
            ClientBoot.LOG.warn("GL bilgisi okunamadi: {}", t.toString());
            return FeatureGate.GlInfo.NONE;
        }
    }
}
