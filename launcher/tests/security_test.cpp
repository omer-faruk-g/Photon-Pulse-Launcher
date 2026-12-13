// security_test.cpp — v6.2 negatif güvenlik testleri (ağ yok). Kötü niyetli dosya yolları (../, C:\, \\sunucu, aygıt adları,
// sembolik bağ), sahte özetli indirme, zararlı kısa komut ve JVM bayrakları, https dışı / başka sunucuya yönlendirme,
// SSDP/UPnP adres sahteciliği, günlükte jeton sızıntısı ve zip bombası reddedilmeli.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "catalog.h"
#include "category.h"
#include "json.h"
#include "launch.h"
#include "modpack.h"
#include "modscan.h"
#include "net.h"
#include "secure.h"
#include "sha256.h"
#include "sha512.h"
#include "upnp.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static void put(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << s;
}
static std::string h1(const std::string& s) { Sha1 h; h.update(s.data(), s.size()); return h.hex(); }
static std::string h256(const std::string& s) { Sha256 h; h.update(s.data(), s.size()); return h.hex(); }
static std::string h512(const std::string& s) { Sha512 h; h.update(s.data(), s.size()); return h.hex(); }

static void test_paths(const fs::path& tmp) {
    for (const char* bad : {"../evil.jar", "..\\evil.jar", "mods/../../evil.jar", "/etc/passwd", "\\Windows\\System32\\x.dll",
                            "\\\\sunucu\\pay\\x.jar", "C:\\Users\\x.jar", "C:x.jar", "mods//a.jar", "mods/CON.jar", "mods/nul.txt",
                            "mods/com1.jar", "a\x01.jar", "mods/a.jar.", "mods/a.jar ", "", "mods/x|y.jar", "mods/x?.jar"})
        check(!safe_rel_path(bad), (std::string("guvensiz yol reddedildi: ") + bad).c_str());
    for (const char* ok : {"mods/sodium.jar", "config/hybridengine/a b.json", "mods\\iris.jar"})
        check(safe_rel_path(ok), (std::string("guvenli yol kabul: ") + ok).c_str());
    check(!safe_name("CON") && !safe_name("Lpt9.jar") && !safe_name("..") && safe_name("console.jar"), "Windows aygit adlari");
    check(safe_join(tmp, "../x").empty() && !safe_join(tmp, "a/b.jar").empty(), "safe_join .. reddi");
#ifndef _WIN32
    std::error_code ec;
    fs::create_directories(tmp / "mods", ec);
    fs::create_directories(tmp / "disari", ec);
    fs::create_symlink(tmp / "disari", tmp / "mods" / "kacis", ec);
    check(!ec && safe_join(tmp / "mods", "kacis/x.jar").empty(), "sembolik bagla klasor disina cikis reddedildi");
    check(!path_within(tmp / "mods", tmp / "mods" / "kacis" / "x.jar") && path_within(tmp / "mods", tmp / "mods" / "a.jar"),
          "path_within sembolik bagi cozer");
#endif
}

static CatalogMod mod_of(const std::string& file, const std::string& body) {
    CatalogMod m;
    m.name = file, m.project = "AANobbMI", m.version = "Ab12Cd34", m.file = file;
    m.url = "https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/" + file;
    m.size = static_cast<long long>(body.size());
    m.sha1 = h1(body), m.sha512 = h512(body), m.sha256 = h256(body);
    return m;
}

static std::string pack_json(const std::string& quick, const std::string& file, const std::string& url) {
    const std::string body = "x";
    return "{\"format\":\"ppl-pack/1\",\"id\":\"test-pack\",\"name\":\"Test\",\"tag\":\"pvp\",\"mc\":\"1.21.8\","
           "\"settings\":{\"quick\":[" + quick + "]},\"mods\":[{\"name\":\"a\",\"project\":\"AANobbMI\",\"version\":\"Ab12Cd34\","
           "\"file\":\"" + file + "\",\"url\":\"" + url + "\",\"size\":1,\"sha1\":\"" + h1(body) + "\",\"sha512\":\"" + h512(body) +
           "\",\"sha256\":\"" + h256(body) + "\"}]}";
}

static void test_catalog(const fs::path& tmp) {
    const std::string goodUrl = "https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/a.jar";
    CatalogPack p;
    std::string err;
    check(catalog_parse_pack(pack_json("{\"key\":\"F6\",\"cmd\":\"/spawn\"}", "a.jar", goodUrl), p, err), "temiz paket kabul");
    for (const char* cmd : {"/op saldirgan", "/minecraft:op saldirgan", "/pay saldirgan 100000", "/execute run op x",
                            "/lp user x permission set *", "/give @s diamond 64", "/stop", "/sudo x /op y", "/msg x \xC2\xA7k"}) {
        CatalogPack q;
        check(!catalog_parse_pack(pack_json("{\"key\":\"F6\",\"cmd\":\"" + std::string(cmd) + "\"}", "a.jar", goodUrl), q, err),
              (std::string("zararli kisa komut reddedildi: ") + cmd).c_str());
    }
    check(!catalog_parse_pack(pack_json("{\"cmd\":\"/hub\\n/op x\"}", "a.jar", goodUrl), p, err), "satir sonu ile ikinci komut reddedildi");
    for (const char* f : {"CON.jar", "nul.jar", "..jar", "../a.jar", "a/b.jar", "a\\\\b.jar", ".hidden.jar", "a.exe"}) {
        CatalogPack q;
        check(!catalog_parse_pack(pack_json("", f, std::string("https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/") + f), q, err),
              (std::string("kotu dosya adi reddedildi: ") + f).c_str());
    }
    for (const char* u : {"http://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/a.jar",
                          "https://cdn.modrinth.com.evil.com/data/AANobbMI/versions/Ab12Cd34/a.jar",
                          "https://cdn.modrinth.com@evil.com/data/AANobbMI/versions/Ab12Cd34/a.jar",
                          "https://evil.com/cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/a.jar",
                          "https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/%2e%2e%2fa.jar",
                          "https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/..%2Fa.jar"}) {
        CatalogPack q;
        check(!catalog_parse_pack(pack_json("", "a.jar", u), q, err), (std::string("kotu adres reddedildi: ") + u).c_str());
    }

    // Sahte özet: CDN SHA-1'i tutan ama başka içerik veriyor (SHA-512/256 tutmaz) -> dosya diske kalmaz.
    CatalogPack fake;
    fake.id = "sahte", fake.mods.push_back(mod_of("a.jar", "gercek"));
    CatalogNet net;
    net.download = [](const std::string&, const fs::path& dst, const std::string&, std::string&) {
        put(dst, "sahte!");  // aynı boyut, farklı içerik
        return true;
    };
    CatalogInstallOut out;
    const fs::path mods = tmp / "kat" / "mods";
    check(!catalog_download_mods(net, fake, mods, nullptr, out, err) && !fs::exists(mods / "a.jar"), "sahte ozetli jar reddedildi ve silindi");
#ifndef _WIN32
    // Hedef jar, mod klasörü dışına işaret eden bir sembolik bağsa üzerine yazılmaz.
    std::error_code ec;
    fs::create_directories(mods, ec);
    put(tmp / "kat" / "kurban.txt", "dokunma");
    fs::create_symlink(tmp / "kat" / "kurban.txt", mods / "b.jar", ec);
    CatalogPack link;
    link.id = "link", link.mods.push_back(mod_of("b.jar", "icerik"));
    net.download = [](const std::string&, const fs::path& dst, const std::string&, std::string&) { put(dst, "icerik"); return true; };
    std::string txt;
    check(!catalog_download_mods(net, link, mods, nullptr, out, err) && read_text(tmp / "kat" / "kurban.txt", txt) && txt == "dokunma",
          "sembolik bag hedefli jar yazilmadi");
#endif
}

static void test_net() {
    std::string err;
    const NetPolicy none, pin{"modrinth.com", 0};
    check(!net_url_ok("", "http://example.com/x", none, err), "duz http (genel ag) reddedildi");
    check(net_url_ok("", "http://192.168.1.1:5000/desc.xml", none, err) && net_url_ok("", "http://127.0.0.1:8080/", none, err),
          "yerel ag http kabul");
    check(!net_url_ok("https://a.com/x", "http://192.168.1.1/x", none, err), "https -> http yonlendirme reddedildi");
    check(net_url_ok("", "https://cdn.modrinth.com/data/x", pin, err) && net_url_ok("https://cdn.modrinth.com/a", "https://staging-cdn.modrinth.com/b", pin, err),
          "modrinth.com alt alanlari kabul");
    for (const char* u : {"https://evil.com/x", "https://modrinth.com.evil.com/x", "https://evilmodrinth.com/x",
                          "https://cdn.modrinth.com@evil.com/x", "https://evil.com/cdn.modrinth.com", "http://cdn.modrinth.com/x"})
        check(!net_url_ok("https://cdn.modrinth.com/a", u, pin, err), (std::string("sabitlenmis alan disi reddedildi: ") + u).c_str());
    check(!net_url_ok("", "https://a.com/x\r\nX-Evil: 1", none, err) && !net_url_ok("", "https://a.com/a b", none, err), "CRLF/bosluk reddedildi");
    check(!net_url_ok("", "file:///etc/passwd", none, err) && !net_url_ok("", "ftp://a.com/x", none, err), "https disi semalar reddedildi");
    check(net_resolve_location("https://cdn.modrinth.com/data/a/b.jar", "/x/y.jar") == "https://cdn.modrinth.com/x/y.jar" &&
              net_resolve_location("https://a.com/d/b.jar", "c.jar") == "https://a.com/d/c.jar" &&
              net_resolve_location("https://a.com/d/b.jar", "//evil.com/x") == "https://evil.com/x" &&
              net_resolve_location("https://a.com/d/b.jar", "file:///etc/passwd").empty(),
          "yonlendirme adresi cozumleme");
    // İndirme, ağa çıkmadan politika yüzünden reddedilir.
    const fs::path dst = fs::temp_directory_path() / "ppl_sec_dl.jar";
    check(!http_download("http://cdn.modrinth.com/x.jar", dst, "", err, nullptr, &pin) && !fs::exists(dst), "http indirme baslamadan reddedildi");
    check(!http_download("https://evil.com/x.jar", dst, "", err, nullptr, &pin) && !fs::exists(dst), "baska sunucudan indirme reddedildi");
}

static void test_injection() {
    for (const char* a : {"-javaagent:/tmp/x.jar", "-agentpath:/tmp/x.so", "-agentlib:jdwp=transport=dt_socket", "-Xbootclasspath/a:x",
                          "-XX:OnError=calc.exe", "-XX:OnOutOfMemoryError=cmd /c del", "-Xrunjdwp", "-Djava.system.class.loader=Evil"})
        check(!jvm_arg_allowed(a), (std::string("zararli JVM bayragi reddedildi: ") + a).c_str());
    for (const char* a : {"-Xmx4096M", "-Djava.library.path=/x/natives", "-cp", "-XX:+UseG1GC", "-Dfml.ignoreInvalidMinecraftCertificates=true"})
        check(jvm_arg_allowed(a), (std::string("normal JVM bayragi kabul: ") + a).c_str());
    check(pack_quick_cmd_safe("/spawn") && pack_quick_cmd_safe("/hub") && pack_quick_cmd_safe("/home ev"), "zararsiz kisa komutlar kabul");
    // Sunucu adresi kabuk karakteri taşıyamaz (argv dizisi zaten kabuksuz; yine de reddedilir).
    for (const char* a : {"mc.example.com;rm -rf /", "a.com && calc", "a.com|nc", "$(id).com", "`id`.com", "a.com:25565 --x"})
        check(!valid_server_addr(a), (std::string("kotu sunucu adresi reddedildi: ") + a).c_str());
    check(valid_server_addr("mc.hypixel.net") && valid_server_addr("192.168.1.5:25565"), "gecerli sunucu adresi kabul");
}

static void test_redact() {
    const std::string in = "Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxIn0.abcDEF123_- ok\n"
                           "--accessToken\nGIZLI123\n--accessToken=GIZLI456 --uuid 1\n"
                           "{\"access_token\":\"AT-999\",\"refresh_token\": \"RT-888\",\"secretHash\":\"acik\"}\n"
                           "grant_type=refresh_token&client_id=1&refresh_token=M.R3_BAY.abc&x=1\n"
                           "mineskinKey=msk_777 secret: \"s3\" id_token=eyJhbGciOiJSUzI1NiJ9.eyJhIjoxfQ.sig";
    const std::string out = redact_secrets(in);
    bool leaked = false;
    for (const char* s : {"GIZLI123", "GIZLI456", "AT-999", "RT-888", "M.R3_BAY", "msk_777", "\"s3\"", "eyJzdWIiOiIxIn0", "eyJhIjoxfQ"})
        leaked |= out.find(s) != std::string::npos;
    check(!leaked, "jetonlar maskelendi");
    check(out.find("\"secretHash\":\"acik\"") != std::string::npos && out.find("client_id=1") != std::string::npos &&
              out.find("--uuid 1") != std::string::npos,
          "gizli olmayan alanlar korundu");
    check(redact_secrets(out) == out, "maskeleme kararli");
}

static void test_upnp() {
    check(ssdp_location("HTTP/1.1 200 OK\r\nLOCATION: http://8.8.8.8:80/desc.xml\r\n\r\n").empty(), "genel IP LOCATION reddedildi");
    check(ssdp_location("HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.1:5000/desc.xml\r\n\r\n") == "http://192.168.1.1:5000/desc.xml",
          "modem LOCATION kabul");
    const auto xml = [](const std::string& ctl) {
        return "<root><device><serviceList><service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
               "<controlURL>" + ctl + "</controlURL></service></serviceList></device></root>";
    };
    std::string c, t;
    const std::string loc = "http://192.168.1.1:5000/desc.xml";
    check(upnp_find_service(xml("/ctl/IPConn"), loc, c, t) && c == "http://192.168.1.1:5000/ctl/IPConn", "goreli kontrol adresi kabul");
    check(!upnp_find_service(xml("http://203.0.113.9/ctl"), loc, c, t), "baska sunucuya kontrol adresi reddedildi (SSRF)");
    check(!upnp_find_service(xml("http://192.168.1.77:80/ctl"), loc, c, t), "baska yerel cihaza kontrol adresi reddedildi");
    check(!upnp_find_service(xml("/ctl\r\nX-Evil: 1"), loc, c, t), "CRLF iceren kontrol adresi reddedildi");
}

static void test_modpack(const fs::path& tmp) {
    for (const char* bad : {"..\\\\evil.dll", "\\\\Windows\\\\evil.dll", "\\\\\\\\sunucu\\\\pay\\\\x", "C:evil.jar", "mods/CON.jar", "/etc/x"}) {
        const fs::path game = tmp / "pack";
        put(game / "hybridengine" / "modpack" / "manifest.json",
            std::string("{\"files\":[{\"path\":\"") + bad + "\",\"sha256\":\"00\",\"size\":1}]}");
        const PackStatus st = modpack_verify(game);
        check(!st.err.empty(), (std::string("modpack manifest yolu reddedildi: ") + bad).c_str());
    }
}

// Tek girdili zip (deflate). declared: merkezi dizinde yazılan açık boyut.
static std::string zip_one(const std::string& name, const std::string& raw, unsigned declared) {
    int zl = 0;
    unsigned char* z = stbi_zlib_compress(reinterpret_cast<unsigned char*>(const_cast<char*>(raw.data())), static_cast<int>(raw.size()), &zl, 5);
    const std::string def(reinterpret_cast<char*>(z) + 2, static_cast<std::size_t>(zl - 6));  // zlib başlığı ve adler32 atılır
    STBIW_FREE(z);
    auto u16 = [](std::string& s, unsigned v) { s += char(v & 255), s += char((v >> 8) & 255); };
    auto u32 = [&](std::string& s, unsigned v) { u16(s, v & 0xffff), u16(s, v >> 16); };
    std::string local, cd, out;
    u32(local, 0x04034b50), u16(local, 20), u16(local, 0), u16(local, 8), u32(local, 0), u32(local, 0);
    u32(local, static_cast<unsigned>(def.size())), u32(local, declared), u16(local, static_cast<unsigned>(name.size())), u16(local, 0);
    local += name + def;
    u32(cd, 0x02014b50), u16(cd, 20), u16(cd, 20), u16(cd, 0), u16(cd, 8), u32(cd, 0), u32(cd, 0);
    u32(cd, static_cast<unsigned>(def.size())), u32(cd, declared), u16(cd, static_cast<unsigned>(name.size())), u16(cd, 0), u16(cd, 0);
    u16(cd, 0), u16(cd, 0), u32(cd, 0), u32(cd, 0);
    cd += name;
    out = local + cd;
    u32(out, 0x06054b50), u16(out, 0), u16(out, 0), u16(out, 1), u16(out, 1), u32(out, static_cast<unsigned>(cd.size()));
    u32(out, static_cast<unsigned>(local.size())), u16(out, 0);
    return out;
}

static void test_zip(const fs::path& tmp) {
    const fs::path dir = tmp / "zipmods";
    const std::string meta = "{\"schemaVersion\":1,\"id\":\"iyi\",\"version\":\"1.0\"}";
    put(dir / "iyi.jar", zip_one("fabric.mod.json", meta, static_cast<unsigned>(meta.size())));
    std::string bomb = meta;
    bomb.append(8u << 20, ' ');  // 8 MB boşluk, birkaç KB'a sıkışır; dizinde 64 bayt yazıyor
    put(dir / "bomba.jar", zip_one("fabric.mod.json", bomb, 64));
    bool good = false, bombRejected = false;
    for (const ModInfo& m : scan_mods(dir)) {
        if (m.file == "iyi.jar") good = m.scanErr.empty() && m.id == "iyi";
        if (m.file == "bomba.jar") bombRejected = !m.scanErr.empty() && m.id.empty();
    }
    check(good, "normal jar okundu");
    check(bombRejected, "zip bombasi (beyan edilenden buyuk acilan girdi) reddedildi");
}

static void test_json() {
    Json j;
    std::string err;
    for (const char* bad : {"inf", "-Infinity", "nan", "0x10", "[1e999999x]", "{\"a\":", "\"\\u12\"", "[" })
        check(!json_parse(bad, j, &err), (std::string("bozuk JSON reddedildi: ") + bad).c_str());
    check(json_parse("{\"size\": 1e400}", j, &err) && j["size"].num() <= 9007199254740992.0, "dev sayi 2^53'e kirpildi (UB yok)");
    check(json_parse("\"\\ud800\\u0041\"", j, &err) && j.s == "\xEF\xBF\xBD" "A", "bozuk vekil cift U+FFFD oldu");
    std::string deep(200, '[');
    check(!json_parse(deep, j, &err), "asiri derin JSON reddedildi (yigin tasmasi yok)");
}

int main() {
    const fs::path tmp = fs::temp_directory_path() / "ppl_security_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    test_paths(tmp);
    test_catalog(tmp);
    test_net();
    test_injection();
    test_redact();
    test_upnp();
    test_modpack(tmp);
    test_zip(tmp);
    test_json();
    fs::remove_all(tmp, ec);
    std::printf(g_fail ? "security_test: %d HATA\n" : "security_test: tum testler gecti (%d hata)\n", g_fail);
    return g_fail ? 1 : 0;
}
