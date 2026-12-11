# Texts the user reads

Rules for every line of the status bar, the transfer panel, cards and messages (author, 2026-12-11).
The approved examples are in `docs/design/mockups/status-texts.html` (43 lines, "now" and "new").
Ukrainian is checked first; English follows the same shape.

## Rules
1. A line reads as one plain sentence: **what happened**, then **з «звідки» у «куди»**, then after a colon
   **what exactly or why**. Example: "Скопійовано з «Фото» у «Архів» 137 файлів з 250: решта 113 там уже є · Подробиці".
2. The dot separator "·" stands only before links ("Подробиці", "Повторити дію", "Скасувати").
3. No arrows (→, ->) anywhere. Places: "з «…» у «…»"; a rename: "з «a» на «b»".
4. What happened is true and comes first. The user's own cancel: "Скасовано копіювання …", no colour.
   A failure not by the user's will: orange accent.
5. One action failed: "Не вдалося …: reason". Part of the files failed: "Не скопійовано … 3 файли з 40: reason".
6. One reason in the line. Several reasons: "з двох різних причин" (the count); the reasons are in "Подробиці".
   Never glue reasons with a comma.
7. DUO never says "I" ("не відкриваю", "рахую", "не копіюю"): use the name of the action ("підрахунок файлів…"),
   the passive ("не буде скопійовано") or DUO as the subject ("DUO не відкриває").
8. A waiting task says what it waits for: "чекає своєї черги", "чекає, поки звільниться «Архів»", "чекає на ваше рішення".
9. After the colon, use a verb where the line would sound cut: "копії переміщено в Кошик", not "копії в Кошику".
10. Names in «ялинки». Numbers with a thin space between thousands: 11 446. Grammar agrees with the number
    (1 папка, 2 папки, 5 папок): use the plural forms of `tr()`.
11. Inside "Подробиці" group headers stay short ("Не скопійовано: ви пропустили"): there it is a list, not a sentence.

## How it is kept
- `tests/tst_texts` reads `translations/duo_uk.ts` and fails on what a machine can see: arrows, "I" verbs from the
  list in the test, ASCII quotes around names, a double space, a "·" not followed by a link.
- Every report that adds or changes a text the user reads has a section **New and changed texts**: a table with the
  Ukrainian text before and after, and where it is shown. The manager checks each line against the rules above
  before accepting; a line that breaks them is fixed in the same pull request.
- A new kind of line that the rules do not cover: the worker writes it in "Blocked / questions", the manager asks the
  author and adds the answer here.
