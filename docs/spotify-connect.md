# Spotify Connect (PPL 7.6.0)

## 🇹🇷 Türkçe

Müzik > **YouTube ve Spotify** sekmesindeki **Spotify Connect** kartı, Spotify'ı launcher'dan ve oyunun içinden tam yönetir:
oynat/duraklat, önceki/sonraki, ses, karıştır, tekrar, şarkıda ileri geri ve **cihaz seçimi** (bilgisayar, telefon, hoparlör).
Müzik launcher'dan geçmez, seçilen cihazdaki Spotify uygulamasında çalar.

**Neden kendi uygulama kimliğin?** Şubat 2026'dan beri Spotify'ın kişisel (Personal) uygulamaları yalnızca **Spotify Premium**
hesaplarla ve uygulama başına **en çok 5 kullanıcıyla** çalışır. Ortak bir PPL kimliği 5 kişide dolacağı için her kullanıcı
1 dakikada kendi ücretsiz geliştirici uygulamasını açar. Ücretsiz Spotify hesabında aynı sekmedeki **medya kontrolü** (medya
tuşları, şarkı adı) yine çalışır.

Kurulum:

1. <https://developer.spotify.com/dashboard> adresinde **Create app**. Ad ve açıklama serbest, API olarak **Web API**'yi işaretle.
2. **Redirect URIs** alanına tam olarak `http://127.0.0.1:43819/callback` yaz (`localhost` yazma, Spotify kabul etmiyor).
3. Uygulamanın **Settings** sayfasındaki **Client ID**'yi (32 karakter) launcher'a yapıştır, **Kaydet ve bağlan**.
4. Tarayıcıda Spotify'a giriş yap ve izin ver. Launcher kendiliğinden bağlanır.

Başka bir Spotify hesabı kullanacaksan o hesabın e-postasını uygulamanın **User Management** bölümüne ekle.

Güvenlik: gizli anahtar (client secret) yoktur, giriş PKCE ile yapılır, şifren launcher'a girmez. Geri dönüş yalnızca bu
bilgisayardaki `127.0.0.1` adresine gelir. Yenileme belirteci şifreli saklanır (Windows DPAPI, Linux/macOS ChaCha20-Poly1305):
`<veri klasörü>/spotify.bin`. **Bağlantıyı kes** dosyayı siler. İzni Spotify'dan da kaldırabilirsin:
<https://www.spotify.com/account/apps/>. İstenen izinler: `user-read-playback-state`, `user-modify-playback-state`,
`user-read-currently-playing`.

Oyunun içinde: "Şu an çalıyor" kutusu Spotify şarkısını gösterir, Ctrl + ok tuşları Spotify'ı yönetir (ses adımı %10).

## 🇬🇧 English

The **Spotify Connect** card under Music > **YouTube and Spotify** fully controls Spotify from the launcher and in game:
play/pause, previous/next, volume, shuffle, repeat, seek and **device selection** (computer, phone, speaker). Audio does not
go through the launcher, it plays in the Spotify app on the selected device.

**Why your own app ID?** Since February 2026, Spotify's Personal tier apps only work with **Spotify Premium** accounts and
**at most 5 users** per app. A shared PPL ID would be full after 5 people, so each user creates their own free developer app
in about a minute. On a free Spotify account, the **media control** in the same tab (media keys, song title) still works.

Setup:

1. **Create app** at <https://developer.spotify.com/dashboard>. Any name and description, tick **Web API**.
2. Add exactly `http://127.0.0.1:43819/callback` under **Redirect URIs** (not `localhost`, Spotify rejects it).
3. Paste the **Client ID** (32 characters) from the app's **Settings** page into the launcher and press **Save and connect**.
4. Sign in to Spotify in your browser and allow access. The launcher connects by itself.

To use another Spotify account, add its email under the app's **User Management**.

Security: no client secret, sign-in uses PKCE, your password never reaches the launcher. The redirect only reaches
`127.0.0.1` on this computer. The refresh token is stored encrypted (Windows DPAPI, Linux/macOS ChaCha20-Poly1305) in
`<data folder>/spotify.bin`. **Disconnect** deletes it. You can also revoke access at <https://www.spotify.com/account/apps/>.

Tests: `spotify_test` (parsers, request builder) and `spotify_test <port>` against `tools/spotify_fake_server.py <port>`
(PKCE sign-in, token refresh, retry after 401, all commands, Premium error, encrypted storage).
