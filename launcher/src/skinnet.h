// skinnet.h — v3.5 Görünüm stüdyosu ağ işlemleri. Hepsi Job içinde (arka planda) ve yalnızca kullanıcı bir butona
// bastığında çağrılır; oyun sürecine girmez.
//   Mojang     : kullanıcı adıyla skin arama (api.mojang.com + sessionserver, yalnızca textures.minecraft.net indirilir)
//   MineSkin   : PNG -> Mojang imzalı doku (POST api.mineskin.org/v2/generate, anahtarsız ya da launcher.json mineskinKey)
//   Microsoft  : resmi skin yükleme ve sahip olunan Mojang pelerinini seçme (api.minecraftservices.com)
#pragma once
#include <string>
#include <vector>

#include "accounts.h"
#include "skinlib.h"

namespace hl {

class Job;

// Kullanıcı adının güncel skini (PNG baytları) ve modeli.
bool mojang_skin_by_name(const std::string& name, std::string& png, bool& slim, std::string& err);

// PNG'yi MineSkin ile imzalı dokuya dönüştürür ("unlisted"). 429'da bekleyip en fazla 3 kez dener (iptal edilebilir).
bool mineskin_generate(const std::string& png, bool slim, const std::string& apiKey, const std::string& name,
                       SignedTexture& out, Job& job, std::string& err);

// Microsoft hesabı (mcToken geçerli olmalı: ms_refresh_if_needed).
bool msa_profile(const Account& a, std::string& skinUrl, bool& slim, std::vector<MsCape>& capes, std::string& err);
bool msa_upload_skin(const Account& a, const std::string& png, bool slim, std::string& err);
bool msa_set_cape(const Account& a, const std::string& capeId, std::string& err);  // boş: pelerini gizle
// Hesabın kendi imzalı textures özelliği (sessionserver, unsigned=false).
bool msa_signed_texture(const Account& a, SignedTexture& out, std::string& err);

} // namespace hl
