# Texts the user reads

Rules for every line of the status bar, the transfer panel, cards and messages (author, 2026-12-11).
Approved examples: `docs/design/mockups/status-texts.html` (43 lines; Ukrainian now / new, English new).

## Languages
- **English is DUO's main language.** The English source text (`tr()`) is written first and must read as natural
  English, the way a careful native writer would put it. It is never a translation from Ukrainian.
- Ukrainian (`translations/duo_uk.ts`) translates the meaning, in natural Ukrainian grammar, under the same rules.
  Neither language is translated word for word from the other.
- Build lines so that word order can differ per language: one `tr()` string with %1, %2 for the whole sentence,
  not pieces glued in code.
- Quotes: “…” in English, «…» in Ukrainian. Thousands: 11,446 in English, 11 446 (thin space) in Ukrainian.
  Plurals through `tr()` with %n (1 file / 2 files; 1 файл / 2 файли / 5 файлів).

## Ready for more languages
Other translations may come later (author, 2026-12-11). So, from now on:
- One whole sentence per `tr()` with %1, %2 placeholders; never build a sentence from pieces in code, never put
  grammar (endings, "з … у …") in code. Each language may reorder the placeholders.
- Quote marks are part of the translatable string, not added in code (“…”, «…», „…“ differ per language).
- Numbers, sizes, dates and times through `QLocale` of the UI language; plurals through %n.
- Give the translator context: a `//:` comment above `tr()` when a word alone is ambiguous (for example "Copy" the
  verb or the noun), and say what %1 and %2 are.
- Layouts take texts up to about 40 % longer than English without clipping (German, Polish); no text inside pictures.
- Adding a language means only a new `translations/duo_xx.ts`; no code changes.

## Rules (every language)
1. A line reads as one plain sentence: **what happened**, then **from “where” to “where”**, then after a colon
   **what exactly or why**. "Copied 137 of 250 files from “Photos” to “Archive”: the other 113 are already there · Details";
   "Скопійовано з «Фото» у «Архів» 137 файлів з 250: решта 113 там уже є · Подробиці".
2. The dot separator "·" stands only before links (Details, Retry, Cancel).
3. No arrows (→, ->) anywhere. A rename: "Renamed “a” to “b”" / "Перейменовано «a» на «b»".
4. What happened is true and comes first. The user's own cancel: "Cancelled copying …" / "Скасовано копіювання …",
   no colour. A failure not by the user's will: orange accent.
5. One action failed: "Could not …: reason" / "Не вдалося …: reason". Part of the files failed:
   "Could not copy 3 of 40 files …: reason" / "Не скопійовано … 3 файли з 40: reason".
6. One reason in the line. Several: "for two different reasons" / "з двох різних причин"; the reasons are in Details.
   Never glue reasons with a comma.
7. DUO never says "I" or "we" ("I don't open", "рахую"): use the action ("counting files…" / "підрахунок файлів…"),
   the passive ("will not be copied" / "не буде скопійовано") or DUO as the subject ("DUO opens at most 10 at once").
8. A waiting task says what it waits for: "waiting for its turn", "waiting until “Archive” is free",
   "waiting for your decision".
9. After the colon, use a verb where the line would sound cut: "the copies were moved to the Trash", not "copies in Trash".
10. Group headers inside Details stay short ("Not copied: you skipped"): there it is a list, not a sentence.

11. **Colour covers the whole sentence.** When a line is coloured (orange: waiting for the user or failed not by the
    user's will), the colour runs from the first word to the end of the sentence, including the part after the colon,
    so a sentence is never half coloured. Not coloured: the links after "·" (link style) and the right-hand columns
    (bytes, %, time left: grey). Colour is applied to the whole translated string in code, never with markup inside
    the translation, so every language gets it the same way.

## How it is kept
- `tests/tst_texts` reads every `translations/duo_*.ts` (English sources and each translation; per-language lists of
  quote marks and "I" phrases live in one table in the test) and fails on what a
  machine can see: arrows, "I"/"we" phrases, ASCII quotes around names, a double space, a "·" not followed by a link,
  unfinished translations.
- Every report that adds or changes a text the user reads has a section **New and changed texts**: a table with
  English and Ukrainian, before and after, and where it is shown. The manager reads the English first, then checks
  each line against these rules before accepting; a line that breaks them is fixed in the same pull request.
- A new kind of line that the rules do not cover: the worker writes it in "Blocked / questions", the manager asks the
  author and adds the answer here.
