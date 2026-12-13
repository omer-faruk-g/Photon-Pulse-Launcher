// pplg_rules.yar — PPL Guard kural seti (Photon Pulse Launcher, AGPL-3.0). Sıfırdan PPL için yazıldı.
// Derleme sırasında pplg ikilisine (gizlenmiş olarak) gömülür; çalışırken dışarıdan değiştirilmez.
//
// meta alanları:
//   level  = "malware"    tek başına zararlı kanıtı -> dosya Zararlı
//            "suspicious" meşru modlarda da görülebilir -> score toplanır, toplam >= 5 ise dosya Şüpheli
//   score  = şüpheli puanı (malware kurallarında kullanılmaz)
//   family = kısa aile adı (raporda başlık)
//   tr/en  = kullanıcıya gösterilen açıklama
// Dış değişkenler (pplg tarama sırasında verir):
//   is_entry = dosya bir .jar/.zip arşivinin İÇİNDEKİ bir girdi mi
//   fname    = girdi ya da dosya adı (küçük harf)
//
// Not: Sınıf dosyalarında Java dizgeleri sabit havuzunda düz UTF-8 olarak durur, bu yüzden metin eşleşmesi
// derlenmiş .class içinde de çalışır. Dizge gizleyen (obfuscation) zararlılar yalnızca davranış kalıbıyla yakalanabilir.

// ---------------------------------------------------------------- Zararlı (malware)

rule PPLG_Fractureiser_Markers
{
    meta:
        level = "malware"
        family = "Fractureiser"
        tr = "Fractureiser zararlısının bilinen sınıf, alan adı ya da sunucu izleri bulundu (2023 Minecraft mod saldırısı)."
        en = "Known Fractureiser class, domain or server markers found (2023 Minecraft mod malware)."
    strings:
        $c1 = "dev/neko/nekoinjector"
        $c2 = "dev/neko/nekoclient"
        $c3 = "dev.neko.nekoclient"
        $d1 = "files.skyrage.de"
        $d2 = "v2.files.skyrage.de"
        $ip1 = "85.217.144.130"
        $ip2 = "107.189.3.101"
    condition:
        any of them
}

rule PPLG_Fractureiser_Persistence
{
    meta:
        level = "malware"
        family = "Fractureiser"
        tr = "Fractureiser'ın kalıcılık dosya adları (libWebGL64.jar / systemd-utility) bulundu."
        en = "Fractureiser persistence file names (libWebGL64.jar / systemd-utility) found."
    strings:
        $w = "libWebGL64.jar"
        $l1 = ".config/.data/lib.jar"
        $l2 = "systemd-utility"
        $e = "Microsoft Edge"
    condition:
        $w or $l1 or ($l2 and $e)
}

rule PPLG_Discord_Token_Stealer
{
    meta:
        level = "malware"
        family = "TokenStealer"
        tr = "Discord oturum anahtarlarını (token) diskteki tarayıcı/Discord verisinden okuyan kod bulundu."
        en = "Code that reads Discord tokens from local Discord/browser storage was found."
    strings:
        $enc = "dQw4w9WgXcQ:"
        $rx1 = "[\\w-]{24}\\.[\\w-]{6}\\.[\\w-]{27}"
        $rx2 = "mfa\\.[\\w-]{84}"
        $rx3 = "[\\w-]{24,26}\\.[\\w-]{6}\\.[\\w-]{25,110}"
        $ls = "Local Storage"
        $ldb = "leveldb"
    condition:
        ($enc or any of ($rx*)) and $ls and $ldb
}

rule PPLG_Discord_Data_Exfil
{
    meta:
        level = "malware"
        family = "TokenStealer"
        tr = "Discord/tarayıcı verisini okuyup bir Discord webhook'una gönderen kod bulundu."
        en = "Code that reads Discord/browser storage and posts to a Discord webhook was found."
    strings:
        $wh1 = "discord.com/api/webhooks" nocase
        $wh2 = "discordapp.com/api/webhooks" nocase
        $ls = "Local Storage"
        $ldb = "leveldb"
        $login = "Login Data"
    condition:
        any of ($wh*) and (($ls and $ldb) or $login)
}

rule PPLG_Browser_Credential_Theft
{
    meta:
        level = "malware"
        family = "InfoStealer"
        tr = "Tarayıcıların kayıtlı şifre veritabanını ve şifre çözme anahtarını birlikte okuyan kod bulundu."
        en = "Code that reads browser saved-password databases together with their decryption key was found."
    strings:
        $a = "Login Data"
        $b = "Local State"
        $c = "encrypted_key"
        $d = "os_crypt"
        $n1 = "java/net/HttpURLConnection"
        $n2 = "okhttp3"
        $n3 = "api/webhooks"
        $n4 = "requests.post"
        $n5 = "WinHttpSendRequest"
    condition:
        $a and $b and $c and $d and any of ($n*)
}

rule PPLG_Session_Token_Exfil
{
    meta:
        level = "malware"
        family = "SessionStealer"
        tr = "Minecraft oturum anahtarını (accessToken) alıp bir Discord webhook'una gönderen kod bulundu."
        en = "Code that takes the Minecraft session access token and sends it to a Discord webhook was found."
    strings:
        $s1 = "getAccessToken"
        $s2 = "func_148254_d"
        $s3 = "method_1674"
        $s4 = "accessToken"
        $wh1 = "discord.com/api/webhooks" nocase
        $wh2 = "discordapp.com/api/webhooks" nocase
    condition:
        any of ($s*) and any of ($wh*)
}

// ---------------------------------------------------------------- Şüpheli (suspicious, puanlı)

rule PPLG_Process_Exec
{
    meta:
        level = "suspicious"
        score = 2
        family = "ProcessExec"
        tr = "Kod başka programlar çalıştırabiliyor (Runtime.exec / ProcessBuilder). Bazı meşru modlar da kullanır."
        en = "Code can launch other programs (Runtime.exec / ProcessBuilder). Some legitimate mods do this too."
    strings:
        $r = "java/lang/Runtime"
        $e = "exec"
        $p = "java/lang/ProcessBuilder"
    condition:
        ($r and $e) or $p
}

rule PPLG_Shell_Command
{
    meta:
        level = "suspicious"
        score = 3
        family = "Shell"
        tr = "Kabuk komutu dizgeleri var (powershell, cmd.exe /c, /bin/sh -c)."
        en = "Shell command strings found (powershell, cmd.exe /c, /bin/sh -c)."
    strings:
        $a = "powershell" nocase
        $b = "cmd.exe /c" nocase
        $c = "/bin/sh -c"
        $d = "/bin/bash -c"
        $e = "mshta" nocase
    condition:
        any of them
}

rule PPLG_Encoded_PowerShell
{
    meta:
        level = "suspicious"
        score = 5
        family = "Shell"
        tr = "Gizlenmiş PowerShell komutu (-EncodedCommand / gizli pencere) çalıştırma izi."
        en = "Hidden/encoded PowerShell execution (-EncodedCommand / hidden window)."
    strings:
        $p = "powershell" nocase
        $e1 = "-EncodedCommand" nocase
        $e2 = "-enc " nocase
        $h = "-WindowStyle Hidden" nocase
        $x = "FromBase64String"
    condition:
        $p and (any of ($e*) or $h or $x)
}

rule PPLG_Persistence
{
    meta:
        level = "suspicious"
        score = 4
        family = "Persistence"
        tr = "Bilgisayar açılışında kendini başlatma izleri (Başlangıç klasörü, Run kayıt anahtarı, zamanlanmış görev, autostart)."
        en = "Startup persistence markers (Startup folder, Run registry key, scheduled task, autostart)."
    strings:
        $a = "CurrentVersion\\Run" nocase
        $b = "Start Menu\\Programs\\Startup" nocase
        $c = "schtasks" nocase
        $d = ".config/autostart"
        $e = "systemctl --user enable"
        $f = "crontab -"
    condition:
        any of them
}

rule PPLG_Download_And_Run
{
    meta:
        level = "suspicious"
        score = 5
        family = "Dropper"
        tr = "İnternetten çalıştırılabilir dosya (.exe/.bat/.ps1/.vbs) indirip çalıştırma kalıbı."
        en = "Pattern of downloading an executable (.exe/.bat/.ps1/.vbs) and running it."
    strings:
        $u1 = "java/net/URL"
        $u2 = "openStream"
        $u3 = "java/net/HttpURLConnection"
        $x1 = ".exe"
        $x2 = ".bat"
        $x3 = ".ps1"
        $x4 = ".vbs"
        $r1 = "java/lang/Runtime"
        $r2 = "java/lang/ProcessBuilder"
    condition:
        $u1 and ($u2 or $u3) and any of ($x*) and any of ($r*)
}

rule PPLG_Remote_Class_Loading
{
    meta:
        level = "suspicious"
        score = 3
        family = "RemoteCode"
        tr = "Uzak adresten Java sınıfı yükleme (URLClassLoader + http). Fractureiser'ın ilk aşaması böyle çalışıyordu."
        en = "Loading Java classes from a remote address (URLClassLoader + http), like Fractureiser stage 0."
    strings:
        $a = "java/net/URLClassLoader"
        $b = "http"
        $c = "loadClass"
        $d = "getMethod"
    condition:
        $a and $b and ($c or $d)
}

rule PPLG_Encrypted_Class_Loader
{
    meta:
        level = "suspicious"
        score = 4
        family = "HiddenPayload"
        tr = "Şifreli bir yükü çözüp bellekte sınıf olarak tanımlayan kod (gizli yük)."
        en = "Code that decrypts a payload and defines it as a class in memory (hidden payload)."
    strings:
        $a = "javax/crypto/Cipher"
        $b = "defineClass"
        $c = "Base64"
    condition:
        $a and $b and $c
}

rule PPLG_Discord_Storage_Access
{
    meta:
        level = "suspicious"
        score = 3
        family = "TokenStealer"
        tr = "Discord'un yerel depolama klasörüne (Local Storage/leveldb) erişim."
        en = "Access to Discord's local storage folder (Local Storage/leveldb)."
    strings:
        $d = "discord" nocase
        $ls = "Local Storage"
        $ldb = "leveldb"
    condition:
        all of them
}

rule PPLG_Discord_Webhook
{
    meta:
        level = "suspicious"
        score = 2
        family = "Webhook"
        tr = "Discord webhook adresi var (veri dışarı gönderilebilir; sohbet köprüsü modları da kullanır)."
        en = "Contains a Discord webhook URL (data could be sent out; chat-bridge mods use these too)."
    strings:
        $wh1 = "discord.com/api/webhooks" nocase
        $wh2 = "discordapp.com/api/webhooks" nocase
    condition:
        any of them
}

rule PPLG_Native_Binary_In_Archive
{
    meta:
        level = "suspicious"
        score = 2
        family = "NativeBinary"
        tr = "Arşivin içinde Windows çalıştırılabilir dosyası var (.exe/.dll). Bazı modlar yerel kütüphane taşır."
        en = "Archive contains a Windows executable (.exe/.dll). Some mods ship native libraries."
    condition:
        is_entry and filesize > 64 and uint16(0) == 0x5A4D and uint32(0x3C) < filesize - 4 and
        uint32(uint32(0x3C)) == 0x00004550
}

rule PPLG_Script_In_Mod
{
    meta:
        level = "suspicious"
        score = 3
        family = "Script"
        tr = "Arşivin içinde betik dosyası var (.bat/.cmd/.ps1/.vbs/.sh). Minecraft modlarında olağan değil."
        en = "Archive contains a script file (.bat/.cmd/.ps1/.vbs/.sh), unusual for Minecraft mods."
    condition:
        is_entry and (fname matches /\.(bat|cmd|ps1|vbs|vbe|js|hta|scr)$/ or fname matches /\.sh$/)
}
