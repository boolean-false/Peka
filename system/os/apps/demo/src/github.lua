-- @window
-- Запросы только к api.github.com. Исходники открываются как текст.
local ui = require("desk")
local pek = require("pek")
local net = require("net")
local json = require("json")
local fmt = string.format
local LIMIT, PAGE = 256*1024, 8
local PROJECT, REFRESH, LEFT, RIGHT, BACK, TAB, ITEM = 1,2,3,4,5,20,40
local tabs = {"Обзор","История","Файлы","Релиз"}
local repo, status = "MihailRis/voxelcore", "Данные по запросу  •  api.github.com"
local view, dirty, top, offset, lines = "home", true, 0, 0, 0
local info, log, release, entries, changes = {}, {}, {}, {}, {}
local directory, target, file, source = "", "", "", ""
local page, wanted, chosen, which, previous = 1, 1, 1, 1
local job, loaded

local function text(s) return type(s)=="string" and s or "" end
local function obj(v) return type(v)=="table" and v or {} end
local function count(n) return type(n)=="number" and n>=0 and math.floor(n) or 0 end
local function date(s)
    return (text(s):sub(1,16):gsub("T"," "))
end

local function tell(s)
    status,dirty = s,true
end

local function select_view(name)
    view,dirty,top,offset,lines = name,true,0,0,0
    if name~="diff" then changes={} end
    if name~="source" then source="" end
end

local function close()
    if job then net.close(job.fd) end
    job,dirty = nil,true
end

local errors = {
    [-13]="Доступ к api.github.com запрещён",
    [-101]="Проверьте Wi-Fi и интернет на роутере",
    [-100]="Проверьте Wi-Fi и интернет на роутере",
    [-110]="Истекло время ожидания",
    [-90]="Слишком большой ответ для просмотра",
    [-71]="Не удалось разобрать ответ GitHub",
    [-38]="Сеть VoxelCore недоступна",
    [404]="Адрес не найден или проект закрыт"
}
local function fail(code)
    close()
    if code==403 or code==429 then tell("GitHub ограничил доступ (HTTP "..code..")")
    elseif errors[code] then tell(errors[code])
    elseif code>=100 then tell("Ответ GitHub   HTTP "..code)
    else tell("Ошибка сети ("..code..")") end
end

local steps = {
    meta="Открываю репозиторий", log="Читаю историю", tag="Проверяю релиз",
    dir="Открываю каталог", change="Загружаю изменения", raw="Открываю файл"
}
local function request(kind)
    local url = "https://api.github.com/repos/"..repo
    local media = kind=="raw" and "raw+" or ""
    if kind=="meta" then
        info,log,release,entries = {},{},{},{}
        directory,page,wanted,loaded = "",1,1,false
        select_view("home")
    elseif kind=="log" then url=url.."/commits?per_page=8&page="..wanted
    elseif kind=="tag" then url=url.."/releases/latest"
    elseif kind=="change" then url=url.."/commits/"..log[chosen].sha
    else
        url=url.."/contents"
        if target~="" then
            url=url.."/"..target:gsub("[^%w_./-]",function(c) return fmt("%%%02X",c:byte()) end)
        end
    end
    local headers="User-Agent: PekOS-Demo\nAccept: application/vnd.github."..media.."json"
    local fd,err=net.http("GET",url,"",headers,18000)
    if not fd then return fail(err) end
    job={fd=fd,kind=kind,start=d2.millis(),chunks={},size=0,asking=false}
    tell(steps[kind])
end

local function notes(s)
    s=s:sub(1,16384):gsub("\r",""):gsub("%[([^%[%]\n]*)%]%b()","%1")
    s=s:gsub(" in https://%S+",""):gsub("https://%S+",""):gsub("\096","")
    local out={}
    for line in (s.."\n"):gmatch("(.-)\n") do
        line=line:gsub("^#+ ",""):gsub("^[*-] ","• ")
        while #line>52 do
            local piece=ui.clip(line,52)
            if piece==line then break end
            local cut=piece:match("^.*() ")
            if not cut then break end
            out[#out+1]=line:sub(1,cut-1)
            line=line:sub(cut+1)
        end
        out[#out+1]=line
    end
    return table.concat(out,"\n")
end

local function decode(kind,body)
    if kind=="raw" then
        if not ui.istext(body) then return tell("Нужен текстовый файл") end
        select_view("source")
        source=body
        return
    end
    local root=json.decode(body)
    if type(root)~="table" then return fail(-71) end
    if kind=="meta" then
        if text(root.default_branch)=="" then return fail(-71) end
        info={branch=root.default_branch,language=text(root.language),stars=count(root.stargazers_count),
              forks=count(root.forks_count),license=text(obj(root.license).spdx_id),description=text(root.description)}
        select_view("overview")
        request("log")
    elseif kind=="log" then
        if not json.isarray(root) then return fail(-71) end
        if #root==0 then return tell("Начало истории") end
        local list={}
        for i=1,math.min(PAGE,#root) do
            local row=obj(root[i])
            local sha,commit=text(row.sha),row.commit
            if #sha>=48 or not sha:match("^%x+$") or type(commit)~="table" then return fail(-71) end
            list[i]={sha=sha,name=text(obj(commit.author).name),title=text(commit.message),
                     date=date(obj(commit.committer).date)}
        end
        log,page=list,wanted
        if view=="overview" and not release.tag then request("tag") end
    elseif kind=="tag" then
        if text(root.tag_name)=="" then return fail(-71) end
        local assets,downloads=obj(root.assets),0
        for _,asset in ipairs(assets) do downloads=downloads+count(obj(asset).download_count) end
        release={tag=root.tag_name,date=date(root.published_at),notes=notes(text(root.body)),
                 assets=#assets,downloads=downloads}
    elseif kind=="dir" then
        if not json.isarray(root) then return fail(-71) end
        local list,hidden={},0
        for _,key in ipairs({"dir","file"}) do
            for _,e in ipairs(root) do
                if obj(e).type==key then
                    local name=text(e.name)
                    if #list>=192 or name=="" or name=="." or name==".." or name:find("/") or #name>=176 then
                        hidden=hidden+1
                    else
                        list[#list+1]={name=name,size=count(e.size),dir=key=="dir"}
                    end
                end
            end
        end
        entries,directory,loaded=list,target,true
        select_view("files")
        if hidden>0 then tell("Пропущено объектов   "..hidden) end
    elseif kind=="change" then
        if not json.isarray(root.files) then return fail(-71) end
        changes,which=root.files,1
        select_view("diff")
    end
end

local function poll()
    if (d2.millis()-job.start)%2147483648>120000 then return fail(-110) end
    local flags,err=net.wait(job.fd,net.READY+net.ASK,0)
    if not flags then return fail(err) end
    local asking=flags%16>=net.ASK
    if asking~=job.asking then
        job.asking=asking
        tell(asking and "Нужно разрешение для api.github.com" or "Жду ответ GitHub")
    end
    if flags%8<net.READY then return end
    local code,reason=net.status(job.fd)
    if code==404 and job.kind=="tag" then close() return tell("У проекта пока нет релизов") end
    if code~=200 then return fail(code or reason) end
    local data,rc=net.read(job.fd,math.min(16384,LIMIT+1-job.size))
    if rc==net.AGAIN then return end
    if not data then return fail(rc) end
    job.size=job.size+#data
    if job.size>LIMIT then return fail(-90) end
    if #data>0 then job.chunks[#job.chunks+1]=data return end
    local kind,body=job.kind,table.concat(job.chunks)
    close()
    tell("api.github.com")
    collectgarbage()
    decode(kind,body)
end

local function landscape()
    local path=pek.resource("island.idx")
    local pixels=path and pek.read(path)
    if pixels and #pixels==88*46 then return pixels end
end

local function label(x,y,w,s,color,mode,id,skip)
    ui.add(mode or ui.LABEL,id or 0,x,y,w,16,ui.clip(s,math.floor(w/8),skip or 0),color or ui.INK)
end
local function rule(y) ui.rect(11,y,560,1,ui.FAINT) end
local function row(i,y,detail)
    local r=log[i+1]
    local x=detail and 13 or 31
    if detail then
        ui.add(ui.RECT,ITEM+i,9,y-4,564,23,"",i%2==1 and ui.FACE or ui.PAPER)
    else
        if i>0 then ui.rect(17,y-17,1,25,ui.EDGE) end
        ui.rect(14,y+5,7,7,i==0 and ui.RED or ui.NAVY)
    end
    label(x,y,68,r.sha:sub(1,8),ui.NAVY,ui.MONO,ITEM+i)
    label(x+81,y,detail and 323 or 339,r.title,ui.INK,ui.LABEL,ITEM+i)
    label(detail and 436 or 430,y,140,r.date,ui.SLATE)
end

local function overview()
    ui.add(ui.BACKDROP,0,9,71,564,92,"",ui.FACE)
    if view=="home" then
        label(22,82,351,repo,ui.INK,ui.CAPTION,PROJECT)
        label(22,108,352,"История изменений, исходники и релизы",ui.SLATE)
        ui.button(REFRESH,22,132,120,"Открыть")
        ui.button(PROJECT,151,132,129,"Другой проект")
        label(20,190,500,"Публичный доступ",ui.INK,ui.CAPTION)
        label(20,215,536,"Для просмотра нужен интернет на роутере.",ui.SLATE)
        label(20,235,536,"При первом запросе подтвердите адрес api.github.com.",ui.SLATE)
        return
    end
    label(22,80,360,info.description~="" and info.description or repo,ui.INK,ui.CAPTION)
    label(22,106,354,"★ "..info.stars.."      Форки  "..info.forks.."      "..info.language,ui.NAVY)
    ui.add(ui.RECT,TAB+3,21,130,114,23,"",ui.TEAL)
    label(30,133,103,release.tag or "Релиз",ui.LIGHT,ui.CAPTION,TAB+3)
    label(146,133,111,text(release.date):sub(1,10),ui.SLATE)
    label(261,133,125,info.license,ui.SLATE)
    label(14,174,205,"Последние коммиты",ui.INK,ui.CAPTION,TAB+1)
    label(229,174,130,info.branch,ui.NAVY)
    label(430,174,136,"Время UTC",ui.SLATE)
    rule(196)
    for i=0,math.min(4,#log)-1 do row(i,204+i*22,false) end
end

local function history()
    label(14,77,387,info.branch.."    Страница "..page,ui.NAVY)
    if page>1 then ui.button(LEFT,401,73,78,"Новее") end
    if #log==PAGE then ui.button(RIGHT,487,73,81,"Раньше") end
    for i=0,#log-1 do row(i,104+i*23,true) end
end

local function files()
    ui.button(BACK,12,72,37,"↑")
    label(57,75,469,"/"..directory,ui.NAVY)
    rule(98)
    lines=#entries
    for i=0,math.min(8,lines-top)-1 do
        local e,y=entries[top+i+1],105+i*23
        ui.add(ui.RECT,ITEM+i,10,y-4,561,23,"",i%2==1 and ui.FACE or ui.PAPER)
        label(18,y,31,e.dir and "▸" or "·",e.dir and ui.RED or ui.SLATE,ui.CAPTION,ITEM+i)
        label(49,y,368,e.name,e.dir and ui.NAVY or ui.INK)
        local amount=e.size<1024 and e.size.." Б" or math.floor(e.size/1024).." КиБ"
        label(466,y,100,e.dir and "Папка" or amount,ui.SLATE)
    end
end

local function document(s,y,rows)
    local start=1
    lines=ui.lines(s)
    for i=1,top do
        local n=s:find("\n",start,true)
        if not n then return end
        start=n+1
    end
    for j=1,rows do
        if start>#s then break end
        local n=s:find("\n",start,true) or (#s+1)
        local c=s:sub(start,start)
        local ink=ui.INK
        if view=="diff" and (c=="-" or c=="+" or c=="@") then
            ink=c=="-" and ui.RED or ui.NAVY
            ui.rect(9,y,c=="@" and 560 or 3,17,c=="@" and ui.FACE or ink)
        end
        local raw=view=="source"
        if raw then label(10,y,40,fmt("%4d",top+j),ui.SLATE,ui.MONO) end
        label(raw and 58 or 17,y,raw and 504 or 546,s:sub(start,math.min(n-1,start+offset*4+128)),ink,ui.MONO,0,offset)
        start,y=n+1,y+18
    end
end

local function details()
    ui.button(BACK,12,72,36,"←")
    if view=="source" then
        label(60,74,504,file,ui.NAVY,ui.CAPTION)
        rule(98)
        return document(source,105,10)
    end
    local r=log[chosen]
    label(58,74,503,r.title,ui.INK,ui.CAPTION)
    label(58,93,494,r.name.."     "..r.date.." UTC",ui.SLATE)
    rule(115)
    if #changes==0 then return label(16,123,524,"Изменённых файлов нет",ui.SLATE) end
    local f=obj(changes[which])
    label(14,125,301,text(f.filename),ui.NAVY,ui.CAPTION)
    label(321,125,98,"+"..count(f.additions).."  -"..count(f.deletions),ui.SLATE)
    if #changes>1 then
        if which>1 then ui.button(LEFT,428,122,29,"←") end
        label(465,125,69,which.." / "..#changes,ui.SLATE)
        if which<#changes then ui.button(RIGHT,538,122,29,"→") end
    end
    if text(f.patch)~="" then document(f.patch,155,7)
    else lines=0 label(14,158,536,"Для этого файла GitHub не вернул сравнение",ui.SLATE) end
end

local function tag()
    label(14,76,237,release.tag or "Нет релизов",ui.NAVY,ui.CAPTION)
    if not release.tag then return end
    label(361,76,208,release.date.." UTC",ui.SLATE)
    label(14,97,545,"Сборки   "..release.assets.."      Загрузки   "..release.downloads,ui.SLATE)
    rule(119)
    document(release.notes~="" and release.notes or "Нет описания",129,9)
end

local island=landscape()
local names={"overview","history","files","release"}
local pages={home=overview,overview=overview,history=history,files=files,release=tag,source=details,diff=details}
local active={home=1,overview=1,history=2,files=3,release=4,diff=2,source=3}
local rows={source=10,diff=7,files=8,release=9}
local function draw()
    ui.begin("GitHub",582,318)
    ui.add(ui.BACKDROP,0,0,0,582,318,"",ui.PAPER)
    ui.rect(0,0,582,34,27)
    ui.rect(14,9,3,14,ui.MINT)
    ui.rect(15,16,7,2,ui.MINT)
    ui.rect(21,11,2,6,ui.MINT)
    ui.rect(13,8,5,5,ui.MINT)
    ui.rect(13,20,5,5,ui.MINT)
    ui.rect(20,8,5,5,ui.AMBER)
    label(39,9,325,repo,ui.LIGHT,ui.CAPTION,PROJECT)
    ui.button(PROJECT,372,6,89,"Проект")
    ui.button(REFRESH,467,6,105,job and "Отменить" or "Обновить")
    ui.rect(0,34,582,29,ui.FACE)
    for i,name in ipairs(tabs) do
        local x=(i-1)*96
        label(x+20,40,81,name,i==active[view] and ui.INK or ui.SLATE,ui.CAPTION,TAB+i-1)
        if i==active[view] then ui.rect(x+13,59,78,3,ui.RED) end
    end
    ui.rect(0,62,582,1,ui.EDGE)
    pages[view]()
    rule(294)
    label(12,298,404,status,ui.SLATE)
    if not job and rows[view] and lines>0 then label(456,298,113,(top+1).." / "..lines,ui.SLATE) end
    if island and active[view]==1 then ui.bitmap(397,71,176,92,88,46,island,true)
    else ui.show() end
end

local function project()
    local value=ui.ask(ui.PROMPT,"Публичный проект   владелец/репозиторий",repo)
    if not value then return end
    local owner,name=value:match("^([%w_.-]+)/([%w_.-]+)$")
    if not owner or #value>=88 or owner:sub(1,1)=="." or name=="." or name==".." then
        return tell("Нужно имя вида MihailRis/voxelcore")
    end
    repo=value
    request("meta")
end

local function back()
    if view=="diff" then select_view(previous)
    elseif view=="source" then select_view("files") top=previous
    elseif view=="files" and directory~="" then
        target=directory:match("^(.*)/") or ""
        request("dir")
    else select_view("overview") end
end

local function open(i)
    if view=="files" then
        local e=entries[top+i]
        if not e then return end
        target=(directory=="" and "" or directory.."/")..e.name
        if #target>=384 then return tell("Слишком длинный путь") end
        if e.dir then return request("dir") end
        if e.size>LIMIT then return fail(-90) end
        previous,file=top,e.name
        request("raw")
    elseif log[i] and (view=="overview" or view=="history") then
        previous,chosen=view,i
        request("change")
    end
end

local function tab(i)
    select_view(names[i])
    if view=="files" and not loaded then target="" request("dir")
    elseif view=="overview" and page>1 or view=="history" and #log==0 then wanted=1 request("log")
    elseif view=="release" and not release.tag then request("tag") end
end

local function move(delta)
    if view=="history" then
        if delta>0 and #log==PAGE or delta<0 and page>1 then
            wanted=page+(delta<0 and -1 or 1)
            request("log")
        end
    elseif rows[view] then top=math.max(0,math.min(top+delta,lines-rows[view])) end
end

local function input(event,key)
    local id=event=="click" and key or 0
    if event=="key" then
        if key==27 and not job and active[view]==1 then return false end
        if key==27 or key==8 then id=job and REFRESH or BACK end
        if key==0x11000d or key==13 then id=REFRESH end
        if key==15 then id=PROJECT end
        if key==9 then id=TAB+active[view]%4 end
        if not job and rows[view] and view~="files" then
            if key==0x110001 and offset<1024 then offset=offset+12 end
            if key==0x110000 and offset>=12 then offset=offset-12 end
        end
    end
    dirty=true
    if id==REFRESH then
        if job then close() tell("Запрос отменён") else request("meta") end
    elseif job then return
    elseif id==PROJECT then project()
    elseif view=="home" then return
    elseif id==BACK then back()
    elseif id>=ITEM then open(id-ITEM+1)
    elseif id>=TAB then tab(id-TAB+1)
    elseif id==LEFT or id==RIGHT then
        local delta=id==LEFT and -1 or 1
        if view=="diff" and changes[which+delta] then which,top,offset=which+delta,0,0
        else move(delta) end
    elseif event=="wheel" and view~="history" then move(-key)
    elseif event=="key" then
        if key==0x110007 or key==0x110008 then move(key==0x110007 and -7 or 7) end
        if key==0x110002 or key==0x110003 then move(key==0x110002 and -1 or 1) end
        if key==0x110004 then top,offset=0,0 end
    end
end

while true do
    if job then
        local ok=pcall(poll)
        if not ok then fail(-71) collectgarbage() end
    end
    if dirty then draw() dirty=false end
    local event,key=ui.poll()
    if not event then d2.sleep(job and 24 or 40)
    elseif event=="close" or input(event,key)==false then break end
end
close()
