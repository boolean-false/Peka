![Peka. Компьютеры для VoxelCore](docs/peka.jpg)

<p align="center">
  <strong><a href="https://github.com/boolean-false/Peka/releases/latest">Скачать Peka</a></strong> ·
  <a href="docs/ASSEMBLY.md">Сборка ПК</a> ·
  <a href="#установка-из-каталога">Каталог</a> ·
  <a href="docs/DEVELOPMENT.md">Lua&nbsp;и&nbsp;C</a>
</p>

**Peka** добавляет в VoxelCore компьютеры, которые можно собрать по частям. Установите [PekOS](docs/OS.md) с дискеты, запустите Doom или напишите на Lua программу, которая [построит вам дом](docs/ASSEMBLY.md#creative-usb).

![Белый D2 и монитор DM 140 в VoxelCore. За окном тот же маяк, что и на обоях PekOS](docs/coast.png)

## Первый запуск

Нужна сборка VoxelCore с LuaJIT и Bytearray. Для установки PekOS интернет не нужен.

1. На [странице выпуска](https://github.com/boolean-false/Peka/releases/latest) скачайте архив `Peka-*.zip` и распакуйте его в `content`. Проверьте путь `content/peka/package.json` и подключите пак `peka` к миру.
2. Поставьте рядом готовый D2 и монитор DM 140. Клавиатуру разместите перед монитором. Пустой рукой нажмите ПКМ на кнопку питания под дисководом, затем на экран.
3. Дискета PekOS уже в дисководе. Нажмите <kbd>Enter</kbd>, затем <kbd>Y</kbd> (Н на русской раскладке). Когда установка завершится, нажмите **PC** под экраном, выньте дискету и перезагрузите компьютер.

<kbd>Shift</kbd> + <kbd>Esc</kbd> возвращает [управление игроку](docs/ASSEMBLY.md#клавиатура-мышь-и-колонки). Правый <kbd>Ctrl</kbd> (на Mac правый <kbd>Option</kbd>) освобождает мышь.

<details>
<summary>Если в мире уже есть ПК со старой версией Peka</summary>

Перед заменой мода сохраните документы, выключите игровые ПК и сделайте копию мира. Замена пака не обновляет PekOS на диске. [Как обновить систему](docs/OS.md#обновление-установленного-пк)

</details>

## Установка из каталога

Для установки игр и программ из каталога PekOS достаточно основного мода.

1. Поставьте [роутер](docs/NETWORK.md#выход-через-voxelcore) и нажмите по нему ПКМ. Включите **Интернет** и нажмите **Применить**.
2. В PekOS нажмите на значок сети рядом с часами и подключитесь к Wi-Fi роутера.
3. Откройте **Программы → Каталог** и нажмите **Обновить**. Разрешите доступ к `boolean-false.github.io`.
4. Выберите **Doom** или [Peka Dev](docs/DEVELOPMENT.md#поставить-инструменты), нажмите **Установить** и подтвердите выбор.

Чтобы запустить Doom или редактор **Код** из Peka Dev, откройте [Программы → Мои](docs/APPS.md).

## Сборка

Установите [инструменты сборки](docs/RELEASES.md#мод) и выполните обе команды в корне проекта.

```sh
task setup
task package
```

Архив появится в `dist/`. Для сборки `dev.pek` и архива с исходниками установите LuaJIT с FFI и выполните `task dev:package`.

Чтобы запустить PekOS без VoxelCore, выполните `task standalone`. [Виртуальную машину D2](docs/PLATFORM.md) можно встроить в свою игру, а для самого компьютера написать [свою ОС](docs/KERNEL.md).

## Лицензии

Код и документация Peka распространяются по [MIT](LICENSE), оригинальная [графика и звук](ASSETS.md) по CC BY 4.0. Для адаптеров Doom и Quake в `ports/` и правок их исходников в `tools/doom_build.py` и `tools/quake.py` действует [GPL-2.0-only](ports/COPYING). Игры и игровые данные в репозиторий не входят.

Отдельные условия для [Lua](core/lua/COPYRIGHT), [xcc](system/dev/cc/xcc/LICENSE), [GNU Unifont](computer/licenses/OFL-Unifont.txt), [таблиц Unicode](computer/licenses/Unicode.txt), [записей механики](platforms/voxelcore/peka/licenses/MECHANICS.md).
