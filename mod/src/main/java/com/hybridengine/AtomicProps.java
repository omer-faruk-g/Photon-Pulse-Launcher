package com.hybridengine;

import java.io.IOException;
import java.io.Writer;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Properties;

/**
 * Ayar dosyasını geçici dosya + yeniden adlandırma ile yazar. Launcher aynı dosyaları (render.properties,
 * hybridengine.properties) okur/yazar; yerinde yazmada launcher yarım dosya görebilirdi. Launcher'ın write_text'i
 * gibi: Windows'ta diğer taraf dosyayı o an açık tutuyorsa yeniden adlandırma kısa aralıklarla tekrar denenir.
 */
public final class AtomicProps {
    private AtomicProps() {}

    public static void store(Path file, Properties p, String comment) throws IOException {
        Path dir = file.toAbsolutePath().getParent();
        Files.createDirectories(dir);
        Path tmp = dir.resolve(file.getFileName() + ".tmp");
        try (Writer w = Files.newBufferedWriter(tmp)) {
            p.store(w, comment);
        }
        IOException last = null;
        for (int i = 0; i < 10; i++) {
            try {
                try {
                    Files.move(tmp, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
                } catch (AtomicMoveNotSupportedException e) {
                    Files.move(tmp, file, StandardCopyOption.REPLACE_EXISTING);
                }
                return;
            } catch (IOException e) {
                last = e;
                try {
                    Thread.sleep(25);
                } catch (InterruptedException ie) {
                    Thread.currentThread().interrupt();
                    break;
                }
            }
        }
        Files.deleteIfExists(tmp);
        throw last != null ? last : new IOException(file + " yazilamadi");
    }
}
