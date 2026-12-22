# USB

В корпусах D2 и T40 два разъёма. Номер 1 слева, 2 справа. Команда `dev` в PekOS показывает протокол и версию подключённого устройства. У [Shared USB](HARDWARE.md#shared-usb) отдельный файловый интерфейс.

## Программа для PekOS

С [Creative USB](ASSEMBLY.md#creative-usb) можно узнать координаты ПК и прочитать блок под корпусом. Установите [Dev](DEVELOPMENT.md#поставить-инструменты), сохраните код в `ground.lua` и выполните `lua ground.lua`.

```lua
local dev = assert(usb.open("peka:creative"))
local x, y, z = dev:query("origin")
if not x then return print("Ошибка USB", y) end
print(dev:query("block.get", x, y - 1, z))
```

`usb.open(protocol, port)` возвращает устройство с полями `protocol`, `version` и `port`. Если номер не задан, открывается первое совпадение. По номеру можно открыть устройство без проверки имени через `usb.open(nil, 2)`.

- `dev:call(op, data)` отправляет строку байтов и возвращает ответ. Нулевые байты допустимы
- `dev:query(name, ...)` вызывает операцию 1 с полями через табуляцию. Возвращает до 32 значений. Числа преобразуются в числа Lua. Для точной передачи текста используйте `call`
- `dev:poll()` снимает одно событие устройства
- `usb.change()` снимает одно событие шины и возвращает номер разъёма и `"add"`, `"shared"` или `"remove"`

При ошибке функции возвращают `nil` и отрицательный код. После замены устройства нужно заново вызвать `usb.open`. В начале работы проверьте состав устройств, события показывают только изменения.

Тот же запрос координат на C с [pek_usb.h](../system/sdk/include/pek_usb.h).

```c
#include <stdio.h>
#include <pek_usb.h>

int main(void) {
    d2_device d;
    if (pek_usb_find("peka:creative", 0, &d)) return 1;
    char data[64] = "origin";
    int n = pek_usb_call(&d, 1, data, 6, sizeof(data) - 1);
    if (n < 0) return 1;
    data[n] = 0;
    puts(data);
    return 0;
}
```

В `pek_usb_find` номер 0 означает любой разъём. Для чтения события передайте `D2_USB_EVENT` и нулевую длину входа. За сменой устройств следит `pek_usb_next(&event)`. Очереди общие для всего ПК. Прочитанное событие не достанется второму процессу.

## Пак VoxelCore

Скопируйте [usb_clock](../examples/usb_clock) в `content` и подключите его к миру вместе с Peka. Часы отвечают на `usb.open("usb_clock:time"):call(1, "")` и посылают `day` или `night` при смене дня и ночи.

Для своего устройства добавьте зависимость `!peka@>=1.0.0` в `package.json`, объявите предмет с `"stack-size": 1` и зарегистрируйте его в `scripts/world.lua`.

```lua
local usb = require("peka:usb_api")
assert(usb.VERSION == 1)
assert(usb.register{
    item = "my_pack:loop",
    protocol = "my_pack:echo",
    version = 1,
    open = function(ctx)
        local device = {}
        function device:request(op, data, capacity)
            if op ~= 1 then return nil, -38 end
            if #data > capacity then return nil, -90 end
            return data
        end
        return device
    end
})
```

`protocol` занимает до 31 байта. Используйте имя пака и имя протокола в нижнем регистре, цифры, дефис и подчёркивание. Версия от 1 до 65535. Необязательное поле `model` задаёт имя модели в `preload.json` для вставленного устройства. По умолчанию используется форма Shared USB.

Peka вызывает `open(ctx)` при каждом подключении. `ctx.port` задаёт разъём, `ctx.x`, `ctx.y`, `ctx.z` задают блок ПК. `ctx.emit(bytes)` возвращает `false`, если очередь полна, сообщение длиннее 4096 байт или сеанс закончился. Для отложенной работы проверяйте `ctx.connected()`. Освобождайте ресурсы в `device:close()`. При передаче управления от BIOS ядру и при пробуждении устройство открывается заново.

`request` выполняется в игровом потоке. Верните строку байтов, в том числе пустую, либо `nil` и целый код от -4095 до -1. Долгую операцию поставьте в очередь и верните её номер. Через `on_world_tick` выполняйте её по частям. [Рабочий пример](../platforms/voxelcore/peka/modules/creative.lua).

## Своё ядро

[Пример ядра](../examples/kernel/main.c) перечисляет устройства через порт 22 и читает имя протокола через порт 43. В `d2_device` тип `D2_DEV_USB` равен 14, `value` задаёт разъём, `caps` содержит версию или 0 для пустого разъёма. Имя протокола приходит в `d2_info.model`.

Порт 44 получает адрес [d2_usb_request](../computer/sdk/include/d2_usb.h). Восемь слов u32 little-endian идут в порядке `size=32, version=1, handle, generation, op, buffer, input, output`. Буфер один. `input` задаёт число байтов запроса, `output` задаёт вместимость ответа. Оба размера до 4096 байт. Ответ заменяет запрос. Результат вызова равен длине ответа или отрицательному коду.

`d2_usb_transfer` передаёт устройству операции 1-65535. Операция 0 с пустым запросом читает следующее событие. Устройство хранит до 16 непрочитанных событий. Если места в буфере не хватило, событие остаётся в очереди.

`d2_usb_next` передаёт нулевые `handle, generation, op, input` и читает 16 байт `port, kind, handle, generation`. При извлечении `kind=0`, у Shared USB тип 13. Шина хранит последние 16 изменений. После перерыва перечитайте таблицу устройств. Дескриптор действует до отключения, передачи управления ядру или пробуждения ПК.

| Код | Причина |
| ---: | --- |
| -4 | Подключение сменилось |
| -5 | Сбой обработчика |
| -11 | Нет события или до следующего тика занят лимит |
| -19 | Нет устройства |
| -22 | Ошибка в аргументах или границах буфера |
| -38 | Неизвестная операция |
| -90 | Не хватает места для ответа |

## Creative USB

Протокол `peka:creative` версии 1. Вставка флешки разрешает всем программам этого ПК обращаться к миру. Для работы нужны разрешённые читы и `creative=true` в конфигурации мода. Извлечение прекращает доступ и удаляет очередь. Поставленные блоки остаются в мире.

Операция 1 принимает имя метода и аргументы через табуляцию, без перевода строки. До 1024 байт на запрос, до 128 на аргумент. Например, `block.get\t12\t65\t18`. В ответе поля также разделены табуляцией, логические значения записаны как 1 и 0. Список для вашей версии VoxelCore можно получить из программы.

```lua
local d = assert(usb.open("peka:creative"))
for i = 1, assert(d:query("api.count")) do
    local name, min, max = d:query("api.method", i)
    print(name, min, max)
end
```

Координаты абсолютные, доступны только загруженные участки мира. `origin` возвращает x, y, z корпуса. В именах материалов указывайте пак, например `base:wood`. Имя воздуха возвращает `block.name(0)`.

| Метод | Результат |
| --- | --- |
| `block.get(x,y,z)` | Имя блока и состояние |
| `block.set(x,y,z,name[,rotation])` | 1 при изменении, иначе 0 |
| `block.fill(x,y,z,u,v,w,name[,rotation])` | Номер задания заполнения между двумя углами включительно |
| `block.replace(x,y,z,u,v,w,from,to[,rotation])` | Номер задания замены только блоков `from` |
| `job.status(id)` | `pending`, 0 или код ошибки, затем количество проверенных ячеек, всего ячеек и число изменений |
| `job.cancel(id)` | 1 при отмене. Задание получает статус -125 |
| `block.raycast(x,y,z,dx,dy,dz,distance)` | Координаты блока, нормаль и расстояние. Дальность до 128 |
| `world.raycast(x,y,z,dx,dy,dz,distance)` | `block` или `entity`, номер, точка попадания и нормаль |

Поворот для `pipe` от 0 до 5, для `pane` от 0 до 3, для `stairs` от 0 до 7. Значение 4 ставит бревно вертикально. Нельзя менять блоки Peka, составные блоки и блоки с инвентарём. При ошибке задание останавливается на первой неподходящей ячейке. Уже сделанные изменения сохраняются.

В очереди одного подключения до 16 заданий и 65 536 ячеек, в одном задании до 32 768. Устройство помнит результат последних 16 заданий. Событие завершения содержит `job`, номер, код результата, число проверенных и число изменённых ячеек. Поля разделены табуляцией. Пока очередь занята, `block.set` возвращает -16. [Постройка дома на Lua](../examples/dev/house.lua) показывает, как ждать результат.

`entities.spawn(name,x,y,z[,arg])` возвращает номер сущности. Для `base:drop` можно передать имя предмета, для `base:falling_block` имя блока. Пример запроса в Lua - `d:query("entities.spawn","base:drop",x,y+2,z,"base:stone.item")`. Оставьте для ответа хотя бы 20 байт. Менять положение и скорость через `entities.set_pos(id,x,y,z)` и `entities.set_vel(id,x,y,z)` или удалять через `entities.despawn(id)` можно только для объектов текущего подключения. `entities.get_all_in_radius(x,y,z,r)` и `entities.get_all_in_box(x,y,z,w,h,d)` возвращают общее число и до 31 номера. Радиус до 32, стороны до 64.

Время суток задаётся через `world.set_day_time(t)` в долях суток от 0 до 1. `world.set_day_time_speed(rate)` принимает значения от 0 до 1000. В игре доступны также чтение погоды, позиции игрока и предметов. `inventory.size()` возвращает размер и выбранный слот, `inventory.get(slot)` имя и количество. Слоты считаются с нуля.

В таблице ниже к имени метода добавляется префикс из первого столбца. Например, `d:query("block.get_size", "base:wood")` вернёт три числа.

| Префикс | Аргументы | Методы чтения |
| --- | --- | --- |
| `block.`, `item.` | Зависят от метода | `defs_count()`, `index(name)`, `name(id)`, `has_tag(name,tag)` |
| `block.` | Имя блока | `material`, `caption`, `get_size`, `is_extended`, `get_model`, `model_name`, `get_rotation_profile`, `get_picking_item` |
| `block.` | x, y, z | `get_states`, `get_variant`, `get_rotation`, `get_X`, `get_Y`, `get_Z`, `is_solid_at`, `is_replaceable_at`, `is_segment`, `seek_origin` |
| `item.` | Имя предмета | `caption`, `stack_size`, `placing_block`, `uses`, `model_name`, `icon`, `emission` |
| `entities.` | Без аргументов или имя типа | `defs_count()`, `def_index(name)` |
| `entities.` | Номер типа | `def_name`, `def_solid`, `def_hitbox` |
| `entities.` | Номер сущности | `exists`, `get_def`, `get_pos`, `get_vel` |
| `world.` | Нет | `get_total_time`, `get_day_time`, `get_day_time_speed`, `is_day`, `is_night`, `get_generator`, `get_seed` |
| `weather.` | Нет | `get_current`, `get_fall_intensity`, `is_transition` |
| `player.` | Нет | `get_pos`, `get_dir`, `get_rot`, `get_vel`, `get_spawnpoint`, `get_entity`, `get_selected_block`, `get_selected_entity`, `get_interaction_distance`, `is_flight`, `is_noclip`, `is_infinite_items`, `is_instant_destruction` |

За тик на весь мир отведено 256 запросов, 64 ячейки записи и создание двух сущностей. Одновременно отслеживается до 64 созданных сущностей. При -11 дождитесь следующего тика. Код -2 означает отсутствие результата, -7 слишком большую область, -13 запрет, -19 незагруженный участок, -28 заполненную очередь или лимит сущностей.
