#include "lua.h"
#include "lauxlib.h"
#include <desk.h>
#include <pek_json.h>
#include <stdio.h>
#include <stdlib.h>

static int arg(lua_State *L,int n) { return luaL_checkint(L,n); }
static int result(lua_State *L,int n) { lua_pushinteger(L,n); return 1; }
static int clock_ms(lua_State *L) { lua_pushnumber(L,d2_millis()); return 1; }
static int seconds(lua_State *L) { lua_pushnumber(L,d2_millis()/1000.0); return 1; }
static int epoch(lua_State *L) { lua_pushnumber(L,d2_epoch()); return 1; }
static int rm(lua_State *L) { lua_pushboolean(L,!remove(luaL_checkstring(L,1))); return 1; }
static int mv(lua_State *L) {
    lua_pushboolean(L,!rename(luaL_checkstring(L,1),luaL_checkstring(L,2)));
    return 1;
}
static int stop(lua_State *L) { exit(luaL_optint(L,1,0)); }
static int sleep_ms(lua_State *L) {
    int ms=arg(L,1);
    luaL_argcheck(L,ms>=0,1,"Нужна задержка в мс");
    return result(L,d2_sleep_ms(ms));
}
static int key(lua_State *L) { return result(L,d2_getkey()); }
static int keys(lua_State *L) { return result(L,d2_key_group(luaL_optint(L,1,0))); }
static int key_down(lua_State *L) { lua_pushboolean(L,d2_key_down(arg(L,1))); return 1; }
static int key_event(lua_State *L) { return result(L,d2_key_event()); }
static int pointer(lua_State *L) {
    d2_mouse_event e;
    if (d2_mouse(&e)<=0) return 0;
    lua_pushinteger(L,e.x);
    lua_pushinteger(L,e.y);
    lua_pushinteger(L,e.buttons);
    lua_pushinteger(L,e.wheel);
    return 4;
}

static d2_u32 *pixels;
static void check_frame(lua_State *L) {
    if (!pixels) pixels=calloc(D2_WIDTH*D2_HEIGHT,sizeof(*pixels));
    if (!pixels) luaL_error(L,"Нет памяти для экрана");
}
static unsigned color(unsigned rgb) {
    return 0xff000000u|(rgb&255)<<16|(rgb&65280)|((rgb>>16)&255);
}
static int rect(lua_State *L) {
    int x=arg(L,1),y=arg(L,2),w=arg(L,3),h=arg(L,4);
    unsigned ink=color(arg(L,5));
    check_frame(L);
    if (x>=D2_WIDTH || y>=D2_HEIGHT || w<=0 || h<=0) return 0;
    if (x<0) { w+=x; x=0; }
    if (y<0) { h+=y; y=0; }
    if (w>D2_WIDTH-x) w=D2_WIDTH-x;
    if (h>D2_HEIGHT-y) h=D2_HEIGHT-y;
    for (int j=0;j<h;j++) {
        unsigned *row=pixels+(y+j)*D2_WIDTH+x;
        for (int i=0;i<w;i++) row[i]=ink;
    }
    return 0;
}
static int clear(lua_State *L) {
    unsigned ink=color(luaL_optint(L,1,0));
    check_frame(L);
    for (int i=0;i<D2_WIDTH*D2_HEIGHT;i++) pixels[i]=ink;
    return 0;
}
static int show(lua_State *L) {
    check_frame(L);
    return result(L,d2_present_frame(D2_WIDTH,D2_HEIGHT,D2_RGBA8,pixels,NULL));
}

static int note(lua_State *L) {
    unsigned pitch=arg(L,1),ms=arg(L,2),vol=luaL_optint(L,3,80);
    if (pitch>127 || vol>127 || ms<1 || ms>60000) return luaL_error(L,"Проверьте ноту, длительность и громкость");
    static const d2_u8 patch[36]={[11]=32,[12]=240,[13]=11};
    d2_u32 events[]={0,0x90|pitch<<8|vol<<16,ms,0x80|pitch<<8};
    d2_fm_score score={1,1000,ms+80,(unsigned)patch,1,(unsigned)events,2};
    return result(L,d2_sys(D2_FM_PLAY,(int)&score));
}

static int command_key(lua_State *L) { return result(L,d2_command_key(arg(L,1))); }

static int mic_open(lua_State *L) {
    int caps=d2_sys(D2_AUDIO_CAPS,0);
    if (caps<0) {
        caps=d2_audio_acquire();
        if (caps<0) return result(L,caps);
    }
    int rate=d2_capture_open();
    if (rate<0) { d2_capture_close(); d2_audio_release(); }
    return result(L,rate);
}

static int mic_info(lua_State *L) {
    lua_pushinteger(L,d2_capture_rate());
    lua_pushinteger(L,d2_capture_channels());
    lua_pushinteger(L,d2_capture_lost());
    return 3;
}

static int mic_read(lua_State *L) {
    int n=luaL_optint(L,1,1024);
    luaL_argcheck(L,n>=1 && n<=4096,1,"От 1 до 4096 кадров");
    int channels=d2_capture_channels();
    if (channels<0) return result(L,channels);
    static short samples[4096*2];
    int frames=d2_capture_read(samples,n);
    if (frames<0) return result(L,frames);
    lua_pushlstring(L,(const char*)samples,frames*channels*2);
    return 1;
}

static int mic_close(lua_State *L) {
    int rc=d2_capture_close();
    d2_audio_release();
    return result(L,rc);
}

static desk_canvas canvas;
#define view canvas.view
static int window(lua_State *L) {
    const char *title=luaL_checkstring(L,1);
    unsigned w=arg(L,2),h=arg(L,3);
    if (!*title || w<160 || w>628 || h<48 || h>338) return luaL_error(L,"Проверьте имя и размер окна");
    unsigned flags=luaL_optint(L,4,0);
    if (flags&~(DESK_ON_CLOSE|DESK_ON_FOCUS|DESK_TRACK|DESK_DIRTY))
        return luaL_error(L,"Неизвестный флаг окна");
    desk_begin(&view,title,w,h);
    view.features=flags;
    return 0;
}
static int item(lua_State *L,int rc) {
    if (rc<0) return luaL_error(L,"Элемент не помещается в окно");
    return 0;
}
static int label(lua_State *L) {
    return item(L,desk_label(&view,arg(L,1),arg(L,2),luaL_checkstring(L,3),luaL_optint(L,4,DESK_INK)));
}
static int button(lua_State *L) {
    return item(L,desk_button(&view,arg(L,1),arg(L,2),arg(L,3),arg(L,4),luaL_checkstring(L,5)));
}
static int box(lua_State *L) {
    return item(L,desk_rect(&view,arg(L,1),arg(L,2),arg(L,3),arg(L,4),arg(L,5)));
}
static int add(lua_State *L) {
    int kind=arg(L,1);
    luaL_argcheck(L,kind>=DESK_LABEL && kind<=DESK_CAPTION,1,"Неизвестный элемент");
    return item(L,desk_add(&view,kind,arg(L,2),arg(L,3),arg(L,4),arg(L,5),arg(L,6),
                            luaL_checkstring(L,7),luaL_optint(L,8,DESK_INK)));
}
static int control(lua_State *L) {
    int kind=arg(L,1);
    luaL_argcheck(L,kind>=DESK_FIELD && kind<=DESK_PROGRESS,1,"Неизвестный элемент");
    return item(L,desk_control(&view,kind,arg(L,2),arg(L,3),arg(L,4),arg(L,5),luaL_checkstring(L,6),arg(L,7)));
}
static int resize(lua_State *L) {
    int w=arg(L,1),h=arg(L,2);
    if (w<160 || h<48 || (unsigned)w>view.w || (unsigned)h>view.h) return luaL_error(L,"Неверный размер");
    desk_resize(&view,w,h);
    return 0;
}
static int ask(lua_State *L) {
    int mode=arg(L,1);
    luaL_argcheck(L,mode>=DESK_ALERT && mode<=DESK_SAVE,1,"Неизвестный диалог");
    char text[256]={0};
    int rc=desk_ask(mode,luaL_checkstring(L,2),luaL_optstring(L,3,""),text);
    if (rc==1) lua_pushstring(L,text);
    else lua_pushnil(L);
    lua_pushinteger(L,rc);
    return 2;
}
static int changes(lua_State *L) {
    return result(L,desk_changes(luaL_checkstring(L,1)));
}
static int launch(lua_State *L) {
    return result(L,desk_launch(luaL_checkstring(L,1),luaL_optstring(L,2,"")));
}
static int open_path(lua_State *L) { return result(L,desk_open(luaL_checkstring(L,1))); }
static int terminal(lua_State *L) { return result(L,desk_terminal(luaL_checkstring(L,1))); }
static int bitmap(lua_State *L) {
    size_t size;
    const unsigned char *data=(const unsigned char *)luaL_checklstring(L,7,&size);
    int w=arg(L,3),h=arg(L,4),cols=arg(L,5),rows=arg(L,6);
    unsigned x=arg(L,1),y=arg(L,2);
    if (cols<1 || rows<1 || cols>DESK_IMAGE_LIMIT/rows || size!=(unsigned)(cols*rows) ||
        x>=view.w || y>=view.h || w<1 || h<1 || (unsigned)w>view.w-x || (unsigned)h>view.h-y)
        return luaL_error(L,"Проверьте размер растра");
    canvas.x=x; canvas.y=y; canvas.w=w; canvas.h=h;
    canvas.cols=cols; canvas.rows=rows;
    if (lua_toboolean(L,8)) view.features|=DESK_ILLUSTRATION;
    if (desk_bitmap(&canvas,data)<0) return luaL_error(L,"Не удалось вывести растр");
    return 0;
}
static int lines(lua_State *L) {
    size_t size;
    const char *s=luaL_checklstring(L,1,&size);
    int n=1;
    for (size_t i=1;i<size;i++) if (s[i-1]=='\n') n++;
    return result(L,n);
}
static int istext(lua_State *L) {
    size_t size;
    const char *s=luaL_checklstring(L,1,&size);
    for (size_t i=0;i<size;i++) {
        unsigned c=(unsigned char)s[i];
        if (c<32 && c!=9 && c!=10 && c!=13) { lua_pushboolean(L,0); return 1; }
        if (c>=128) {
            int n=pek_utf8_tail(c,s+i+1);
            if (!n) { lua_pushboolean(L,0); return 1; }
            i+=n;
        }
    }
    lua_pushboolean(L,1);
    return 1;
}
/* В ширину надписи и буфер desk_item должны поместиться целые символы */
static int clip(lua_State *L) {
    const char *s=luaL_checkstring(L,1);
    int width=arg(L,2),skip=luaL_optint(L,3,0);
    char text[120];
    int n=0;
    while (*s && *s!='\n' && *s!='\r' && width>0) {
        unsigned c=(unsigned char)*s;
        int len=c<128?1:1+pek_utf8_tail(c,s+1);
        if (skip>0) { s+=len; skip--; continue; }
        if (n+len>116) break;
        if (c<32 || (c>=128 && len==1)) text[n]=' ';
        else memcpy(text+n,s,len);
        n+=len;
        width-=len>2?2:1;
        s+=len;
    }
    if (*s && *s!='\r' && *s!='\n') { memcpy(text+n,"…",3); n+=3; }
    lua_pushlstring(L,text,n);
    return 1;
}

static int option(lua_State *L,const char *name,int def) {
    if (lua_isnoneornil(L,6)) return def;
    luaL_checktype(L,6,LUA_TTABLE);
    lua_getfield(L,6,name);
    int value=luaL_optint(L,-1,def);
    lua_pop(L,1);
    return value;
}

static int text_view(lua_State *L) {
    size_t n;
    const char *s=luaL_checklstring(L,5,&n);
    int x=arg(L,1),y=arg(L,2),w=arg(L,3),h=arg(L,4);
    if (n>=DESK_PIXELS || memchr(s,0,n) || w<30 || h<30 ||
        (unsigned)x>=view.w || (unsigned)y>=view.h ||
        (unsigned)w>view.w-x || (unsigned)h>view.h-y)
        return luaL_error(L,"Проверьте размер области текста");
    canvas.x=x; canvas.y=y; canvas.w=w; canvas.h=h;
    canvas.cols=(w-22)/8; canvas.rows=(h-12)/17;
    canvas.caret_x=option(L,"caret_x",-1);
    canvas.caret_y=option(L,"caret_y",-1);
    canvas.first=option(L,"first",0);
    canvas.last=option(L,"last",0);
    canvas.total=option(L,"total",0);
    canvas.scroll=option(L,"scroll",0);
    if (canvas.first>canvas.last || canvas.last>n || canvas.total>32769 ||
        canvas.scroll>(canvas.total>(unsigned)canvas.rows?canvas.total-canvas.rows:0))
        return luaL_error(L,"Проверьте выделение и прокрутку");
    view.content=DESK_TEXT;
    canvas.bytes=n+1;
    memcpy(canvas.data,s,n+1);
    if (desk_present(&canvas)<0) return luaL_error(L,"Не удалось вывести текст");
    return 0;
}
static int draw(lua_State *L) {
    if (desk_show(&view)<0) return luaL_error(L,"Откройте рабочий стол PekOS");
    return 0;
}
static int poll(lua_State *L) {
    desk_event e;
    int n=desk_poll(&e);
    if (!n) return 0;
    if (n<0) return luaL_error(L,"Окно закрыто");
    static const char *names[]={"","click","key","wheel","focus","size","close","drag","release","double","result"};
    lua_pushstring(L,(unsigned)e.kind<sizeof(names)/sizeof(names[0])?names[e.kind]:"unknown");
    lua_pushinteger(L,e.value);
    lua_pushinteger(L,e.x);
    lua_pushinteger(L,e.y);
    return 4;
}
void open_json(lua_State *L);
void open_net(lua_State *L);
void open_usb(lua_State *L);
void open_sdk(lua_State *L) {
    static const luaL_Reg os[]={{"clock",seconds},{"time",epoch},{"remove",rm},{"rename",mv},{"exit",stop},{NULL,NULL}};
    static const luaL_Reg pc[]={{"millis",clock_ms},{"sleep",sleep_ms},{"key",key},{"keys",keys},
        {"command_key",command_key},{"key_down",key_down},{"key_event",key_event},
        {"mic_open",mic_open},{"mic_info",mic_info},
        {"mic_read",mic_read},{"mic_close",mic_close},{"mouse",pointer},{"rect",rect},{"clear",clear},{"present",show},{"note",note},{NULL,NULL}};
    static const luaL_Reg gui[]={{"begin",window},{"label",label},{"button",button},{"rect",box},
        {"lines",lines},{"istext",istext},{"clip",clip},{"add",add},{"control",control},{"resize",resize},{"ask",ask},{"launch",launch},
        {"open",open_path},{"terminal",terminal},{"bitmap",bitmap},{"changes",changes},{"text",text_view},{"show",draw},{"poll",poll},{NULL,NULL}};
    luaL_register(L,"os",os);
    luaL_register(L,"d2",pc);
    luaL_register(L,"desk",gui);
    static const struct { const char *name; int value; } constants[]={
#define FIELD(x) {#x,DESK_##x}
        FIELD(LABEL), FIELD(BUTTON), FIELD(RECT), FIELD(FIELD), FIELD(CHECK), FIELD(MENU),
        FIELD(PROGRESS), FIELD(MONO), FIELD(ICON), FIELD(BACKDROP), FIELD(CAPTION),
        FIELD(INK), FIELD(LIGHT), FIELD(FACE), FIELD(PAPER), FIELD(EDGE), FIELD(SLATE),
        FIELD(NAVY), FIELD(TEAL), FIELD(FAINT), FIELD(MINT), FIELD(AMBER), FIELD(RED), FIELD(ACCENT),
        FIELD(ON_CLOSE), FIELD(ON_FOCUS), FIELD(TRACK), FIELD(DIRTY),
        FIELD(DISK), FIELD(BRUSH), FIELD(ERASER), FIELD(FILL), FIELD(LINE), FIELD(BOX), FIELD(SELECTION), FIELD(OVAL), FIELD(PICKER),
        FIELD(ALERT), FIELD(CONFIRM), FIELD(PROMPT), FIELD(OPEN), FIELD(SAVE)
#undef FIELD
    };
    for (unsigned i=0;i<sizeof(constants)/sizeof(*constants);i++) {
        lua_pushinteger(L,constants[i].value);
        lua_setfield(L,-2,constants[i].name);
    }
    open_json(L);
    open_net(L);
    open_usb(L);
}
