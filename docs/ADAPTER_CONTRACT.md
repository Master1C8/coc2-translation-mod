# Контракт игрового адаптера

Универсальное ядро VN Revival не должно знать название игры, её DOM-классы, Steam AppID, имя процесса или каталог установки. Эти данные принадлежат адаптеру игры.

## Состав адаптера

Каждая игра получает каталог `src/games/<game-id>/`:

```text
src/games/example/
├── game.json       метаданные сборки и запуска
├── adapter.js      правила работы с DOM игры
└── tests/
    └── adapter.test.js  обязательные игровые проверки
```

`game.json` — единственный источник идентичности игры и используется runtime, а также сборщиками Windows и macOS. Обязательные поля схемы 1:

| Поле | Назначение |
|---|---|
| `id` | стабильный идентификатор игры и пространство кэша |
| `title`, `shortTitle` | полное и короткое названия |
| `siteSlug` | канонический slug карточки игры на VN Revival для загрузки prompt и глоссария |
| `translatorName` | имя приложения; панель не повторяет название игры |
| `sourceLanguage` | исходный язык текста; в текущем контракте только `en` |
| `supportedVersions` | проверенные версии игры |
| `launchStrategy` | способ запуска и внедрения; сейчас реализован `electron-cdp` |
| `debugTargetTitleContains`, `debugTargetUrlContains` | строгий выбор страницы Electron |
| `storageNamespace` | ключи настроек и метаданных |
| `cacheDatabase` | отдельная IndexedDB игры |
| `steamAppId` | Steam AppID |
| `windowsExecutable` | имя основного Windows-процесса и автоматического поиска; у пользователя остаётся выбор другого `.exe` |
| `crossOverBottle`, `crossOverGamePath` | запуск macOS через CrossOver |
| `windowsDistributionName` | имя отдельного Windows ZIP/payload |
| `dataDirectory` | служебный каталог локального credential helper |
| `bundleIdentifier` | идентификатор macOS-приложения |
| `iconPng`, `iconIcns` | безопасные относительные пути к ресурсам продукта |
| `archivePrefix` | префикс имён релизных архивов |

Необязательный объект `legacyCompatibility` принадлежит только конкретной игре. Он объявляет старые форматы кэша и JavaScript-глобальные имена, которые надо сохранить для пользователей предыдущих версий. Новая игра не должна добавлять этот объект без реально существующего старого релиза.

Необязательный объект `theme` задаёт палитру панели этой игры. Поддерживаются
`background`, `surface`, `field`, `text`, `muted`, `border`, `accent`, `onAccent`,
`danger`, `warning`. Каждый цвет — `#RRGGBB`; CSS, URL и неизвестные поля
отклоняются валидатором. Пропущенные цвета используют нейтральную общую палитру.
`onAccent` — текст и положение переключателя на акцентном фоне. Выбирайте
контрастные пары `text`/`background`, `muted`/`background`, `onAccent`/`accent`.
Палитра проходит в неизменяемый game config и применяется только к Shadow DOM
панели через CSS-переменные. Игровой DOM не перекрашивается. Для новой игры
задавайте цвета в её манифесте, не копируйте общий CSS или runtime.

Сборка преобразует манифест в неизменяемый `window.VNRevivalGameConfig`. Поэтому идентификатор, название, язык, версии и namespace больше не дублируются в JavaScript.

`adapter.js` публикует `window.VNRevivalGameAdapter` с `contractVersion: 2`. В нём остаются только:

- селекторы приватных областей;
- селекторы категорий `story`, `control`, `tooltip`;
- список контейнеров контекстного перевода;
- `getGameVersion(window)`;
- `hasSourceText(text, core)`.

Адаптер может дополнительно реализовать `isPrivateElement(element)`, `classifyNode(node)` и `findContextContainer(node)`. Эти функции имеют приоритет над декларативными селекторами и нужны только для игр со сложной разметкой.

The optional `correctTranslation(source, translation, language, provider)` hook
can correct a known game-specific rendering on a text node. It runs after
context fragments are resolved, for both cached and fresh results. The hook
must preserve unrelated text and leave the source, cache, and DOM structure intact.

## Инварианты ядра

- Интерфейс по умолчанию английский; встроенные пресеты локализуют панель по выбору пользователя.
- Провайдеры, очередь, Unicode, RTL, шрифты, кэш, логи и диагностика не дублируются в адаптерах.
- Ключ кэша версии 3 содержит `game-id`; переводы разных игр не смешиваются.
- Старые ключи и форматы мигрируют только у игры, которая объявила собственный `legacyCompatibility`.
- Сборка обязана завершаться ошибкой, если `id` манифеста не совпадает с выбранным каталогом игры или обязательные DOM-правила не соответствуют контракту 2.
- Названия безопасно экранируются для XML, C и Windows Resources; абсолютные пути и `..` в каталогах запрещены.
- `windowsExecutable` должен быть именем файла `.exe`, но при неудачном поиске лаунчер показывает системный выбор файла и сохраняет пользовательский путь.

## Добавление новой игры

1. Создать каталог адаптера и заполнить `game.json`; исходный язык указать `en`, стратегию — `electron-cdp`.
2. Описать приватные элементы, категории текста и контекстные контейнеры в `adapter.js`.
3. Добавить обязательные игровые тесты в `src/games/<game-id>/tests/` и DOM-fixture при необходимости.
4. Создать публичные сценарии `scripts/test-<game-id>.sh` и `scripts/build-<game-id>.sh`, которые фиксируют `VNREVIVAL_GAME`.
5. Запустить `scripts/test-<game-id>.sh`.
6. Собрать отдельные приложения командой `scripts/build-<game-id>.sh`.

Отдельные приложения используют одно ядро, но хранят настройки, кэш, модели и диагностику раздельно.

Новая технология внедрения добавляется как новая `launchStrategy`; неизвестная стратегия отклоняется сборкой, а не молча запускается через Electron.
