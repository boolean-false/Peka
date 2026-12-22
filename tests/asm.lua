-- Ассемблер для стендов. Регистр с первой буквой D хранит f64, остальные i32.
return function(source, params, result)
    local names,types,labels,code = {},{},{},{}
    local function reg(token)
        assert(token:match("^[%a_][%w_]*$"),"Неверное имя "..token)
        if not names[token] then
            types[#types+1] = token:sub(1,1)=="D" and "d" or "i"
            names[token] = #types
        end
        return names[token]
    end
    for _,name in ipairs(params) do reg(name) end
    for line in source:gmatch("[^\n]+") do
        local tokens = {}
        for word in line:gsub(";.*",""):gmatch("%S+") do tokens[#tokens+1] = word end
        local op = tokens[1]
        if op and op:sub(-1)==":" then
            local name = op:sub(1,-2)
            assert(#tokens==1 and not labels[name], "Повтор метки "..name)
            labels[name] = #code+1
        elseif op then
            for i=2,#tokens do
                local word = tokens[i]
                if word:sub(1,1)~="@" then tokens[i] = tonumber(word) or reg(word) end
            end
            code[#code+1] = tokens
        end
    end
    for _,ins in ipairs(code) do
        for i=2,#ins do
            if type(ins[i])=="string" then
                ins[i] = assert(labels[ins[i]:sub(2)], "Неизвестная метка "..ins[i])
            end
        end
    end
    return {types=table.concat(types),params=#params,result=result or "i",code=code}
end
