# PPL Guard (PPLG) and PPL Fair-Play (v6.3)

## PPL Guard

**Architecture rule:** PPLG is a separate program (`pplg/`, output `pplg.exe` / `pplg`). It shares no source
file with `native/` (`engine.dll` / `libengine.so`) or `mod/`. The launcher starts it as a child process only when the
user presses Scan, reads its JSON lines from `pplg-last.jsonl` in the data folder, and the process exits when the scan
ends. The launcher stops a running scan before it starts the game and disables scanning while the game runs, so PPLG
costs 0 CPU / RAM during play. The process runs at below-normal priority (Windows background mode, `nice 10` on Linux).

### Commands

```
pplg scan [--no-os] [--] <file-or-folder>...# JSON lines on stdout, exit 0 clean, 1 suspicious, 2 malware, 3 error
pplg rules                                # list embedded rules
pplg --version
```

### Engines

1. **YARA** (libyara 4.5.5, BSD-3-Clause, built without OpenSSL). Rules: `pplg/rules/pplg_rules.yar`
   (17 rules). They are embedded XOR-obfuscated so the scanner does not flag its own binary. Rules have
   `level = malware` (one hit is enough) or `level = suspicious` with a `score`; a file is "suspicious" at score >= 5,
   lower totals are reported as notes only.
2. **Archives:** `.jar` / `.zip` files are walked in memory, nested jars up to depth 3. Limits: 64 MB per entry,
   768 MB total, 50 000 entries, compression ratio 250 for entries over 1 MB. Exceeding a limit is reported as
   `PPLG_Zip_Bomb`. Inner paths are shown as `outer.jar!/inner.jar!/a/B.class`.
3. **Operating system engine** (optional checkbox): Windows `MpCmdRun.exe -Scan -ScanType 3 -File <path>
   -DisableRemediation` (Defender does not delete anything itself during this scan), Linux `clamscan -r --infected`.
   The child dies with pplg (Windows job object, Linux `PR_SET_PDEATHSIG`).

### Actions

- **Quarantine:** the file is XOR-encoded into `<data dir>/quarantine/<id>.pplq` and removed from its folder;
  `index.json` keeps the original path. Restore writes the same bytes back (refused if a file now exists there).
- **Delete:** permanent, after a confirmation dialog.
- **VirusTotal:** opens `https://www.virustotal.com/gui/file/<sha256>`. No file is uploaded and no API key is used.

### Limits

PPLG is an on-demand scanner, not an antivirus with real-time protection. YARA rules only catch known patterns
and generic behaviour markers; a new or heavily obfuscated malware can pass, and a legitimate mod can raise a note.
Treat "clean" as "nothing known found".

## PPL Fair-Play (LAN)

Opt-in switch (`launcher.json fairPlay`, written to `hybridengine.properties` as `fairplay.enabled`). It only acts
when **all** of these are true: the server is the player's own integrated server, the world is open to LAN, and
the switch is on. It never touches single-player, external servers or the host's own connection.

1. **Handshake (configuration phase):** the host sends a 16-byte random nonce
   (`hybridengine:fairplay_challenge`). The guest's HybridEngine answers with its Fabric mod ids (built-in
   `fabric-*`, `java`, `minecraft` left out), the SHA-256 of its HybridEngine jar and an HMAC-SHA256 over the nonce
   and list (`hybridengine:fairplay_report`). Guests without HybridEngine are refused. A guest whose list matches
   `mod/core/src/main/resources/fairplay_blocklist.txt` is refused with
   "Bu LAN dünyasında Fair-Play açık; devam etmek için şu modları kapat: ...".
2. **Server checks:** per guest, every tick: horizontal speed over a 20-tick window (speed attribute and ice
   aware), sustained airborne time without falling (fly), and attack reach (3.0 blocks + 0.9 tolerance; not
   checked in creative). Creative, spectator, flight permission, elytra, riptide, vehicles, water, lava, ladders, recent damage,
   levitation and slow falling are exempt. A violation sets the player back; 3 violations within 30 seconds remove
   them from the world.

### Limits

The mod list is reported by the guest's own game. A modified client can send a fake list and sign it, because the
signing key is in the open-source mod. Fair-Play makes casual cheating on friendly LAN worlds harder and gives a clear
message; it is not anti-cheat and cannot replace a moderated server.
