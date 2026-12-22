-- Координаты и чувствительность в пространстве гостя. Перемещаем только слой HUD
local M={}
local fx,fy,width,height
local lastX,lastY,lastSize,lastSprite
local canvas,canvasW,canvasH
local texture="peka_pointer"

function M.close()
    if canvas then canvas:unbind_texture() end
    canvas,lastSprite=nil,nil
end

-- Границы видимого кадра. Только здесь округляем размер перед передачей в GUI
function M.fit(w,h,gw,gh,integer)
    local k=math.min(w/gw,h/gh)
    if integer and k>=1 then k=math.floor(k) end
    local iw,ih=math.floor(gw*k+.5),math.floor(gh*k+.5)
    return math.floor((w-iw+1)/2),math.floor((h-ih+1)/2),iw,ih
end

function M.pixel(u,v,w,h,gw,gh,drag)
    local x,y=math.floor(u*gw/w),math.floor(v*gh/h)
    if x>=0 and x<gw and y>=0 and y<gh then return x,y end
    if drag then return math.max(0,math.min(gw-1,x)),math.max(0,math.min(gh-1,y)) end
end

function M.reset(x,y)
    fx,fy,width,height=x,y,nil,nil
    lastX,lastY,lastSize,lastSprite=nil,nil,nil,nil
end

function M.move(w,h,dx,dy,speed)
    if not fx then fx,fy=w/2,h/2
    elseif width and (w~=width or h~=height) then fx,fy=fx*w/width,fy*h/height end
    width,height=w,h
    local ratio=speed*w/96000
    fx=math.min(w-1,math.max(0,fx+dx*ratio))
    fy=math.min(h-1,math.max(0,fy+dy*ratio))
    return math.floor(fx),math.floor(fy)
end

function M.draw(node,glass,pc,index,x,y)
    local p=pc.card and pc.card.pointer
    if not p then node.visible=false return end
    local sprite=pc.card.sprites[p.id]
    local u,v,scale
    if glass then
        local pos,size=glass.wpos,glass.size
        u,v=pos[1]+(x+.5)*size[1]/width,pos[2]+(y+.5)*size[2]/height
        scale=size[2]/height
    else
        u,v,scale=require("peka:monitors").project(pc,index,x,y)
    end
    if not u then node.visible=false return end
    local k=math.max(1,math.min(6,math.floor(scale+.5)))
    u,v=math.floor(u)-p.x*k,math.floor(v)-p.y*k
    if sprite~=lastSprite then
        if not canvas or canvasW~=sprite.w or canvasH~=sprite.h then
            M.close()
            canvasW,canvasH=sprite.w,sprite.h
            canvas=Canvas({canvasW,canvasH})
            canvas:create_texture(texture)
            node.src=texture
            lastSize=nil
        end
        canvas:set_data(sprite.ram)
        canvas:update()
        lastSprite=sprite
    end
    if u~=lastX or v~=lastY then node.pos={u,v} end
    if k~=lastSize then node.size={sprite.w*k,sprite.h*k} end
    if not node.visible then node.visible=true end
    lastX,lastY,lastSize=u,v,k
end

return M
