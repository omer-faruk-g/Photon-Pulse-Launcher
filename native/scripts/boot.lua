-- boot.lua — engine.dll içine derleme anında gömülür.
-- Kullanılabilir API: engine.hud(metin), engine.log(metin)

local msg = "Hibrit Motor Aktif!"
engine.log(msg .. " (" .. jit.version .. ", JIT " .. (jit.status() and "acik" or "kapali") .. ")")
engine.hud(msg .. " | " .. jit.version)
