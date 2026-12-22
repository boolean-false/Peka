# Peka без VoxelCore

## Работа из терминала

Из корня проекта с [настроенным d2cc](D2CC.md#сборка) и LuaJIT 2.1 можно загрузить PekOS в обычном терминале.

```sh
task standalone
```

Введите `ver` и `dir`, затем `shutdown`. Можно передать команды сразу при запуске.

```sh
task standalone -- "ver" "dir"
```

[Консольная версия](../platforms/standalone/peka.lua) проходит тот же BIOS, что и мод. При загрузке PekOS она удерживает Shift, чтобы пропустить `autoexec.bat` и остаться в консоли. Изменения на диске видны до выхода. Файл образа остаётся целым.

Своё ядро можно проверить отдельно. В [этом примере](KERNEL.md) дочерняя программа запрашивает доступ к последовательному порту и отправляет букву `K`.

```sh
task kernel:build
task standalone -- --disk build/kernel.img
task package -- --boot build/kernel.img --boot-label "Kernel SDK"
```

Последняя команда собирает [мод со своим ядром](KERNEL.md#мод-со-своим-диском). Для неё не нужны исходники PekOS.

При явном указании образа Shift по умолчанию отпущен. Для загрузки в обход автозапуска добавьте `--shift`.

## Свои порты без ПК

Если вам нужно выполнять программы в своей игре, начните с [D2 Runtime](../core/README.md). [Пример на LuaJIT](../examples/d2/quickstart.lua) показывает, как передать число в программу и получить его квадрат. Для запуска достаточно LuaJIT.

```sh
luajit examples/d2/quickstart.lua
```

В [следующем примере](../examples/d2/host.lua) порт 256 отдаёт показания датчика, а порт 257 принимает мощность. Программа вычитает показания из 100. Один и тот же файл запускается дважды с разными входными данными.

```sh
task d2:cc -- examples/d2/guest.c -o build/guest.d2
luajit examples/d2/host.lua build/guest.d2
```

```text
D2  23 -> 77
D2  91 -> 9
```

У [версии на Lua](../examples/d2/guest.lua) тот же интерфейс. В образ входят интерпретатор, скрипт и [функции доступа к портам](../examples/d2/bindings.c).

```sh
task d2:lua -- examples/d2/guest.lua --bindings examples/d2/bindings.c -o build/script.d2
luajit examples/d2/host.lua build/script.d2
```

Номера портов в этом примере выбраны произвольно. Вы сами определяете, какие вызовы обслуживать и сколько памяти и команд выделять каждому экземпляру. Подробности в [руководстве по D2 SDK](../core/compiler/README.md).

## Компьютер в другом движке

Для загрузки программы с диска понадобится [Peka Computer](../computer/README.md). Мод VoxelCore и консольный пример используют один [модуль платы M1](../computer/machine/platform.lua). В свой движок нужно подключить часы, накопители и ввод-вывод. Два примера подключения есть в [моде](../platforms/voxelcore/peka/modules/platform.lua) и [консоли](../platforms/standalone/peka.lua).

Для одной машины вызовите `platform.boot(parts, devices)`. Для нескольких используйте `platform.connect`. В цикле игры передавайте бюджет команд через `pc:run`. С диска можно загрузить [PekOS](../system/README.md) или [своё ядро](KERNEL.md).

## Сборка и проверка

| Команда | Результат |
| --- | --- |
| `task d2:package` | Два ZIP с Runtime и исходниками SDK. LLVM не требуется |
| `task d2:sdk` | Локальная установка d2cc и базового SDK в `build/d2-sdk/` |
| `task computer:package` | Компьютер, BIOS, пример ядра и консольный хост |
| `task pekos:package` | Установочный диск и HDD |
| `task platform:package` | Все четыре комплекта в `dist/` |
| `task test:platform` | Проверка распакованных комплектов в изолированных каталогах |
| `task test:platform -- --clean` | Собирает компилятор из распакованного SDK и мод с собственным ядром без исходников PekOS |

[Как устроена Peka](ARCHITECTURE.md)

[Подготовка выпуска](RELEASES.md)
