-- Пишем в свободное место,
-- перечитываем и только затем меняем выбор наличием маленькой метки.
local M = {}

function M.active(path)
    if file.isfile(path .. ".b") then return path .. ".data" end
    return path
end

function M.remove(path)
    for _, p in ipairs({ path, path .. ".data", path .. ".b" }) do
        if file.isfile(p) then file.remove(p) end
    end
end

local function store(path, bytes)
    assert(file.write_bytes(path, Bytearray(bytes)) and file.length(path) == #bytes
        and Bytearray_as_string(file.read_bytes(path)) == bytes, "Ошибка проверки записи")
end

function M.write(path, bytes)
    local flag = path .. ".b"
    local old = M.active(path)
    local dest = old == path and path .. ".data" or path
    local ok, err = pcall(store, dest, bytes)
    if not ok then
        pcall(file.remove, dest)
        error(err, 0)
    end
    -- Содержимое метки не используется. При отказе проверяем сам результат
    -- переключения, чтобы случайно не удалить уже опубликованные данные.
    if dest == path then
        pcall(file.remove, flag)
    else
        pcall(file.write, flag, "1")
    end
    if M.active(path) ~= dest then
        pcall(file.remove, dest)
        error("Ошибка публикации файла", 0)
    end
    if file.isfile(old) then pcall(file.remove, old) end
    return not file.isfile(old)
end

return M
