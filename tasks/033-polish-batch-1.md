# 033: Polish batch 1 (small fixes collected in docs/POLISH.md) and human status texts

Status: done (PR #108, accepted 2026-12-11)
Roadmap item: polish of C6/C7 (author's rule: small fixes go as one batch).
Depends on: 032 (PR #105).
Branch: `task/033-polish-batch-1`, new pull request.

## Goal
Seven small fixes, human texts for the status bar and a test that keeps them, in one pull request. Each is short; test each one, but run only the probe scenes they touch
(`docs/WORKFLOW.md`). When an item is done, remove it from `docs/POLISH.md` in the same pull request.

## Items
1. **No bold verbs** in the status bar and the panel rows ("Копіювання", "Скасовано:", "Скопійовано"… regular weight).
   A task that waits for a decision: the verb **and its description** ("Копіювання з «Звідки (9)» у «Куди» · 5 файлів")
   in the orange accent; bytes and % stay grey. Mockup: `docs/design/mockups/status-no-bold.html` (author).
   Card titles and buttons of the conflict card are not part of this item.
2. **An English UI for pictures and probes:** a start option (for example `--lang en` or `DUO_LANG=en`) that loads no
   translation, so pictures can be made in English without renaming files. Not shown in the UI (the language setting
   is C10). Default stays the system language.
3. **README picture:** replace `docs/screenshots/016/1-few-tabs-both-panes.png` in `README.md` with a current one:
   English UI (item 2), dark theme, both panes with a few tabs and real-looking folders (no personal names), at the
   laptop's built-in screen size. New file under `docs/screenshots/readme/`.
4. **`resize-probe` on the laptop's built-in screen** (it knows only the main monitor; WORKFLOW rule).
5. **Paste of 100,000 files from another program (Ctrl+V):** gap 75 ms, target 50 ms (report 031). Read the names off
   the window's thread, as a drop already does, or explain why not.
6. **Gaps of 170-222 ms** while a paste of a cut or a Retry works (report 029): find the cause; fix it if small,
   otherwise write the cause and leave it in POLISH.md.
7. **CI time on Windows:** the job came close to its 20-minute limit (report 032: build 14 min, then stopped in "Test long
   paths again"). Make it shorter (for example a build cache, or run the second long-path pass only for the tests that
   need it); raise the limit only if that is not enough, and say by how much.

8. **Human texts for every line of the status bar and the panel** (author, 2026-12-11; approved list in
   `docs/design/mockups/status-texts.html`, which replaces the lower part of `status-no-bold.html`). Change the
   **English source texts first** (English is DUO's main language; author, 2026-12-11: it must read naturally, never as
   a translation from Ukrainian), then the Ukrainian translations in `translations/duo_uk.ts`. Where a line is built from pieces in code, make it one
   `tr()` sentence with placeholders, quotes inside the string and numbers through `QLocale` (other languages may come
   later; `docs/TEXTS.md`, "Ready for more languages"). Rules
   (full list in `docs/TEXTS.md`; examples below are Ukrainian, the English column has the matching source text):
   - The line reads as one plain sentence: what happened, then "з «звідки» у «куди»", then after a colon what exactly
     or why. The dot separator "·" is used only before links ("Подробиці", "Повторити дію").
   - Never an arrow for places or names ("з «a» на «b»" for a rename).
   - One action failed → "Не вдалося …: reason". Part of the files failed → "Не скопійовано … 3 файли з 40: reason".
     Several reasons → "з двох різних причин" (the count), the reasons only in "Подробиці". Never glue reasons with a comma.
   - What happened comes first and is true: the user cancelled → "Скасовано копіювання …" (no colour, rule of
     024-fix-1); something failed not by the user's will → orange accent.
   - Colour covers the whole sentence (author, 2026-12-11): an orange line is orange from the first word to the end,
     the part after the colon included; links after "·" keep the link style, bytes/%/time stay grey. Apply the colour
     to the whole translated string in code, no markup inside translations. Item 1 follows this rule too.
   - DUO never says "I" ("не відкриваю", "рахую"): use the name of the action ("підрахунок файлів…") or the passive.
   - Thousands by language: 11,446 in English, 11 446 (thin space) in Ukrainian, here and in "Details".
   - Quotes by language: “…” in English, «…» in Ukrainian.
   - Group headers inside "Подробиці" stay short ("Не скопійовано: ви пропустили"): there it is a list, not a sentence.
   - The same for move, delete, restore and every other verb. "Now" below is today's text; where it has "…" or %1,
     keep the real names and numbers.

   **Іде робота**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 1 | Копіювання з «Відео» у «Архів» · 4 папки, 24 файли | Копіювання з «Відео» у «Архів»: 4 папки, 24 файли | Copying from “Videos” to “Archive”: 4 folders, 24 files |
   | 2 | Видалення з «Фото» у Кошик · 12 файлів | Видалення з «Фото» в Кошик: 12 файлів | Moving to the Trash from “Photos”: 12 files |
   | 3 | Видалення з «Фото» назавжди · 3 файли | Видалення назавжди з «Фото»: 3 файли | Deleting for good from “Photos”: 3 files |
   | 4 | Завантаження з OneDrive · з «Фото» у «Архів» · 3 файли | Копіювання з «Фото» у «Архів»: 3 файли, завантажуються з OneDrive | Copying from “Photos” to “Archive”: 3 files, downloading from OneDrive |
   | 5 | Копіювання з «A» у «B» · рахую… | Копіювання з «A» у «B»: підрахунок файлів… | Copying from “A” to “B”: counting files… |
   | 6 | Копіювання з «A» у «B» · у черзі | Копіювання з «A» у «B»: чекає своєї черги | Copying from “A” to “B”: waiting for its turn |
   | 7 | Переміщення з «Telegram Desktop» у «Архів» · 1 папка · чекає: ці папки вже в роботі | Переміщення з «Telegram Desktop» у «Архів»: 1 папка, чекає, поки звільниться «Архів» | Moving from “Telegram Desktop” to “Archive”: 1 folder, waiting until “Archive” is free |
   | 8 | Копіювання з «A» у «B» · чекає на вашу відповідь | Копіювання з «A» у «B»: чекає на ваше рішення | Copying from “A” to “B”: waiting for your decision |
   | 9 | Скасування · скопіювати 12 файлів | Скасування копіювання 12 файлів | Undoing the copy of 12 files |

   **Результат копіювання й переміщення**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 10 | Скопійовано з «A» у «B» · 4 папки, 24 файли | Скопійовано з «A» у «B»: 4 папки, 24 файли | Copied from “A” to “B”: 4 folders, 24 files |
   | 11 | Скопійовано з «Фото» у «Архів» · 137 з 250 · 113 пропущено: такі самі вже є · Подробиці | Скопійовано з «Фото» у «Архів» 137 файлів з 250: решта 113 там уже є · Подробиці | Copied 137 of 250 files from “Photos” to “Archive”: the other 113 are already there · Details |
   | 12 | Не скопійовано з «Фото» у «Архів» · 3 з 40 · немає доступу до «Зміна» · Подробиці | Не скопійовано з «Фото» у «Архів» 3 файли з 40: немає доступу до «Зміна» · Подробиці | Could not copy 3 of 40 files from “Photos” to “Archive”: no access to “Shifts” · Details |
   | 13 | Не скопійовано з «Звіти» у «Флешка» · 1 з 12 · 2 причини · Подробиці | Не скопійовано з «Звіти» у «Флешка» 1 файл з 12, з двох різних причин · Подробиці | Could not copy 1 of 12 files from “Reports” to “USB drive”, for two different reasons · Details |
   | 14 | Скопійовано з «Temp» у «1111…» · папку … не можна скопіювати в саму себе, ви скасували · Подробиці | Скасовано копіювання з «Temp» у «1111…»: встигло скопіюватися 11 446 з 1 133 750 · Подробиці | Cancelled copying from “Temp” to “1111…”: 11,446 of 1,133,750 were copied · Details |
   | 15 | Переміщено %1 / Не переміщено … | так само, як копіювання: Переміщено з «A» у «B»: … | the same as copying: Moved from “A” to “B”: … |

   **Результат видалення**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 16 | Видалено з «Фото» у Кошик · 12 файлів | Переміщено в Кошик з «Фото»: 12 файлів | Moved to the Trash from “Photos”: 12 files |
   | 17 | Видалено назавжди: 3 файли | Видалено назавжди з «Фото»: 3 файли | Deleted for good from “Photos”: 3 files |
   | 18 | Видалено … · назавжди: 1 файл | Переміщено в Кошик з «Фото»: 12 файлів; 1 видалено назавжди, бо не вмістився в Кошик | Moved to the Trash from “Photos”: 12 files; 1 deleted for good because it did not fit in the Trash |
   | 19 | Не видалено: «звіт.pdf» відкритий в іншій програмі | Не вдалося видалити «звіт.pdf»: він відкритий в іншій програмі | Could not delete “report.pdf”: it is open in another program |

   **Скасування й повторення (Ctrl+Z / Ctrl+Y)**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 20 | Скасовано: створити папку «Рахунки» | Скасовано створення папки «Рахунки» | Undid creating the folder “Invoices” |
   | 21 | Не скасовано: створити папку «Рахунки» · у папці вже є файли | Не вдалося скасувати створення папки «Рахунки»: у ній уже є файли | Could not undo creating the folder “Invoices”: it already has files in it |
   | 22 | Скасовано: перейменувати «a» на «b» | Скасовано перейменування з «a» на «b» | Undid renaming “a” to “b” |
   | 23 | Скасовано: скопіювати 12 файлів | Скасовано копіювання 12 файлів: копії переміщено в Кошик | Undid copying 12 files: the copies were moved to the Trash |
   | 24 | Скасовано: перемістити 12 файлів | Скасовано переміщення 12 файлів: їх повернуто в «Фото» | Undid moving 12 files: they are back in “Photos” |
   | 25 | Скасовано: видалити 3 файли | Скасовано видалення 3 файлів: їх відновлено в «Фото» | Undid deleting 3 files: they were restored to “Photos” |
   | 26 | Повторено: скопіювати 12 файлів | Повторено копіювання 12 файлів | Redid copying 12 files |
   | 27 | Не скасовано: попереднє скасування або повторення ще триває | Зачекайте: попереднє скасування ще триває | Please wait: the previous undo is still running |
   | 28 | Нічого скасовувати / Нічого повторювати | без змін | unchanged (Nothing to undo / Nothing to redo) |

   **Окремі дії**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 29 | Перейменовано: «a» → «b» | Перейменовано «a» на «b» | Renamed “a” to “b” |
   | 30 | Не перейменовано: така назва вже є в цій папці | Не вдалося перейменувати «a»: така назва вже є в цій папці | Could not rename “a”: that name is already used in this folder |
   | 31 | Папку не створено: немає доступу до «Фото» | Не вдалося створити папку: немає доступу до «Фото» | Could not create the folder: no access to “Photos” |
   | 32 | Файл не створено: на диску немає місця | Не вдалося створити файл: на диску немає місця | Could not create the file: the disk is full |
   | 33 | Не відкрито «звіт.xyz»: немає програми для файлів .xyz | Не вдалося відкрити «звіт.xyz»: немає програми для файлів .xyz | Could not open “report.xyz”: no program opens .xyz files |
   | 34 | Відкрито 10 з 25: більше 10 за раз не відкриваю | Відкрито 10 файлів з 25: більше 10 за раз DUO не відкриває | Opened 10 of 25 files: DUO opens at most 10 at once |
   | 35 | … папки відкриваю по одній | … папки відкриваються по одній | … folders open one at a time |
   | 36 | … система не сказала чому | … система не пояснила чому | … the system did not say why |

   **Буфер обміну**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 37 | Скопійовано імена: 3 | Скопійовано 3 імені | Copied 3 names |
   | 38 | Скопійовано шляхи: 3 | Скопійовано 3 шляхи | Copied 3 paths |
   | 39 | Не скопійовано: буфер обміну зайнятий, спробуйте ще раз | Не вдалося скопіювати: буфер обміну зайнятий іншою програмою, спробуйте ще раз | Could not copy: another program is using the clipboard, try again |
   | 40 | Не переміщено: файли вже в цій папці | Нічого не переміщено: файли вже в цій папці | Nothing moved: the files are already in this folder |
   | 41 | У буфері обміну немає файлів | без змін | unchanged (There are no files on the clipboard) |

   **Картка конфлікту (лише там, де DUO говорить від себе «я»)**

   | # | Now (uk) | New (uk) | New (English, source) |
   |---|---|---|---|
   | 42 | точно такі самі (назва, розмір і дата): їх не копіюю | точно такі самі (назва, розмір і дата): їх не буде скопійовано | exactly the same (name, size and date): they will not be copied |
   | 43 | рахую… | підрахунок файлів… (див. рядок 5) | counting files… (see line 5) |


9. **A test that guards the texts** (author, 2026-12-11: "control these status bar moments in the future"). Add
   `tests/tst_texts` that reads every `translations/duo_*.ts` (English sources and each translation; more languages
   may come later, so per-language lists sit in one table and a new language needs only a new row) and fails, naming the context and the source text, on:
   an arrow (→, ->, ⇒); a first-person phrase from lists kept in the test (English: "I ", "I'm", "we "; Ukrainian:
   відкриваю, рахую, копіюю, переміщую, видаляю, не можу, не знаю); ASCII quotes "…" around a name (English source must use “…”, Ukrainian «…»); a double space; "·"
   followed by anything other than a link word ("Details", "Retry", "Cancel" and their Ukrainian translations); an unfinished or empty
   translation. Rules and how they are kept: `docs/TEXTS.md`. Fix every line the test finds. If a rule gives false
   alarms on a correct line, narrow the rule and say so in the report; do not add exceptions line by line.

## Acceptance criteria
1. Each item: done with a test or a number (item 8: a test for each group of the table above, at least one line each, cancel + failure
   together included), or (items 5-7 only) the cause written and the item left in POLISH.md.
2. Screenshots (English, dark) for items 1 and 3 in `docs/screenshots/033/`.
3. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP". Windows job
   time before and after in the report. Wait for CI and read the logs before handing in the report.
4. `reports/033.md`, with the section "New and changed texts" (`docs/WORKFLOW.md`).

## Manual checks for the author
1. Copy a folder where a file already exists: while the card waits, the status bar line is orange in its left part,
   nothing is bold.
2. The GitHub page shows the new English dark picture.
