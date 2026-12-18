# Translating Photon Pulse Launcher

The launcher is written in Turkish. Every other language used to be a machine translation made on the user's PC
the first time the language was picked. Since 7.4.0, hand-made translations live in the repository and are built
into the launcher, so they win over the machine translation:

| File | What it is |
|------|------------|
| `launcher/i18n/ppl.pot` | Template: every interface text (Turkish source). Generated, do not edit. |
| `launcher/i18n/en.po` | English, reviewed by hand (complete). |
| `launcher/i18n/<code>.po` | Any other language (`de.po`, `fr.po`, `ru.po` ...). |

A text that has no translation in the `.po` file (empty `msgstr`, or marked `#, fuzzy`) falls back to the machine
translation, so a partial file is already useful.

## Translate with a text editor

1. Copy `launcher/i18n/ppl.pot` to `launcher/i18n/<code>.po` (two-letter code from the list in Settings > Language)
   and set `"Language: <code>\n"` in the header. Poedit, Lokalize and Gtranslator open these files too.
2. Fill in `msgstr` lines. Keep `%d`, `%s`, `%ld`, `%.1f` placeholders in the same order, and keep a trailing
   space or colon if the Turkish text has one (the text is followed by a value in the interface).
3. Check: `python3 tools/i18n_po.py check` (prints translated / missing / broken counts).
4. Open a pull request with the `.po` file only.

## Translate on the web (Weblate or Crowdin)

The repository is ready for both. A maintainer connects it once:

- **Weblate** (Hosted Weblate is free for libre projects): new component, *File format* = gettext PO,
  *File mask* = `launcher/i18n/*.po`, *Template for new translations* = `launcher/i18n/ppl.pot`,
  *Source language* = Turkish. Weblate then opens pull requests with the translations.
- **Crowdin** (free for open source): the `crowdin.yml` file at the repository root already lists the files.

## For developers

New `T("...")` texts need an English line before the tests pass (`crypto_test` checks that `en.po` covers every
text). After adding texts run:

```
python3 tools/i18n_po.py update   # refreshes ppl.pot and adds the new texts to every .po
python3 tools/i18n_po.py check --require en
```
