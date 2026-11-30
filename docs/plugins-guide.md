# Руководство разработчика плагинов для freshGram

Плагины freshGram (формат пакета `.fgpl`, система `fgpl`) запускаются **изолированно от основного процесса клиента** — внутри WebAssembly-песочницы (Wasmtime WASI) в отдельном хост-процессе с системным сэндбоксом ОС. Весь доступ к сообщениям, чатам, сети, хранилищу и интерфейсу проходит через брокер `fgpl` по бинарному протоколу CBOR и строго ограничивается выданными разрешениями, квотами и проверками схемы.

Поддерживаются два типа runtime:
- **Python** (`runtime.kind: "python"`) — код на Python исполняется в изолированном Wasm-интерпретаторе CPython из комплекта плагинного runtime.
- **WebAssembly** (`runtime.kind: "wasm"`) — скомпилированный `.wasm`-модуль на **Rust**, **C** или любом другом языке с поддержкой `wasm32-wasip1` и импорта `freshgram::call`.

Исходные SDK и примеры находятся в репозитории в каталоге `Telegram/plugins_sdk/`:
- Python SDK: `Telegram/plugins_sdk/python/freshgram/`
- Пример Python: `Telegram/plugins_sdk/examples/hello/`
- Rust SDK и пример: `Telegram/plugins_sdk/rust/`
- C SDK и пример: `Telegram/plugins_sdk/c/`

---

## Содержание

1. [Быстрый старт](#быстрый-старт)
   - [Python-плагин](#вариант-1-python-плагин)
   - [Rust-плагин (Wasm)](#вариант-2-rust-плагин-wasm)
   - [C-плагин (Wasm)](#вариант-3-c-плагин-wasm)
2. [Устройство `manifest.json` (schema 1)](#устройство-manifestjson-schema-1)
3. [Разрешения (`permissions`)](#разрешения-permissions)
4. [События, команды, меню и перехватчики (`contributes`)](#события-команды-меню-и-перехватчики-contributes)
5. [Программный API и SDK](#программный-api-и-sdk)
6. [Декларативный UI (`settings_page`, `dialog`, `window`)](#декларативный-ui-settings_page-dialog-window)
7. [Квоты, таймауты и ограничения безопасности](#квоты-таймауты-и-ограничения-безопасности)
8. [Упаковка, подпись и отладка (`fgpl_tool`)](#упаковка-подпись-и-отладка-fgpl_tool)

---

## Быстрый старт

### Вариант 1: Python-плагин

Создайте каталог проекта со следующими файлами:

```text
my-plugin/
├── manifest.json
└── main.py
```

`manifest.json`:

```json
{
  "schema": 1,
  "id": "dev.example.greeter",
  "name": "Greeter",
  "version": "1.0.0",
  "description": {
    "default": "Counts incoming messages and replies to /hello.",
    "ru": "Считает входящие сообщения и отвечает на /hello."
  },
  "author": { "name": "Example Dev" },
  "license": "MIT",
  "compat": {
    "freshgram": ">=7.0.0 <8.0.0",
    "api": 8
  },
  "runtime": {
    "kind": "python",
    "entry": "main.py"
  },
  "permissions": {
    "required": [
      { "id": "messages.read", "reason": "Reads incoming message events." },
      { "id": "messages.send", "reason": "Replies to the /hello command." },
      { "id": "storage.private", "reason": "Stores message counter." },
      { "id": "ui.command", "reason": "Registers the /hello command." },
      { "id": "ui.toast", "reason": "Shows short status toasts." }
    ]
  },
  "contributes": {
    "events": ["message.new"],
    "commands": [
      { "name": "hello", "description": "Send current counter" }
    ]
  }
}
```

`main.py`:

```python
import freshgram


@freshgram.on("message.new")
def on_message(event):
    count = freshgram.storage.get("count", 0) + 1
    freshgram.storage.set("count", count)


@freshgram.on_command("hello")
def on_hello(event):
    count = freshgram.storage.get("count", 0)
    freshgram.messages.send(
        event["chat"],
        f"Hello! Messages counted: {count}.",
    )
    freshgram.ui.toast("Sent counter")


freshgram.run()
```

#### Асинхронные вызовы в Python

Для сетевых запросов и других долгих операций используйте `from freshgram import aio` и `async def` в обработчиках. В одном плагине могут одновременно ожидать ответа до **32** корутин/вызовов. Обычный `asyncio` не используется — цикл событий встроен в `freshgram`:

Для примера ниже добавьте команду `weather` в `contributes.commands` и разрешение `net.https` в `permissions.required`.

```python
import freshgram
from freshgram import aio


@freshgram.on_command("weather")
async def weather(event):
    response = await aio.net.get("https://example.org/weather")
    await aio.ui.toast(response.text()[:100])


freshgram.run()
```

---

### Вариант 2: Rust-плагин (Wasm)

1. Добавьте в `Cargo.toml` зависимость на крейт `freshgram` (`Telegram/plugins_sdk/rust`) и соберите `cdylib`:

```toml
[package]
name = "counter"
version = "0.1.0"
edition = "2021"

[lib]
crate-type = ["cdylib"]

[dependencies]
freshgram = { path = "../../" }
```

2. Реализуйте `src/lib.rs` с макросом `freshgram::plugin!`:

```rust
use freshgram::{log, storage_get, storage_set, Value};

fn init(_info: &Value) -> i32 {
    let _ = log("counter ready");
    0
}

fn event(event: &Value) -> i32 {
    let chat = event.get("chat").and_then(Value::as_i64).unwrap_or(0);
    let count = storage_get("count")
        .ok()
        .flatten()
        .and_then(|v| v.as_i64())
        .unwrap_or(0)
        + 1;
    if storage_set("count", count).is_err() {
        return 1;
    }
    let _ = storage_set("last_chat", chat);
    0
}

freshgram::plugin!(init = init, event = event);
```

3. Соберите под цель `wasm32-wasip1`:

```bash
cargo build --target wasm32-wasip1 --release
```

4. В `manifest.json` укажите `runtime`:

```json
"runtime": {
  "kind": "wasm",
  "module": "counter.wasm",
  "language": "rust"
}
```

---

### Вариант 3: C-плагин (Wasm)

Однофайловый заголовок `Telegram/plugins_sdk/c/freshgram.h` включает встроенный CBOR-кодер/декодер и обёртки над `freshgram::call`:

```c
#include "freshgram.h"

int fg_plugin_init(fg_value info) {
    (void)info;
    fg_log("counter ready");
    return 0;
}

int fg_plugin_event(fg_value event) {
    fg_i64 chat = 0;
    fg_as_int(fg_find(event, "chat"), &chat);

    fg_i64 count = 0;
    if (fg_storage_get_int("count", &count) != FG_OK) {
        return 100;
    }
    count += 1;
    if (fg_storage_set_int("count", count) != FG_OK) {
        return 200;
    }
    fg_storage_set_int("last_chat", chat);
    return (int)count;
}
```

Любой `.wasm`-модуль должен экспортировать `memory` и либо тройку функций **reactor-модели** (`fg_alloc`, `fg_init`, `fg_on_event` — крейт Rust и `freshgram.h` экспортируют их автоматически), либо точку входа `_start` (для командного режима, как WASI CLI / Python). Из импортов разрешены только `freshgram::call` и стандартные функции `wasi_snapshot_preview1`.

---

## Устройство `manifest.json` (schema 1)

`fgpl_tool pack` автоматически пересчитывает `files` (SHA-256) и удаляет/перезаписывает `signature` (если передан ключ `--key`). При разработке вручную в каталоге поле `files` всё равно требуется валидатором пакета; удобнее формировать итоговый `.fgpl` через `fgpl_tool pack`.

### Поля верхнего уровня

| Поле | Тип / обязательность | Описание |
|---|---|---|
| `schema` | `1` (обязательно) | Версия формата манифеста. Должна быть равна `1`. |
| `id` | `string` (обязательно) | Reverse-DNS идентификатор в нижнем регистре (`[a-z0-9.-]`, длина `5..64`, минимум одна точка, без двойных точек/дефисов). Нельзя использовать `freshgram` или `snowyfluffy` в качестве сегмента. |
| `name` | `Localized` (обязательно) | Строка или объект `{ "default": "...", "ru": "..." }` (до 80 байт). Не может имитировать название приложения (`Telegram`, `freshGram`, `AyuGram`). |
| `version` | `string` (обязательно) | SemVer, например `"1.0.0"`. |
| `description` | `Localized` | Описание плагина (до 1000 байт, допускаются переносы строк). |
| `author` | `object` | `{ "name": "...", "url": "https://...", "contact": "..." }`. `author.name` не может содержать зарезервированные имена (`freshgram`, `snowyfluffy`, в т.ч. через кириллические омоглифы). |
| `license` | `string` | Идентификатор лицензии, например `"MIT"`. |
| `homepage`, `repository`, `support` | `string` | Ссылки `https://...`. |
| `changelog` | `string` | Относительный путь к текстовому файлу изменений внутри пакета. |
| `icon` | `string` | Относительный путь к PNG-иконке плагина (до 256 KiB). |
| `categories` | `string[]` | До 8 токенов в нижнем регистре (`[a-z0-9-]`, до 32 символов). |
| `keywords` | `string[]` | До 16 токенов в нижнем регистре (`[a-z0-9-]`, до 32 символов). |
| `locales` | `string[]` | До 64 кодов языков (`"en"`, `"ru"`, `"pt-BR"` и т.п.). |
| `compat` | `object` (обязательно) | Совместимость с приложением и API (см. ниже). |
| `runtime` | `object` (обязательно) | Тип среды исполнения, входная точка и лимиты ресурсов. |
| `activation` | `object` | Триггеры запуска `on` и фоновый режим `background`. |
| `permissions` | `object` | `required` и `optional` разрешения (всего до 64 элементов в списке). |
| `contributes` | `object` | События, меню, команды, диплинки, перехватчики, провайдеры. |
| `dependencies` / `conflicts` | `array` | Зависимости и несовместимые плагины `[{ "id": "...", "version": ">=1.0.0" }]`. |
| `storage` | `object` | `{ "schema": 1..100000, "export": { "prefixes": [...], "exclude": [...] } }`. |
| `updates` | `object` | `{ "feed": "https://..." }`. |
| `files` | `object` (обязательно) | Карта `{ "relative/path": "sha256-<base64>" }` (заполняется `fgpl_tool pack`). |
| `signature` | `object` | `{ "alg": "ed25519", "publicKey": "<base64>", "value": "<base64>" }`. |

### `compat`

```json
"compat": {
  "freshgram": ">=7.0.0 <8.0.0",
  "testedWith": "7.6.1",
  "api": { "min": 6, "max": 9 },
  "requires": ["menu.message", "translate.provide"],
  "accounts": { "premium": false }
}
```

- `freshgram` (обязательно): диапазон SemVer версий freshGram.
- `api`: число `1..1000` или объект `{ "min", "max" }`. Текущий клиент freshGram передаёт в среду плагинов `apiLevel = 8` (`fgpl::api::kVersion` в хосте — `9`). Если указать число `8` или диапазон `{ "min": 6, "max": 9 }`, плагин будет совместим с обоими.
- `requires`: до 32 требуемых возможностей среды (названия разрешений или `menu.<surface>` — например, если системный трей отключён, `menu.tray` отсутствует в среде).
- `accounts.premium`: если `true`, плагин требует Telegram Premium.

### `runtime` и `limits`

Для Python:
```json
"runtime": {
  "kind": "python",
  "entry": "main.py",
  "pythonVersion": "3.12",
  "abi": 1,
  "limits": {
    "memoryMb": 64,
    "eventTimeoutMs": 500,
    "storageMb": 10
  }
}
```

Для Wasm:
```json
"runtime": {
  "kind": "wasm",
  "module": "plugin.wasm",
  "language": "rust",
  "abi": 1,
  "limits": {
    "memoryMb": 64,
    "eventTimeoutMs": 500,
    "storageMb": 10
  }
}
```

Диапазоны `runtime.limits`:
- `memoryMb`: `1..1024` (по умолчанию `64` МиБ).
- `eventTimeoutMs`: `10..60000` мс (по умолчанию `500` мс на синхронный шаг обработчика).
- `storageMb`: `0..1024` (по умолчанию `10` МиБ квоты на `storage` + `sql`).

### `activation`

```json
"activation": {
  "on": ["startup", "command", "event"],
  "background": false
}
```

Допустимые значения `activation.on` (до 16):
`startup`, `command`, `event`, `menu`, `settings`, `message`, `timer`, `translate`, `ai`, `toast`, `link`, `transcribe`.

Если `background: true`, требуется разрешение `background` в `permissions`.

---

## Разрешения (`permissions`)

Каждая запись в `permissions.required` или `permissions.optional`:

```json
{
  "id": "messages.read",
  "reason": {
    "default": "Counts incoming messages.",
    "ru": "Считает входящие сообщения."
  }
}
```

Дополнительные поля:
- `scope` (только для `messages.read`): `"selected"` или `"all"`.
- `mode` (обязательно для `fs.folder`): `"read"` или `"write"`.
- `ports` (обязательно для `net.local`): массив из `1..16` портов или диапазонов, например `[8080, "9000-9010"]` (в пределах `1..65535`).

### Полный список известных разрешений

- **Сообщения и медиа:**
  `messages.read`, `messages.read_deleted`, `messages.send`, `messages.edit`, `messages.delete`, `messages.react`, `messages.ids`, `messages.history`, `messages.transform_outgoing`, `messages.transform_incoming`, `media.read`, `media.read_outgoing`, `media.download`, `image.process`.
- **Чаты, пользователи, папки и контакты:**
  `chats.list`, `chat.info`, `chats.active`, `chats.activity`, `chats.manage`, `chats.moderate`, `users.info`, `users.presence`, `contacts.list`, `contacts.manage`, `folders.list`, `folders.manage`, `stories.read`, `calls.activity`, `bots.inline`, `composer.draft`.
- **Аккаунт, настройки и статус клиента:**
  `account.info`, `stars.balance`, `settings.read`, `settings.write`, `app.activity`, `ghost.control`, `notifications`, `notifications.suppress`.
- **Интерфейс:**
  `ui.menu`, `ui.command`, `ui.link`, `ui.settings_page`, `ui.composer_button`, `ui.dialog`, `ui.toast`, `ui.badges`.
- **Сеть, хранилище, файлы, фон и система:**
  `net.https`, `net.ws`, `net.tcp`, `net.udp`, `net.local`, `storage.private`, `storage.sql`, `fs.user_selected`, `fs.folder`, `clipboard`, `background`, `plugins.message`.
- **Провайдеры функций клиента:**
  `translate.provide`, `ai.provide`, `transcribe.provide`.

### Обязательные пары `contributes` ↔ `permissions`

Манифест не пройдёт валидацию, если не запрошены соответствующие разрешения:
- `contributes.menus` → `ui.menu` (а если `surface == "composer"`, дополнительно `ui.composer_button`)
- `contributes.commands` → `ui.command`
- `contributes.links` → `ui.link`
- `contributes.settingsPage: true` → `ui.settings_page`
- `contributes.messages.from` → `plugins.message`
- `contributes.translator` → `translate.provide`
- `contributes.aiProvider` → `ai.provide`
- `contributes.transcriber` → `transcribe.provide` и `media.read`
- `contributes.outgoing` → `messages.transform_outgoing`
- `contributes.incoming` → `messages.transform_incoming`
- `activation.background: true` → `background`

---

## События, команды, меню и перехватчики (`contributes`)

### События (`contributes.events`)

| Событие | Необходимое разрешение | Описание |
|---|---|---|
| `message.new` | `messages.read` | Новое сообщение |
| `message.edited` | `messages.read` | Редактирование сообщения |
| `message.deleted` | `messages.read` | Удаление сообщения (в связке с правами на чтение) |
| `message.reaction` | `messages.read` | Изменение реакций |
| `message.pinned` | `messages.read` | Закрепление сообщения |
| `chat.opened` | `chats.active` | Открытие/переключение активного чата |
| `chat.typing` | `chats.activity` | Индикатор набора / действия в чате |
| `chat.read` | `chats.activity` | Обновление прочитанного статуса |
| `chat.member` | `chats.activity` | Изменение участников |
| `chat.title_changed` | `chats.activity` | Смена названия чата |
| `user.status` | `users.presence` | Смена онлайн-статуса пользователя |
| `story.new` | `stories.read` | Новая история |
| `call.incoming` | `calls.activity` | Входящий звонок |
| `call.ended` | `calls.activity` | Завершение звонка |

Дополнительно в `contributes.eventFilters` можно отфильтровать доставку событий по `chats` (ID чатов) или `chat_types` (`"user"`, `"bot"`, `"self"`, `"group"`, `"supergroup"`, `"forum"`, `"channel"`).

### Меню (`contributes.menus`)

До 32 пунктов. Поля:
- `surface` (обязательно): `message`, `chat`, `profile`, `composer`, `main_menu`, `tray`, `selection`, `shared_media`
- `id` (обязательно), `title` (локализованный, обязательно), `icon`, `priority`
- `when`: `{ "chat_types": [...], "out": true/false, "has_media": true/false, "has_text": true/false, "forwarded": true/false, "media": [...] }`.
  Типы `media`: `photo`, `video`, `gif`, `round`, `voice`, `audio`, `file`, `sticker`, `poll`, `contact`, `location`, `webpage`, `other`. Ключи сообщения (`out`, `has_media`, `has_text`, `forwarded`, `media`) доступны только на поверхностях `message`, `selection`, `shared_media`.

Обработка клика в Python: `@freshgram.on_menu("my_id")` (или с `surface="message"`).

### Команды и диплинки (`contributes.commands`, `contributes.links`)

- `commands`: массив `[{ "name": "hello", "description": "..." }]` (до 32). Вызывается как `/hello` или `/hello@your.plugin.id` при конфликте имён. В Python — `@freshgram.on_command("hello")`.
- `links`: массив `[{ "path": "open", "description": "..." }]` (до 16). Открывает ссылки вида `tg://plugin/<plugin.id>/<path>?key=val`. В Python — `@freshgram.on_link("open")`.

### Свои иконки (`contributes.icons`)

Можно объявить до **32** пользовательских иконок в `contributes.icons`: `{ "my_icon": "icons/my_icon.png" }` (поддерживаются `.png` и `.svg`, файлы должны войти в пакет).

### Провайдеры перевода, AI и транскрибации

1. **Переводчик (`contributes.translator`)**:
   В манифесте:
   ```json
   "contributes": {
     "translator": {
       "name": "My Translator",
       "languages": ["en", "ru", "de"],
       "maxChars": 4096
     }
   }
   ```
   (`maxChars` — `64..8192`, по умолчанию `4096`; `languages` — опциональный список до 200 ISO-кодов).
   В Python (`on_translate(markdown=False)`): функция принимает `(items, to)`, где `items` — список до 20 строк, `to` — код языка, и возвращает список строк той же длины:
   ```python
   @freshgram.on_translate
   async def translate(items, to):
       return [await call_api(text, to) for text in items]
   ```

2. **AI-провайдер (`contributes.aiProvider`)**:
   В манифесте: `{ "name": "My AI", "maxChars": 4096 }`.
   В Python (`@freshgram.on_ai`): функция получает `dict` с `text` и опциональными полями (`translate_to`, `tone`, `prompt`, `proofread`, `emojify`) и возвращает итоговый текст.

3. **Распознавание речи (`contributes.transcriber`)**:
   В манифесте: `{ "name": "My STT", "maxSeconds": 300 }` (`5..3600`).
   В Python (`@freshgram.on_transcribe`): функция получает `dict` с `chat`, `message`, `duration`, `video`. Аудио/видео загружается через `media.get(chat, message, download=True)` (нужны `media.read` и `media.download`).

### Перехватчики исходящих и входящих (`contributes.outgoing`, `contributes.incoming`)

Позволяют изменять, задерживать или отменять сообщения:
- Общие поля: `onFailure` (`"pass"` или `"block"`), `priority` (`-1000..1000`), `filter` (`{ "chats": [...], "chat_types": [...] }`).
- Для `outgoing`: `media` (`bool`, включает подписи к отправляемым файлам), `final` (`bool` — после изменения более поздние неблокирующие хуки не увидят отправку). Методы ответа: `messages.set_outgoing(...)`, `messages.drop_outgoing(reason)`, `messages.outgoing_file(index)`.
- Для `incoming`: `mode` (`"swap"` или `"hold"`), `service` (`bool`). Методы ответа: `messages.set_incoming(...)`, `messages.hide_incoming(reason)`, `messages.silence_incoming()`.

### Декораторы событий в Python SDK

- Жизненный цикл и таймеры: `@on_init`, `@on(pattern)`, `@on_timer(timer_id=None)`, `@on_app_focus`, `@on_app_blur`
- Действия пользователя и UI: `@on_menu(menu_id, surface=None)`, `@on_command(name)`, `@on_link(path=None)`, `@on_badge_click(badge_id=None)`, `@on_settings_open`, `@on_setting(item_id=None)`, `@on_dialog(item_id=None)`, `@on_window(window_id, item_id=None)`, `@on_long_click(item_id=None, window=None)`, `@on_toast(action_id=None)`, `@on_toast_close(action_id=None)`
- Чаты и провайдеры: `@on_chat_opened`, `@on_typing`, `@on_read`, `@on_member`, `@on_title_changed`, `@on_pinned`, `@on_story`, `@on_call`, `@on_user_status`, `@on_media_progress`, `@on_plugin_message(sender=None)`, `@on_translate`, `@on_ai`, `@on_transcribe`.

---

## Программный API и SDK

В Python все вызовы доступны синхронно через `freshgram.<ns>.<method>(...)` и асинхронно (с `await`) через `from freshgram import aio`:

| Пространство имён | Основные методы | Требуемые разрешения |
|---|---|---|
| `storage` | `get`, `set`, `delete`, `keys`, `usage` | `storage.private` |
| `sql` | `run`, `batch`, `usage` (изолированный SQLite-файл плагина) | `storage.sql` |
| `net` | `fetch`, `get`, `post`, `ws`, `tcp`, `udp` | `net.https` / `net.ws` / `net.tcp` / `net.udp` / `net.local` |
| `ui` | `toast`, `open_settings`, `settings_page`, `dialog`, `close_dialog`, `window`, `update_window`, `close_window` | `ui.toast`, `ui.settings_page`, `ui.dialog` |
| `messages` | `send`, `send_media`, `send_poll`, `edit`, `set_display`, `edit_media`, `delete`, `forward`, `react`, `reactions`, `search`, `get`, `history`, `reply_chain`, `pinned`, `scheduled`, `scheduled_delete`, `pin`, `unpin`, а также методы хуков (`set_outgoing`, `drop_outgoing`, `outgoing_file`, `set_incoming`, `hide_incoming`, `silence_incoming`) | `messages.read`, `messages.send`, `messages.edit`, `messages.delete`, `messages.react`, `messages.history`, `messages.transform_*` |
| `chats` | `list`, `info`, `mark_read`, `action`, `members`, `admins`, `ban`, `unban`, `mute`, `archive`, `pin` | `chats.list`, `chat.info`, `chats.manage`, `chats.moderate` |
| `composer` | `draft`, `set_draft`, `insert` | `composer.draft` |
| `media` | `get`, `list` | `media.read`, `media.download` |
| `users` / `channels` | `info`, `resolve`, `photo`, `block`, `unblock` (для `users`) | `users.info`, `contacts.manage` |
| `contacts` / `folders` | `contacts.list`, `contacts.add`, `folders.list`, `folders.add_chat`, `folders.remove_chat` | `contacts.*`, `folders.*` |
| `stickers` / `bots` | `stickers.send/search/recent`, `bots.inline_query/send_inline_result/press_button` | `messages.send`, `bots.inline` |
| `badges` / `notify` | `badges.set(user, items)` (до 4 бейджей), `badges.clear`, `notify.show`, `notify.set_rules` | `ui.badges`, `notifications`, `notifications.suppress` |
| `files` / `fs` / `clipboard` | `files.pick`, `files.save`, `fs.list/stat/read/write/mkdir/remove/rename`, `clipboard.read/write` | `fs.user_selected`, `fs.folder`, `clipboard` |
| `image` | `info`, `resize`, `convert`, `crop` | `image.process` |
| `timers` / `plugins` | `timers.set/clear/list`, `plugins.send(to, data)`, `plugins.peers()` | `plugins.message` (для `plugins.send`) |
| `account` / `stars` / `settings` / `ghost` | `account.info`, `stars.balance`, `settings.read/set`, `ghost.get/set` | `account.info`, `stars.balance`, `settings.*`, `ghost.control` |
| Служебные | `freshgram.info()`, `freshgram.time()`, `freshgram.log(text)`, `freshgram.unload()` | — |

### Ошибки Python SDK (`freshgram._errors`)

Коды ответов брокера отображаются в исключения Python (и в `ErrorKind` / `FG_*` в Rust и C):

| Код брокера | Python исключение | C (`freshgram.h`) | Смысл |
|---|---|---|---|
| `denied` | `Denied` | `FG_DENIED` | Нет разрешения, доступа к чату или истекло окно действия пользователя |
| `invalid` | `Invalid` | `FG_INVALID` | Некорректные аргументы, SQL или дерево UI |
| `not_found` | `NotFound` | `FG_NOT_FOUND` | Чат, сообщение, ключ или файл не найдены |
| `quota` | `QuotaExceeded` | `FG_QUOTA` | Превышена квота `storage`/`sql` (или лимит ключей `4096`) |
| `limit` | `LimitExceeded` | `FG_LIMIT` | Превышение rate-limit или максимального размера |
| `unavailable` | `Unavailable` | `FG_UNAVAILABLE` | Функция, сеть или сервис временно недоступны |
| `failed` | `Failed` | `FG_FAILED` | Ошибка выполнения операции |

---

## Декларативный UI (`settings_page`, `dialog`, `window`)

Страница настроек или диалоговое окно описывается словарём:

```python
@freshgram.on_settings_open
def open_settings(event):
    enabled = freshgram.storage.get("enabled", True)
    freshgram.ui.settings_page(
        "My Plugin Settings",
        items=[
            {"type": "header", "text": "General"},
            {"type": "toggle", "id": "enabled", "label": "Enable feature", "value": enabled},
            {"type": "input", "id": "prefix", "label": "Prefix", "value": "!"},
            {"type": "button", "id": "reset", "label": "Reset counter", "style": "danger"},
        ],
        buttons=[
            {"id": "save", "label": "Save", "style": "primary"},
        ],
    )
```

В верхнем объекте страницы допускаются ключи `title`, `items` (до 64 элементов на уровень), `buttons` (до **3** кнопок, `style`: `"default"`, `"primary"`, `"danger"`, `label` до 40 символов) и `closable`.

### Поддерживаемые элементы (`type`)

1. `header` — заголовок раздела (`text` до 120 символов, без переносов).
2. `text` — текстовый блок (`text` до 1000 символов с переносами; `style`: `title`, `subtitle`, `muted`, `accent`, `danger`).
3. `code` — моноширинный блок (`text` до 1000 символов).
4. `divider` — разделитель.
5. `link` — внешняя ссылка (`label`, обязательный `https://`-URL до 512 символов, опционально `icon`).
6. `progress` — индикатор прогресса (`label`, `value` от `-1` для неопределённого до `100`).
7. `toggle` — переключатель (`id`, `label`, `value`, `hint`, `disabled`, `icon`, `alias`).
8. `button` — кнопка (`id`, `label`, `style`: `default` | `primary` | `danger`, `hint`, `disabled`, `icon`, `alias`, `long_click`).
9. `input` — поле ввода (`id`, `label`, `value`, `placeholder`, `multiline`, `password`, `max` до `4096`, `hint`, `disabled`, `mask` с `#`/`A`/`*`, `alias`).
10. `slider` — ползунок (`id`, `label`, `min`, `max` в пределах `±1_000_000_000`, `step`, `value`, не более `1000` шагов, `hint`, `disabled`, `alias`).
11. `chat` — выбор чата (`id`, `label`, `value`, `hint`, `disabled`, `icon`, `alias`).
12. `select` — выпадающий выбор (`id`, `label`, `value`, `options` от 1 до 16 `[{ "value", "label" }]`, `hint`, `disabled`, `icon`, `alias`).
13. `row` / `column` — контейнеры (`items`; для `row` максимум **4** элемента).
14. `page` — вложенная подстраница (`id`, `label`, `items`, `icon`, `hint`, `disabled`, `alias`, `long_click`).
15. `card` — карточка с опциональным заголовком (`title`, `items`).
16. `tabs` — вкладки (`id`, `value`, `tabs` от 1 до 8 объектов `[{ "id", "label", "items" }]`).
17. `image` — изображение (`data` в байтах до **256 KiB**, PNG до `2048×2048` / JPEG / безопасный SVG без скриптов и внешних ссылок / ограниченный Lottie; `width`, `height`, `alt`; для `svg` и `lottie` `width` и `height` обязательны).
18. `list` — интерактивный список (`items`: `1..64` объектов `[{ "id", "title", "subtitle", "icon", "long_click" }]`).
19. `table` — таблица (`columns`: `1..6`, `rows`: до `32`, ячейка до 120 символов).

**Структурные ограничения UI-дерева:**
- Максимальная глубина вложенности: **4**.
- Максимальное число узлов на странице: **256**.
- На одной странице не более **32** богатых иконок формата `peer:<id>` или `emoji:<id>`.

### Встроенные иконки (`BuiltinIcons`)

Можно передавать в поле `icon` меню или UI-элементов:
`add`, `archive`, `block`, `bot`, `cancel`, `chat`, `chats`, `clear`, `collapse`, `commands`, `copy`, `customize`, `delete`, `devices`, `download`, `edit`, `emoji`, `expand`, `export`, `file`, `folder`, `font`, `forward`, `gif`, `hide`, `hourglass`, `info`, `like`, `link`, `lock`, `mark_read`, `mute`, `network`, `night`, `notifications`, `palette`, `permissions`, `phone`, `photo`, `pin`, `premium`, `profile`, `qr`, `reactions`, `remove`, `reply`, `report`, `restore`, `schedule`, `search`, `select`, `send`, `settings`, `share`, `show`, `silent`, `sound_off`, `sound_on`, `spoiler`, `star`, `stats`, `stickers`, `storage`, `timer`, `translate`, `unmute`, `unpin`, `users`, `zoom_in`, `zoom_out` (а также свои ключи из `contributes.icons` или `peer:<id>`, `emoji:<id>`).

---

## Квоты, таймауты и ограничения безопасности

Брокер `fgpl` применяет жёсткие системные ограничения:

- **Среда выполнения**: `memoryMb` по умолчанию `64` МиБ (макс. `1024`), `eventTimeoutMs` по умолчанию `500` мс (макс. `60000`), `time.sleep` до `60000` мс.
- **Хранилище и SQL**: общая квота `storageMb` (по умолчанию `10` МиБ), длина ключа KV ≤ `128` Б, значение ≤ `1` MiB, максимум `4096` ключей; SQL-запрос ≤ `64` KiB, до `256` параметров, в `sql.batch` до `100` выражений, результат SELECT не более `5000` строк.
- **Сеть**: тело запроса и ответа `net.fetch` до `100` MiB, до `32` заголовков (значение ≤ `4096` Б), максимум `16` открытых сокетов каждого типа, таймаут сокета/блокировки до `30000` мс, датаграмма UDP ≤ `65507` Б. Доступ к локальным/приватным адресам заблокирован политикой сети, если не выдано `net.local` с нужными портами.
- **Сообщения и UI**: длина текста/подписи ≤ `4096` символов, toast до `200` символов (заголовок до `64`), активных окон `ui.window` до `3`, окно реакции на действие пользователя (`user action window`) — **10 секунд**, пакет `plugins.send` до `64` KiB (макс. глубина цепочки пересылки — `12`).
- **Передача файлов и медиа**: размер медиа/файла через API до `100` MiB, обработка изображений — вход до `128` MiB (сторона до `8192` px), выход до `32` MiB.
- **Содержимое пакета `.fgpl`**: размер `manifest.json` до `256` KiB, иконка до `256` KiB. Запрещены вложенные архивы (сигнатура `PK`), нативные бинарники и скрипты (`.so`, `.dll`, `.exe`, `.dylib`, `.dex`, `.jar`, `.class`, `.apk`, `.sh`, `.bat`, `.cmd`, `.ps1`, `.msi`, `.pyd`, `.pyc`, `.pyo`, и файлы с заголовками `ELF`, `MZ`, Mach-O, `DEX`, `#!` кроме `.py`).

---

## Упаковка, подпись и отладка (`fgpl_tool`)

Утилита `fgpl_tool` собирается из `Telegram/plugins_host` (цель CMake) и поддерживает полный цикл разработки и дистрибуции:

```text
fgpl_tool keygen <name>
fgpl_tool pack <directory> <output.fgpl> [--key <name>.key]
fgpl_tool verify <package.fgpl>
fgpl_tool run <directory|package.fgpl> [--script <file>] [--runtime <dir>] [--host <bin>] [--state <dir>] [--folder <dir>] [--app <ver>] [--account <name>] [--grant <perm>] [--deny <perm>] [--no-sandbox]
fgpl_tool hash <file>
fgpl_tool sign-runtime <index.json> <name>.key <output.json>
fgpl_tool pack-runtime <directory> <output.zip>
```

### Типичный рабочий процесс

1. **Генерация пары ключей Ed25519** (приватный `<name>.key` хранить в секрете):
   ```bash
   fgpl_tool keygen publisher
   ```
2. **Локальный запуск и отладка против встроенного тестового хоста**:
   ```bash
   fgpl_tool run ./my-plugin --runtime ./runtime --state ./dev-state
   ```
   Флаг `--script commands.txt` позволяет прогнать последовательность событий/команд из файла без интерактивного ввода.
3. **Сборка и подпись `.fgpl`-архива**:
   ```bash
   fgpl_tool pack ./my-plugin dist/my-plugin-1.0.0.fgpl --key publisher.key
   ```
   Без `--key` архив собирается без подписи (при установке в freshGram пользователь увидит предупреждение о непроверенном издателе). При обновлении ранее подписанного плагина смена ключа или снятие подписи вызывает явный запрос подтверждения у пользователя.
4. **Проверка готового пакета**:
   ```bash
   fgpl_tool verify dist/my-plugin-1.0.0.fgpl
   ```
   Выводит метаданные, статус подписи, отпечаток публичного ключа издателя, запрашиваемые разрешения и рассчитанные заметки о рисках (`RiskNotes`).
