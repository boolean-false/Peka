# SDK приложений PekOS

Счётчик можно написать [на C](../examples/desk/counter.c) или [на Lua](../examples/dev/counter.lua). В обоих случаях окно рисует один и тот же рабочий стол. Исходник Lua запускается на чистой PekOS. Для сборки внутри системы нужен [Dev](DEVELOPMENT.md).

## Файлы программы и игрока

Ищите ресурсы рядом с программой. Настройки храните отдельно, чтобы игрок мог перенести приложение на другой ПК или заменить его при обновлении.

```lua
local pek = require("pek")
local icon = assert(pek.resource("icon.bmp"))
local path = assert(pek.profile("mayak", "prefs.txt", true))
local data, serial = pek.read(path)
if not data and serial == -2 then
    assert(pek.save(path, "color=teal\n"))
elseif not data then
    print("Ошибка чтения", serial)
else
    print(data)
end
```

`pek.resource` отсчитывает путь от `arg[0]`. Для исходника это файл `.lua`, после сборки это `.d2`. Для `require("part")` рядом с программой ищутся `part.lua` и `part/init.lua`. Копируйте их вместе с приложением. Обычные относительные имена при открытии файла отсчитываются от рабочей папки.

В C подключите [pek_app.h](../system/sdk/include/pek_app.h) и [pek_file.h](../system/sdk/include/pek_file.h). Для пути нужен массив `char path[256]`. Строки в путях не содержат нулевых байтов. В данных допустимы любые байты.

| Lua | C | Что возвращается в Lua |
| --- | --- | --- |
| `pek.cwd()`, `pek.path(name)` | `d2_getcwd`, `pek_path` | Рабочая папка, полный путь с разделителем `/` |
| `pek.resource(name)` | `pek_resource` | Путь к ресурсу программы |
| `pek.profile(id,name,create)` | `pek_profile` | `C:/home/config/id/name`. Флаг `true` создаёт папки |
| `pek.mkdir(path)`, `pek.stat(path)` | `mkdir`, `stat` | При создании 0. При запросе тип `"file"` или `"dir"` и размер |
| `pek.next(path,cursor)` | `d2_next` | Следующий курсор, имя, тип и размер. Начните с 0, в конце нет значений |
| `pek.drive("S")` | `d2_disk_info` | Таблица с полями `generation`, `mounted`, `writable`, `shared`, `boot`, `sectors`, `free_bytes`, `free_entries`, `revision` |
| `pek.read(path)` | `pek_read(path,&serial,buf)` | Содержимое и номер подключения диска. В C результатом служит длина |
| `pek.save(path,bytes)` | `pek_save(path,bytes,n,NULL,0,0)` | 0 при создании или замене |

При ошибке функции модуля `pek` возвращают `nil` и отрицательный код. В C его возвращают сами функции SDK, а `stat` и `mkdir` устанавливают `errno`. Передача неверного типа или нулевого байта в имени вызывает ошибку Lua.

## Сохранение после правки

```lua
local original, serial = pek.read(path)
if not original then return nil, serial end
local changed = original:gsub("color=teal", "color=mint")
local ok, err = pek.save(path, changed, original, serial)
if not ok then
    print("Правки остались в памяти", err)
end
```

В C передайте `pek_save(path,changed,n,original,length,serial)`. Нужен исходный текст целиком. Если файл удалён, изменился или диск заменён, проверка вернёт `-116`. Занятый файл может вернуть `-16`. Предложите сохранить правки под другим именем. Следующую правку сравнивайте с последней сохранённой версией.

Предел документа равен `pek.LIMIT` или `D2_CALL_MAX`, 32 КиБ. В C выделите столько байт для `pek_read`, даже для короткого файла. Функция не дописывает нулевой байт. Для больших файлов читайте порциями через `io.open` или `fopen`. При работе с общим диском проверьте наличие носителя и обрабатывайте ошибку самой операции.

## Связь между программами

В C эти функции объявлены в [d2_os.h](../system/sdk/include/d2_os.h). Для двусторонней связи запустите помощника через `pek.link`. В родительской программе полученный номер процесса служит адресом. В помощнике адрес родителя равен 0.

| Lua | C | Результат в Lua |
| --- | --- | --- |
| `pek.exec(path,args,background)` | `d2_exec` | Код завершения программы или номер фонового процесса при `true` |
| `pek.link(path,args)` | `d2_start_linked` | Номер дочернего процесса с каналом связи |
| `pek.job(pid)` | `d2_job_info` | Поля `name`, `pid`, `instance`, `ram`, `steps`, `steps_hi`, `polls`, `background`, `waiting` |
| `pek.post(pid,bytes)` | `d2_post` | 0 при отправке. До чтения предыдущего сообщения канал занят |
| `pek.receive(pid)` | `d2_receive` | Строка байтов. Пока нет сообщения, нет и возвращаемых значений |
| `pek.clip_set(bytes)`, `pek.clip_get()` | `d2_clip_set`, `d2_clip_get` | Число записанных байтов, содержимое буфера |

Сообщение занимает от 1 байта до 32 КиБ. Буфер обмена доступен родителю и связанным окнам. Пустая строка очищает его. Пока вы ждёте ответ, обрабатывайте события окна или уступайте время через `d2.sleep(10)`.

## Другие службы

- [Окна, события и диалоги](DESK.md#протокол-окна), [вызовы Lua](../system/dev/README.md#гостевой-sdk-lua) и [пример с палитрой и буфером обмена](../system/os/apps/demo/src/palette.lua)
- [Сеть](NETWORK.md#программы-на-c-и-lua) и [USB](USB.md)
- [Разбор JSON в C](../system/sdk/include/pek_json.h) и [пример на Lua](../system/os/apps/demo/src/github.lua)
