-- controller.lua — LOD kontrolcüsü. engine.dll içine gömülür, worker thread'inde çalışır.
-- Dosya bir adım fonksiyonu döndürür: step(tip, a, deger) -> lod, ema_ms, baski
-- Kayıt tipleri (Java HybridEngineClient ile aynı):
--   1 = kare süresi (ms)    2 = hedef kare süresi (ms)
-- Kural: adım fonksiyonu yalnızca sayılarla çalışır; tablo/string üretmez (kare başına GC yok).
-- Tüm pencereler kare sayısı değil SÜRE (ms): FPS sınırsızken 30 kare 10 ms de olabilir 1 s de.
--
-- LOD kademeleri (Java LodApplier uygular):
--   0 taban | 1 parçacık azalt, varlık x0.85, gölge kapalı | 2 parçacık min, varlık x0.7, bulut kapalı,
--   animateTick atlanır | 3 varlık x0.5 | 4 render mesafesi -2 | 5 render mesafesi -4
-- 4-5 render mesafesini değiştirir: her geçiş tüm chunk'ları yeniden derletir (takılma). Bu yüzden yavaş.

local TYPE_FRAME, TYPE_TARGET = 1, 2
local exp = math.exp

local target_ms  = 1000 / 60  -- varsayılan hedef; Java config'teki hedefi gönderir
local tau_ms     = 100        -- EMA zaman sabiti (~100 ms'lik ortalama, FPS'ten bağımsız)
local clamp_ms   = 50         -- dünya yükleme gibi tek takılmalar EMA'yı ve sayaçları zehirlemesin
local down_ratio = 1.15       -- EMA hedefin %115'ini aşarsa...
local down_ms    = 100        -- ...100 ms boyunca: LOD bir kademe artar (milisaniyeler içinde tepki)
local down_rd_ms = 5000       -- render mesafesi kademelerine (4-5) geçiş için 5 s
local up_ratio   = 0.85       -- EMA hedefin %85'inin altındaysa...
local up_ms      = 2000       -- ...2 s boyunca: LOD bir kademe azalır (yavaş toparlanma = titreme yok)
local up_rd_ms   = 10000      -- render mesafesi kademelerinden çıkış için 10 s
local max_lod, rd_lod = 5, 4
-- Deneme (probe): VSync kare süresini hedefe kilitler, EMA asla %85'in altına inmez.
-- Hedef karşılanıyorsa (EMA <= %105) belli süre sonra bir kademe geri dönülür.
-- Deneme kısa sürede yeniden düşüşe yol açarsa bekleme ikiye katlanır (sürekli inip çıkma olmasın).
local meet_ratio   = 1.05
local probe_base   = 5000
local probe_max    = 60000
local probe_rd     = 30000     -- render mesafesi kademelerinde en az 30 s (yeniden derleme pahalı)
local probe_window = 3000      -- denemeden sonra 3 s içinde düşüş = başarısız deneme

local ema, over, under, meet, lod = target_ms, 0, 0, 0, 0
local probe_wait, probing, since = probe_base, false, 0

-- Baskı (0-3): hedeften BAĞIMSIZ ani yavaşlama dedektörü. Hızlı EMA (~100 ms) / yavaş EMA (~2 s) oranı.
-- Yükselişte anında, düşüşte her kademe için p_hold_ms boyunca daha düşük seviyede kalınması gerekir.
-- Mutlak fark p_min_ms'den küçükse (çok yüksek FPS'teki titreme) baskı yok sayılır.
local slow_tau, p_hold_ms, p_min_ms = 2000, 1000, 1.0
local p_ratio1, p_ratio2, p_ratio3 = 1.25, 1.6, 2.2
local fast, slow, pressure, p_below = -1, -1, 0, 0

return function(t, a, v)
  if t == TYPE_FRAME then
    if v > clamp_ms then v = clamp_ms elseif v < 0 then v = 0 end
    ema = ema + (1 - exp(-v / tau_ms)) * (v - ema)
    if slow < 0 then fast, slow = v, v end
    fast = fast + (1 - exp(-v / tau_ms)) * (v - fast)
    slow = slow + (1 - exp(-v / slow_tau)) * (v - slow)
    local p = 0
    if slow > 0 and fast - slow >= p_min_ms then
      local r = fast / slow
      if r > p_ratio3 then p = 3 elseif r > p_ratio2 then p = 2 elseif r > p_ratio1 then p = 1 end
    end
    if p >= pressure then
      pressure, p_below = p, 0
    else
      p_below = p_below + v
      if p_below >= p_hold_ms then pressure, p_below = pressure - 1, 0 end
    end
    local hi, lo = target_ms * down_ratio, target_ms * up_ratio
    -- Süre yalnızca kare kendisi de eşiğin ötesindeyse sayılır: tek takılma tek başına kademe değiştirmez.
    if ema > hi then if v > hi then over = over + v end else over = 0 end
    if ema < lo then if v < lo then under = under + v end else under = 0 end
    if ema <= target_ms * meet_ratio then meet = meet + v else meet = 0 end

    local need_down = (lod + 1 >= rd_lod) and down_rd_ms or down_ms
    local need_up = (lod >= rd_lod) and up_rd_ms or up_ms
    local wait = probe_wait
    if lod >= rd_lod and wait < probe_rd then wait = probe_rd end

    if over >= need_down and lod < max_lod then
      if probing and since < probe_window then  -- başarısız deneme: daha uzun bekle
        probe_wait = probe_wait * 2
        if probe_wait > probe_max then probe_wait = probe_max end
      end
      lod, over, under, meet, probing = lod + 1, 0, 0, 0, false
    elseif lod > 0 and (under >= need_up or meet >= wait) then
      lod, over, under, meet, probing, since = lod - 1, 0, 0, 0, true, 0
    elseif probing then
      since = since + v
      if since >= probe_window then probing, probe_wait = false, probe_base end  -- deneme tuttu
    end
  elseif t == TYPE_TARGET and v > 0 then
    target_ms, over, under, meet = v, 0, 0, 0
  end
  return lod, ema, pressure
end
