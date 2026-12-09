# CoC2 Translator

[Published Windows and macOS packages with build evidence](https://github.com/Master1C8/coc2-translation-mod/releases/tag/release-0.11.3-4d91998d8172).
See [release verification](docs/release-verification.md) for hashes and the exact build commit.

Независимый runtime-переводчик для Steam-версии **Corruption of Champions
II** на Windows и macOS. Он переводит видимый и динамически появляющийся текст
запущенной Electron-игры и не извлекает, не изменяет и не распространяет её
ресурсы.

Поддерживаются Google Translate и OpenAI-compatible API через OpenCode
Go, OpenCode Zen, OpenRouter, DeepSeek, LM Studio или пользовательский
HTTPS/loopback endpoint. Для OpenCode Go переводчик автоматически выбирает
Chat Completions, Responses или Messages по модели. API-ключи хранятся в macOS
Keychain или Windows Credential Manager, отдельно для каждого Base URL.

[Скачать переводчик CoC2 и открыть инструкцию по установке](https://vnrevival.fun/ru/games/corruption-of-champions-ii). На macOS для запуска игры нужен CrossOver.

## Документация

- [Руководство пользователя](docs/USER_GUIDE.md) — запуск, управление,
  провайдеры, кэш и решение проблем на английском и русском.
- [Архитектура](docs/ARCHITECTURE.md) — runtime, безопасность, кэш и launcher
  invariants.
- [Разработка](docs/DEVELOPMENT.md) — карта файлов и focused test commands.
- [Контракт адаптера](docs/ADAPTER_CONTRACT.md) — добавление и проверка игровых
  manifest/DOM rules.
- [Последняя QA-проверка](docs/QA_REPORT.md) — release verification record.

## Быстрая проверка

```bash
./scripts/test-coc2.sh --quiet
```

Для диагностики используйте verbose-вариант без `--quiet`. Сборка текущей игры:

```bash
./scripts/build-coc2.sh
```

Сборка создаёт macOS и Windows архивы в `launcher/READY_TO_SHARE/`. Она не
публикует релиз и не выполняет deployment.

Чтобы из терминала найти самую новую установленную версию CoC2 во всех
бутылках CrossOver и запустить её вместе с переводчиком:

```bash
./scripts/launch-latest-coc2-crossover.sh
```

Команда с `--print` только покажет выбранную бутылку, версию и путь, не запуская
игру.

## Платформы

- Windows launcher — единое Win32 x86-64 GUI-приложение без консоли и прав
  администратора: нативно для Windows 10/11 x64 и через встроенную x64-эмуляцию
  для Windows 11 on Arm. Пакет содержит официальный embeddable Python той же архитектуры.
- macOS 12+ — universal app (`arm64` + `x86_64`), запускающий Windows-версию
  игры только через CrossOver. CrossOver обязателен; Parallels не используется.
- Electron CDP и credential helper слушают только loopback Windows или macOS.

Проект VN Revival: [vnrevival.fun](https://vnrevival.fun/).

## Лицензия

Copyright © 2026 CoC2 Translator contributors.

Код переводчика распространяется по [WTFPL v2](LICENSE) и предоставляется
«как есть», без гарантий в пределах, допускаемых применимым законом.
