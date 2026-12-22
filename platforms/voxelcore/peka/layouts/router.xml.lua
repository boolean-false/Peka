local ethernet=require("peka:ethernet")
local key=require("voxelcore.peka.modules.panels").key
local target,index,access,viewing,request,grant
local internet,unlock,savedKey,result

function leave()
    hud.close_inventory()
end

local function refresh()
    if not target then return end
    local v=ethernet.view(target,index)
    if not v then return leave() end
    document.save.enabled=v.name~=""
    if v.total==0 then viewing=false end
    if index>(viewing and v.total or #v.peers) then index=1 end
    document.count.text=v.count>0 and "Запросы   "..v.count or "В сети   "..#v.peers
    document.access.text=access and "К настройкам" or v.count>0 and "Запросы   "..v.count or "Разрешения   "..v.total
    document.settings.visible=not access
    document.save.visible=not access
    document.rights.visible=access
    document.list.visible=access
    if not access then
        local n=v.peers[index]
        document.peer.text=n and (n.name.."    "..n.ip.."    "..(n.wifi and "Wi-Fi" or "Ethernet").."     "..index.." / "..#v.peers)
            or "Нет подключённых компьютеров"
        document.peer.enabled=#v.peers>1
        -- VoxelCore возвращает placeholder через .text пустого поля. Подсказка только в notice
        document.internet.text=internet and "Включён" or "Выключен"
        document.internet.enabled=v.online or internet
        document.notice.text=v.error or result or (v.multiple and "В одной линии должен быть один роутер"
            or not v.online and "Внешняя сеть недоступна в VoxelCore"
            or savedKey~="" and "Оставьте поле пустым, чтобы сохранить пароль"
            or "Открытая сеть. Пароль можно оставить пустым")
        return
    end
    local q=viewing and v.grant or v.request
    local nextId=not viewing and q and q.id or nil
    if nextId and request~=nextId then unlock=time.precise_time()+.45 end
    request=nextId
    grant=viewing and q and q.id or nil
    document.no.visible=request~=nil
    document.yes.visible=request~=nil
    document.yes.enabled=time.precise_time()>=unlock
    document.list.enabled=v.total>0
    document.list.text=viewing and "К запросам" or "Выданы разрешения   "..v.total
    document.next.visible=viewing and v.total>1
    document.next.text="Дальше     "..index.." / "..v.total
    document.revoke.visible=viewing
    if q then ethernet.describe(document,q)
    else
        document.source.text="Запросов нет"
        document.direction.text=""
        document.target.text=v.internet and "Доступ по разрешению игрока" or "Интернет выключен"
        document.details.text=""
        document.warning.text=""
    end
end

function clear_key()
    savedKey=""
    document.password.text=""
    result="Сеть станет открытой после применения"
    refresh()
end

function toggle_internet()
    internet=not internet
    result=internet and "Для каждого внешнего адреса потребуется разрешение" or "Внешние соединения закроются после применения"
    refresh()
end

function apply()
    local password=document.password.text
    if password=="" then password=savedKey end
    local ok,message=ethernet.configure(target,document.ssid.text,password,internet)
    result=message or "Настройки сохранены"
    if ok then
        savedKey=password
        document.password.text=""
        document.ssid.text=ethernet.view(target).name
    end
    refresh()
end

function decide(allow)
    if allow and time.precise_time()<unlock then return end
    if request then ethernet.decide(target,request,allow) end
    refresh()
end

function page()
    access,index=not access,1
    local v=ethernet.view(target)
    viewing=v and v.count==0 and v.total>0
    refresh()
end

function permissions()
    viewing,index=not viewing,1
    refresh()
end

function revoke()
    if grant then ethernet.revoke(target,grant) end
    refresh()
end

function advance()
    index=index+1
    refresh()
end

function on_open(x,y,z)
    target,index,viewing,unlock=key(x,y,z),1,false,0
    local v=ethernet.view(target)
    if not v then return leave() end
    internet,savedKey,access,result=v.internet,v.password,v.count>0,nil
    document.ssid.text=v.name
    document.password.text=""
    ethernet.watch(refresh)
    refresh()
end

function on_close()
    document.password.text=""
    target,request,grant,savedKey=nil,nil,nil,nil
    ethernet.watch(nil)
end
