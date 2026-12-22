# Выпуски

В [GitHub Releases](https://github.com/boolean-false/Peka/releases) выходят новые версии мода. PekOS и Dev обновляются через GitHub Pages. Установочная дискета в уже скачанном моде остаётся прежней.

Для ручной загрузки используйте [PekOS.zip](https://boolean-false.github.io/Peka/pekos/PekOS.zip) и [PekaDev.zip](https://boolean-false.github.io/Peka/dev/PekaDev.zip). Архив Dev содержит файл [dev.pek](https://boolean-false.github.io/Peka/dev/dev.pek) и исходники. Версию Dev задаёт один файл package.app. Файл `SHA256SUMS` в той же папке содержит контрольную сумму архива с номером версии.

| Продукт | Где указать версию | Как собрать |
| --- | --- | --- |
| Peka | [package.json](../platforms/voxelcore/peka/package.json) | `task release` |
| PekOS | [version.h](../system/os/version.h) | `task update:build -- pekos` |
| Peka Dev | [package.app](../system/dev/package.app) | `task update:build -- dev` |
| D2 | [core/VERSION](../core/VERSION) | `task d2:package` |
| Peka Computer | [computer/VERSION](../computer/VERSION) | `task computer:package` |
| Peka Media | [package.json](../platforms/voxelcore/peka_media/package.json) | [Локальная сборка](MEDIA.md#сборка) |

## Обновления через Pages

Увеличьте версию в указанном выше файле. Для новой программы в составе PekOS укажите её первую версию в [stock.ini](../system/os/stock.ini). Проверьте локальную сборку и отправьте изменения в main.

В [Actions](https://github.com/boolean-false/Peka/actions/workflows/updates.yml) владелец запускает Run workflow из main. Для системы выберите `pekos`, для инструментов `dev`, для одновременного выпуска `both`. Режим `app` берёт подготовленный пакет из ветки pages-packages. Укажите его канал во втором поле.

Перед подтверждением проверьте коммит, список версий и содержимое артефакта packages. Отдельное задание подписывает только манифесты. После проверки подписей workflow сохраняет [версии](../distribution/versions.json) в main и обновляет Pages. Выполните `git pull --ff-only` и [проверьте установку](TESTS.md#сеть).

Режим `check` проверяет подпись текущего каталога и сборку сайта без публикации. Если версии уже сохранены в Git, а развёртывание сайта оборвалось, выберите `publish`. Для локальной проверки опубликованных версий используйте `task update:site -- --output build/pages` с пустой папкой.

## Источники приложений

Автор [публикует программы](APPS.md) под своим ключом. Для подключения через общий каталог проверьте адрес и открытый ключ в [sources.json](../distribution/sources.json). После принятия изменений запустите workflow в режиме `sources`. Версии PekOS и Dev при этом сохраняются.

## Мод

Для сборки нужны [Task](https://taskfile.dev/), Python 3.10 или новее, CMake 3.20 или новее, компилятор C++17, [LLVM и Clang](D2CC.md#сборка). Для Dev и консольного запуска PekOS понадобится LuaJIT 2.1 с FFI.

`task release:list` показывает тег и имя архива для версии из `package.json`. У кандидата номер пака остаётся числовым. Добавьте к тегу суффикс `-rc.1`, для следующего кандидата `-rc.2` и так далее. Например, для пака 1.0.0 первый кандидат получит тег `peka-v1.0.0-rc.1` и архив `Peka-1.0.0-rc.1.zip`. Финальный тег будет `peka-v1.0.0`.

Проверьте выбранное имя командой `task release:list -- <тег>`. Создайте аннотированный тег на чистом коммите с указанной версией. Выполните `task release -- <тег>`, затем `task release:check -- <тег>`. Готовый комплект лежит в `dist/releases/<тег>/`.

После отправки тега [задание выпуска](../.github/workflows/release.yml) подготовит черновик с ZIP, манифестом и контрольными суммами. Описание берётся из аннотации тега. Для кандидата в манифесте выставлено `prerelease: true`, а у черновика будет отметка предварительного выпуска.
