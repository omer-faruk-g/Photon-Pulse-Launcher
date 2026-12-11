package com.hybridengine;

import java.util.List;

import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.components.Button;
import net.minecraft.client.gui.components.EditBox;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.network.chat.Component;

/**
 * Ana menüden açılan PPL hesap ekranı: accounts.bin'deki hesaplar listelenir, seçilen hesaba geçilir.
 * Şifreli/Mail hesaplarında yerel şifre sorulur. Microsoft oturumu süresi dolmuşsa launcher'dan OYNA ile yenilenir.
 */
final class AccountScreen extends Screen {
    private int perPage = 6;  // pencere yüksekliğine göre (init)
    private final Screen parent;
    private List<PplAccounts.Entry> list;
    private String loadErr;
    private int page;
    private PplAccounts.Entry pending;  // şifre bekleyen hesap
    private EditBox pass;
    private Component status = Component.empty();

    AccountScreen(Screen parent) {
        super(Component.translatableWithFallback("hybridengine.accounts.title", "PPL hesapları"));
        this.parent = parent;
    }

    @Override
    protected void init() {
        if (list == null) {
            String[] err = {null};
            list = PplAccounts.load(err);
            loadErr = err[0];
        }
        int cx = width / 2, y = 48;
        perPage = Math.max(1, Math.min(6, (height - y - 84) / 24));  // alt butonlar ve durum satırı sığsın
        if (pending != null) {
            pass = new EditBox(font, cx - 100, y + 24, 200, 20, Component.translatableWithFallback("hybridengine.accounts.password", "Şifre"));
            pass.setMaxLength(64);
            pass.setFormatter((s, i) -> net.minecraft.util.FormattedCharSequence.forward("*".repeat(s.length()), net.minecraft.network.chat.Style.EMPTY));
            addRenderableWidget(pass);
            setInitialFocus(pass);
            addRenderableWidget(Button.builder(Component.translatableWithFallback("hybridengine.accounts.unlock", "Hesaba geç"), b -> unlock())
                    .bounds(cx - 100, y + 52, 98, 20).build());
            addRenderableWidget(Button.builder(Component.translatableWithFallback("gui.cancel", "Vazgeç"), b -> {
                pending = null;
                rebuildWidgets();
            }).bounds(cx + 2, y + 52, 98, 20).build());
            return;
        }
        page = Math.min(page, Math.max(0, (list.size() - 1) / perPage));  // pencere küçülünce sayfa taşmasın
        int from = page * perPage;
        String current = minecraft.getUser().getName();
        for (int i = from; i < Math.min(list.size(), from + perPage); ++i) {
            PplAccounts.Entry e = list.get(i);
            String type = switch (e.type()) {
                case "password" -> "Şifreli";
                case "mail" -> "Mail";
                case "microsoft" -> "Microsoft";
                case "photonchat" -> "PhotonChat";
                default -> "Şifresiz";
            };
            Component label = Component.literal((e.name().equals(current) ? "> " : "") + e.name() + "  (" + type + ")");
            Button b = Button.builder(label, x -> choose(e)).bounds(cx - 120, y + (i - from) * 24, 240, 20).build();
            b.active = !e.name().equals(current) || e.microsoft() != (minecraft.getUser().getType() == net.minecraft.client.User.Type.MSA);
            addRenderableWidget(b);
        }
        int by = y + (list.size() > perPage ? perPage : Math.max(1, list.size())) * 24 + 8;
        if (list.size() > perPage) {
            addRenderableWidget(Button.builder(Component.literal("<"), b -> {
                page = Math.max(0, page - 1);
                rebuildWidgets();
            }).bounds(cx - 120, by, 20, 20).build()).active = page > 0;
            addRenderableWidget(Button.builder(Component.literal(">"), b -> {
                page = Math.min((list.size() - 1) / perPage, page + 1);
                rebuildWidgets();
            }).bounds(cx + 100, by, 20, 20).build()).active = (page + 1) * perPage < list.size();
        }
        addRenderableWidget(Button.builder(Component.translatableWithFallback("gui.done", "Tamam"), b -> onClose())
                .bounds(cx - 100, by + 28, 200, 20).build());
    }

    private void choose(PplAccounts.Entry e) {
        if (PplAccounts.expired(e)) {
            status = Component.translatableWithFallback("hybridengine.accounts.expired",
                    "Microsoft oturumu süresi doldu: launcher'da bu hesapla OYNA'ya bas.");
            return;
        }
        if (e.locked()) {
            pending = e;
            status = Component.empty();
            rebuildWidgets();
            return;
        }
        switchTo(e);
    }

    private void unlock() {
        char[] p = pass.getValue().toCharArray();
        boolean ok = PplAccounts.checkPassword(pending, p);
        java.util.Arrays.fill(p, '\0');
        pass.setValue("");
        if (!ok) {
            status = Component.translatableWithFallback("hybridengine.accounts.wrong", "Şifre yanlış");
            return;
        }
        PplAccounts.Entry e = pending;
        pending = null;
        switchTo(e);
    }

    private void switchTo(PplAccounts.Entry e) {
        PplAccounts.apply(minecraft, e);
        minecraft.setScreen(parent);  // ana menü butonu yeni adla yeniden kurulur
    }

    @Override
    public void render(GuiGraphics g, int mx, int my, float pt) {
        super.render(g, mx, my, pt);
        g.drawCenteredString(font, title, width / 2, 16, 0xFFFFFFFF);
        Component sub = loadErr != null
                ? Component.translatableWithFallback("hybridengine.accounts.loaderr", "Hesap dosyası açılamadı (%s)", loadErr)
                : pending != null
                ? Component.translatableWithFallback("hybridengine.accounts.enterpass", "Şifreyi gir: %s", pending.name())
                : list.isEmpty() ? Component.translatableWithFallback("hybridengine.accounts.empty", "Hesap yok: launcher'da Hesaplar sayfasından ekle.")
                : Component.translatableWithFallback("hybridengine.accounts.hint", "Geçilecek hesabı seç (yalnızca ana menüde).");
        g.drawCenteredString(font, sub, width / 2, 30, 0xFFA0A0A0);
        if (!status.getString().isEmpty()) g.drawCenteredString(font, status, width / 2, height - 24, 0xFFF2A966);
    }

    @Override
    public void onClose() {
        minecraft.setScreen(parent);
    }
}
