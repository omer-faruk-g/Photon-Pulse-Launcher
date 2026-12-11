// friends.cpp — bkz. friends.h
#include "friends.h"

#include <algorithm>
#include <chrono>

#include "json.h"
#include "net.h"
#include "skinlib.h"

namespace hl {

namespace {

constexpr const char* kNoHub = "Arkadaş sunucusu ayarlı değil (Arkadaşlar sekmesi > Arkadaş sunucusu)";

class NullHub final : public FriendHub {
public:
    bool configured() const override { return false; }
    bool send_request(const std::string&, std::string& e) override { return e = kNoHub, false; }
    bool requests(std::vector<FriendRequest>&, std::string& e) override { return e = kNoHub, false; }
    bool respond(const std::string&, bool, Friend&, std::string& e) override { return e = kNoHub, false; }
    bool invite_create(const std::string&, int, std::string& e) override { return e = kNoHub, false; }
    bool invite_revoke(const std::string&, std::string& e) override { return e = kNoHub, false; }
    bool invite_redeem(const std::string&, Friend&, std::string& e) override { return e = kNoHub, false; }
    bool new_friends(std::vector<Friend>&, std::string& e) override { return e = kNoHub, false; }
    bool remove_friend(const std::string&, std::string& e) override { return e = kNoHub, false; }
    bool publish_world(const SharedWorld&, std::string& e) override { return e = kNoHub, false; }
    bool friend_worlds(std::vector<SharedWorld>&, std::string& e) override { return e = kNoHub, false; }
    bool publish_look(const LookPublish&, std::string& e) override { return e = kNoHub, false; }
};

std::string q(const std::string& s) { return "\"" + json_escape(s) + "\""; }

Friend friend_from(const Json& e) {
    Friend f;
    f.id = e["id"].str();
    f.name = e["name"].str();
    f.via = e["via"].str();
    f.pcAddress = e["pcAddress"].str();
    f.addedAt = static_cast<std::int64_t>(e["addedAt"].num(0));
    if (!f.addedAt) f.addedAt = unix_now();
    return f;
}

bool valid_device_id(const std::string& id) {
    return id.size() >= 8 && id.size() <= 64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
}

// HTTPS ile /ppl/v1 uçları. Her istekte cihaz kimliği + anahtar başlıkta; ilk istekten önce /register.
class HttpHub final : public FriendHub {
public:
    HttpHub(std::string url, HubIdentity id) : base_(std::move(url)), id_(std::move(id)) {
        while (!base_.empty() && base_.back() == '/') base_.pop_back();
    }
    bool configured() const override { return true; }

    bool send_request(const std::string& pcAddress, std::string& err) override {
        Json j;
        return call("POST", "/friend-requests", "{\"to\":" + q(pcAddress) + "}", j, err);
    }
    bool requests(std::vector<FriendRequest>& out, std::string& err) override {
        std::string body;
        return raw("GET", "/friend-requests", "", body, err) && parse_requests(body, out, err);
    }
    bool respond(const std::string& rid, bool accept, Friend& added, std::string& err) override {
        Json j;
        if (!call("POST", "/friend-requests/" + url_encode(rid) + (accept ? "/accept" : "/decline"), "{}", j, err)) return false;
        if (accept) added = friend_from(j["friend"]);
        return !accept || valid_device_id(added.id) || (err = "Sunucu arkadaş bilgisi vermedi", false);
    }
    bool invite_create(const std::string& hash, int ttl, std::string& err) override {
        Json j;
        return call("POST", "/invites", "{\"hash\":" + q(hash) + ",\"ttl\":" + std::to_string(ttl) + "}", j, err);
    }
    bool invite_revoke(const std::string& hash, std::string& err) override {
        Json j;
        return call("POST", "/invites/" + url_encode(hash) + "/revoke", "{}", j, err);
    }
    bool invite_redeem(const std::string& code, Friend& added, std::string& err) override {
        Json j;
        if (!call("POST", "/invites/redeem", "{\"code\":" + q(code) + "}", j, err)) return false;
        added = friend_from(j["friend"]);
        added.via = "invite";
        return valid_device_id(added.id) || (err = "Sunucu arkadaş bilgisi vermedi", false);
    }
    bool new_friends(std::vector<Friend>& out, std::string& err) override {
        std::string body;
        return raw("GET", "/friends", "", body, err) && parse_friends(body, out, err);
    }
    bool remove_friend(const std::string& fid, std::string& err) override {
        Json j;
        return call("POST", "/friends/" + url_encode(fid) + "/remove", "{}", j, err);
    }
    bool publish_world(const SharedWorld& w, std::string& err) override {
        Json j;
        if (w.address.empty()) return call("POST", "/world/clear", "{}", j, err);
        return call("POST", "/world",
                    "{\"address\":" + q(w.address) + ",\"mc\":" + q(w.mc) + ",\"motd\":" + q(w.motd) + "}", j, err);
    }
    bool friend_worlds(std::vector<SharedWorld>& out, std::string& err) override {
        std::string body;
        return raw("GET", "/worlds", "", body, err) && parse_worlds(body, out, err);
    }
    bool publish_look(const LookPublish& l, std::string& err) override {
        std::string body;
        if (l.png.empty()) return raw("DELETE", "/skin", "", body, err);
        return raw("PUT", "/skin", look_publish_body(l), body, err);
    }

private:
    std::vector<std::string> headers() const {
        return {"X-PPL-Device: " + id_.deviceId, "Authorization: Bearer " + id_.secret, "Accept: application/json"};
    }
    bool ensure_registered(std::string& err) {
        if (registered_) return true;
        // Yerel geliştirme/test sunucusu dışında yalnızca https (cihaz anahtarı düz metin gitmesin).
        const bool local = base_.rfind("http://127.0.0.1:", 0) == 0 || base_.rfind("http://localhost:", 0) == 0;
        if (base_.rfind("https://", 0) != 0 && !local) return err = "Arkadaş sunucusu adresi https:// ile başlamalı", false;
        std::string codes;
        for (const auto& c : id_.pcCodes) codes += (codes.empty() ? "" : ",") + q(c);
        const HttpResult r = http_post(base_ + "/ppl/v1/register",
                                       "{\"device\":" + q(id_.deviceId) + ",\"secret\":" + q(id_.secret) +
                                           ",\"name\":" + q(id_.name) + ",\"pcCodes\":[" + codes + "]}",
                                       "application/json", headers());
        if (r.status == 409) return err = "Bu cihaz kimliği sunucuda başka bir anahtarla kayıtlı", false;
        if (!r.ok()) return err = "Arkadaş sunucusu: " + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err), false;
        registered_ = true;
        return true;
    }
    bool raw(const std::string& method, const std::string& path, const std::string& body, std::string& out,
             std::string& err) {
        if (!ensure_registered(err)) return false;
        const std::string url = base_ + "/ppl/v1" + path;
        const HttpResult r = method == "GET"    ? http_get(url, headers())
                             : method == "POST" ? http_post(url, body, "application/json", headers())
                                                : http_send(method, url, body, body.empty() ? "" : "application/json", headers());
        if (r.ok()) return out = r.body, true;
        Json j;
        std::string msg;
        if (json_parse(r.body, j)) msg = j["error"].str();
        if (r.status == 404 && msg.empty()) msg = "bulunamadı";
        if (r.status == 410) msg = msg.empty() ? "kodun süresi dolmuş ya da kullanılmış" : msg;
        if (r.status == 429) msg = "çok fazla deneme, biraz sonra tekrar dene";
        if (r.status == 409 && path == "/skin") msg = "bu oyuncu adı başka bir PPL cihazına ait";
        err = "Arkadaş sunucusu: " + (!msg.empty() ? msg : r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err);
        return false;
    }
    bool call(const std::string& method, const std::string& path, const std::string& body, Json& j, std::string& err) {
        std::string out;
        if (!raw(method, path, body, out, err)) return false;
        if (out.empty()) return j = Json{}, true;
        return json_parse(out, j, &err) || (err = "Arkadaş sunucusu: geçersiz yanıt", false);
    }

    std::string base_;
    HubIdentity id_;
    bool        registered_ = false;
};

} // namespace

std::string look_publish_body(const LookPublish& l) {
    return "{\"name\":" + q(l.name) + ",\"model\":" + q(l.model == "slim" ? "slim" : "classic") +
           ",\"skin\":" + q(base64_encode(l.png)) + ",\"capeId\":" + q(l.capeId) + "}";
}

std::unique_ptr<FriendHub> make_friend_hub(const std::string& url, const HubIdentity& id) {
    if (url.empty()) return std::make_unique<NullHub>();
    return std::make_unique<HttpHub>(url, id);
}

std::int64_t unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool friend_upsert(AccountStore& s, const Friend& f) {
    if (!valid_device_id(f.id) || f.id == s.deviceFip) return false;
    for (auto& e : s.friends)
        if (e.id == f.id) {
            if (!f.name.empty()) e.name = f.name;
            if (!f.pcAddress.empty()) e.pcAddress = f.pcAddress;
            return false;
        }
    Friend n = f;
    if (n.name.empty()) n.name = f.id;
    if (!n.addedAt) n.addedAt = unix_now();
    s.friends.push_back(n);
    return true;
}

bool friend_erase(AccountStore& s, const std::string& id) {
    const auto before = s.friends.size();
    s.friends.erase(std::remove_if(s.friends.begin(), s.friends.end(), [&](const Friend& f) { return f.id == id; }),
                    s.friends.end());
    return s.friends.size() != before;
}

bool invites_prune(AccountStore& s, std::int64_t now) {
    const auto before = s.invites.size();
    s.invites.erase(std::remove_if(s.invites.begin(), s.invites.end(), [now](const OwnInvite& v) { return v.expires <= now; }),
                    s.invites.end());
    return s.invites.size() != before;
}

bool ensure_device_secret(AccountStore& s) {
    if (s.deviceSecret.size() == 64) return false;
    s.deviceSecret = random_hex(32);
    return true;
}

bool parse_requests(const std::string& body, std::vector<FriendRequest>& out, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return false;
    out.clear();
    for (const Json& e : j["requests"].a) {
        FriendRequest r{e["id"].str(), e["from"].str(), e["fromName"].str()};
        if (!r.id.empty() && valid_device_id(r.fromId)) out.push_back(r);
    }
    return true;
}

bool parse_friends(const std::string& body, std::vector<Friend>& out, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return false;
    out.clear();
    for (const Json& e : j["friends"].a) {
        Friend f = friend_from(e);
        if (valid_device_id(f.id)) out.push_back(f);
    }
    return true;
}

bool parse_worlds(const std::string& body, std::vector<SharedWorld>& out, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return false;
    out.clear();
    for (const Json& e : j["worlds"].a) {
        SharedWorld w{e["owner"].str(), e["ownerName"].str(), e["address"].str(), e["mc"].str(), e["motd"].str(),
                      static_cast<std::int64_t>(e["since"].num(0))};
        // Adres yalnızca host:port (ör. 85.1.2.3:25565); başka bir şey komut satırına gitmesin.
        const std::size_t c = w.address.rfind(':');
        if (c == std::string::npos || c == 0 || w.address.size() > 80 ||
            w.address.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") != std::string::npos ||
            w.address.substr(c + 1).find_first_not_of("0123456789") != std::string::npos)
            continue;
        if (w.mc.find_first_not_of("0123456789.") != std::string::npos) w.mc.clear();
        out.push_back(w);
    }
    return true;
}

} // namespace hl
