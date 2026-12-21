# FPS kapısı / FPS gate

## TR
Her gönderimden önce oyun içi FPS ölçülür; yeni sürüm öncekinden %0,1'den fazla yavaşsa main'e geçmez.

- **Ölçer:** `bench/` (PPL Bench, HybridEngine'den bağımsız Fabric modu, MC 1.21.7). `-Dpplbench.auto=true` ya da sohbette
  `/pplbench`. Dünya "pplbench" her koşuda seed 20261216 ile yeniden kurulur; seyirci modu, öğlen, açık hava, mob yok;
  görüş 12, vsync kapalı, FPS sınırsız. 20 s bekleme + 10 s ısınma, sonra 60 s sabit yol: `sabit` 15 s, `yorunge` 20 s
  (yarıçap 48, 18°/s), `duz_ucus` 25 s (+X yönünde 10 blok/s), y=140. Çıktı `pplbench/<zaman>.json|csv` ve `latest.json`
  (şema `pplbench/1`: ort FPS, %1 / %0,1 düşük, p50/p99 kare süresi, GL sürücüsü, mod listesi).
- **Bulut kapısı:** `.github/workflows/fps-gate.yml`. Değişiklik `staging` dalına gönderilir. İş akışı main'i (önceki) ve
  staging'i (yeni) derler, aynı makinede ABBA sırasıyla 3'er tur ölçer, turların medyanını karşılaştırır. Kural: ortalama
  FPS %0,1'den fazla düşerse KALDI (main değişmez); eşit ya da yüksekse GEÇTİ, staging main'e ileri sarılır, kazanç raporda
  yazar. Yalnızca `mod/` ya da `native/` değiştiyse ölçülür. `.github/workflows` değiştiren gönderimi GitHub iş akışı
  anahtarıyla main'e gönderemez: kapı geçince elle gönderilir.
- **Dürüst sınır:** GitHub makinesinde GPU yok (Mesa llvmpipe). Mutlak sayılar anlamsız, yalnızca önce/sonra farkı
  anlamlı. Ekran Hz'ine bağlı sınırlar (7.1.1'deki 60 kilidi gibi) burada görünmeyebilir. Gerçek GPU için:
  - **PC:** `powershell -ExecutionPolicy Bypass -File tools\fpsgate\run_local.ps1` (main'e karşı bu klasör, ~15 dk,
    dosyalar `%LOCALAPPDATA%\PPL\fpsgate`).
  - **Telefon:** PPL Android ana ekranda kategori kartında "FPS testi" (1.21.7/1.21.8 Fabric). Sonuç cihazdaki geçmişe
    yazılır ve önceki sürümün kaydıyla karşılaştırılır.
- Karşılaştırıcı: `tools/fpsgate/fpsgate.py` (testler `test_fpsgate.py`).

## EN
Every push is measured in game first; a version more than 0.1% slower than the previous one does not reach main.
Push to `staging`; `fps-gate.yml` builds main and staging, measures both on the same runner (ABBA, 3 rounds, Mesa
llvmpipe), and fast-forwards main only if average FPS did not drop more than 0.1%. CI numbers are only meaningful as a
before/after difference. Real-GPU checks: `tools/fpsgate/run_local.ps1` on PC, "FPS test" button in PPL Android.
