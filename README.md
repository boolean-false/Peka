# <img src="platforms/voxelcore/peka/icon.png" width="48" alt=""> Peka

Компьютеры для VoxelCore. Поставьте готовый ПК или [соберите свой](docs/ASSEMBLY.md). На нём можно рисовать, писать программы, играть и передавать файлы по сети. Если отойти от экрана, компьютер продолжит работать.

[Скачать Peka 1.0.0](https://github.com/boolean-false/Peka/releases/download/peka-v1.0.0/Peka-1.0.0.zip) · [О выпуске](https://github.com/boolean-false/Peka/releases/tag/peka-v1.0.0) · [Управление](docs/ASSEMBLY.md#клавиатура-мышь-и-колонки) · [PekOS](docs/OS.md) · [Программирование](docs/DEVELOPMENT.md)

![Два компьютера в VoxelCore. Белый D2 и чёрный T40 соединены через роутер](docs/net-line.png)

## Первый запуск

Проверено на VoxelCore 0.33.1 с LuaJIT и Bytearray. Для установки достаточно одного архива мода. Интернет и дополнительные паки не нужны.

1. Распакуйте ZIP в `content`. Проверьте путь `content/peka/package.json` и подключите пак `peka` к миру.
2. Поставьте готовый D2. Возьмите в руку переносной монитор PT 80 и нажмите ПКМ по корпусу. Если экран погашен, нажмите кнопку питания. Дискета PekOS 1.5.0 уже в дисководе.
3. На пустом диске нажмите Enter, затем Y (Н на русской раскладке). Дождитесь окончания установки, нажмите **PC** под экраном, выньте дискету и перезагрузите компьютер.

**Shift + Esc** возвращает управление игроку. Чтобы освободить мышь, нажмите правый Ctrl, на Mac правый Option.

Если у вас уже есть мир с Peka, перед заменой мода сохраните документы и выключите игровые ПК. В версии 1.0 изменился формат снимков памяти. Старый сеанс не откроется, файлы на HDD сохранятся. Для перехода с PekOS 1.4 на 1.5 выберите [обновление с новой дискеты](docs/OS.md#с-дискеты).

## Что попробовать

- Откройте "Демо", выберите палитру и нажмите **Своя копия**. Измените цвет в [программе на Lua](docs/DEVELOPMENT.md#запустить-lua-без-dev) и запустите её из "Файлов".
- Поставьте второй компьютер и [передайте ему файл](docs/NETWORK.md#передача-файла). Для прямого соединения хватит одного блока Ethernet между корпусами.
- Подключитесь к [роутеру с доступом в интернет](docs/NETWORK.md#выход-через-voxelcore). В **Программах** откройте **Каталог**, нажмите **Обновить** и выберите [Doom Shareware](docs/DOOM.md) или [Peka Dev](docs/DEVELOPMENT.md#поставить-инструменты).

## Дополнения

**Peka Dev** добавляет редактор "Код", компилятор C, библиотеки и примеры. В терминале PekOS выполните `install dev`. Без сети перенесите [dev.pek](https://boolean-false.github.io/Peka/dev/dev.pek) через Shared USB. С [исходниками](https://boolean-false.github.io/Peka/dev/PekaDev.zip) можно [пересобрать PekOS прямо в игре](docs/DEVELOPMENT.md#собрать-свою-pekos).

**[Peka Media](docs/MEDIA.md)** добавляет физические дискеты DEV и SRC. Диски Doom и Quake можно добавить при сборке из своих копий игр.

## Сборка

Нужны [Task](https://taskfile.dev/), Python 3.10+, CMake 3.20+, компилятор C++17, [LLVM и Clang 21](docs/D2CC.md#сборка).

```sh
task setup
task package
```

Архив появится в `dist/`. Для сборки `dev.pek` и архива с исходниками установите LuaJIT 2.1 с FFI и выполните `task dev:package`.

Чтобы запустить PekOS без VoxelCore, выполните `task standalone`. [Виртуальную машину D2](docs/PLATFORM.md) можно встроить в свою игру, а для самого компьютера написать [свою ОС](docs/KERNEL.md).

## Лицензии

Код и документация Peka распространяются по [MIT](LICENSE), оригинальная [графика и звук](ASSETS.md) по CC BY 4.0. Для адаптеров Doom и Quake в `ports/` и правок их исходников в `tools/doom_build.py` и `tools/quake.py` действует [GPL-2.0-only](ports/COPYING). Игры и игровые данные в репозиторий не входят.

Отдельные условия для [Lua](core/lua/COPYRIGHT), [xcc](system/dev/cc/xcc/LICENSE), [GNU Unifont](computer/licenses/OFL-Unifont.txt), [таблиц Unicode](computer/licenses/Unicode.txt), [записей механики](platforms/voxelcore/peka/licenses/MECHANICS.md).
