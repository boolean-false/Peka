/* Выбор носителя и настройки загрузки выполняются в госте D2IR */
#include "d2_boot.h"
#include "screen.h"

enum { HDD, FDD };
enum { HDD_FIRST=1, SKIP_MENU=2 };
enum { MISSING=-13, MANUAL=0, LOADING=1 };
typedef struct {
    d2_device device;
    d2_boot_record record;
    int status;
} drive;
static drive slots[2];
static unsigned memory, speed, audio, video;

static void inspect(drive *slot) {
    slot->status=slot->device.handle?d2_read_boot_record(&slot->device,&slot->record):MISSING;
}

static void scan(void) {
    d2_device d;
    for (unsigned i=0;d2_device_at(i,&d)==0;i++) {
        if (d.kind==D2_DEV_CPU) speed=d.value;
        if (d.kind==D2_DEV_RAM) memory=d.value>>10;
        if (d.kind==D2_DEV_AUDIO) audio=d.caps;
        if (d.kind==D2_DEV_VIDEO) video=d.caps;
        if (d.kind==D2_DEV_HDD || d.kind==D2_DEV_FDD)
            slots[d.kind==D2_DEV_FDD].device=d;
    }
    inspect(&slots[HDD]);
    inspect(&slots[FDD]);
}

/* При включённом питании меняться может только дискета */
static int changed(void) {
    drive *slot=&slots[FDD];
    d2_device d;
    if (!slot->device.handle || d2_device_at(slot->device.index,&d)!=0 ||
        d.generation==slot->device.generation) return 0;
    slot->device=d;
    inspect(slot);
    return 1;
}

static int preferred(int settings) {
    int first=(settings&HDD_FIRST)?HDD:FDD;
    if (!slots[first].status) return first;
    if (!slots[1-first].status) return 1-first;
    if (slots[FDD].device.value || !slots[HDD].device.handle) return FDD;
    return HDD;
}

static const letter *reason(int code) {
    switch (code) {
        case MISSING: return u"Нет устройства";
        case D2_EMPTY_RECORD: return u"Пустой диск";
        case D2_BAD_RECORD: return u"Нет загрузочной записи";
        case D2_NO_MEDIA: return u"Нет дискеты";
        case D2_STALE: return u"Дискета заменена";
        case D2_BAD_CHECKSUM: return u"Ошибка контрольной суммы";
        case D2_BAD_IMAGE: return u"Неверная программа D2IR";
        case D2_NO_MEMORY: return u"Недостаточно ОЗУ в ПК";
        case D2_WORLD_MEMORY: return u"Лимит ОЗУ мира";
        default: return u"Ошибка чтения";
    }
}

static void hardware(void) {
    for (int i=0;i<6;i++) {
        rect(28+4*i,20,2,34,WHITE);
        rect(22,26+4*i,34,2,WHITE);
    }
    rect(25,23,28,28,WHITE);
    rect(26,24,26,26,BLACK);
    text(31,29,u"M1",WHITE|BOLD);
    text(72,20,u"Peka M1 System BIOS",WHITE|BOLD);
    text(72,38,u"Версия 1.10",GRAY);
    text(24,84,u"Процессор",GRAY);
    text(225,84,u"D2-",LIGHT);
    number(249,84,speed,LIGHT);
    text(24,102,u"Оперативная память",GRAY);
    text(number(225,102,memory,LIGHT),102,u" КиБ",LIGHT);
    text(24,120,u"Видеоадаптер",GRAY);
    text(225,120,(video&D2_VIDEO_RASTER)?u"D2 Graphics":u"M1",LIGHT);
    text(24,138,u"Звуковая карта",GRAY);
    text(225,138,!audio?u"Не установлена":(audio&D2_AUDIO_FM)?u"D2 Sound FM":u"D2 PCM",LIGHT);
    text(24,168,u"Основной диск",GRAY);
    if (slots[HDD].device.handle) {
        text(225,168,slots[HDD].device.value==65536?u"HD32, 32 МиБ":u"HD128, 128 МиБ",LIGHT);
    } else text(225,168,u"Не установлен",LIGHT);
    text(24,186,u"Дисковод",GRAY);
    const d2_device *drive=&slots[FDD].device;
    if (!drive->handle) text(225,186,u"Не установлен",LIGHT);
    else if (!drive->value) text(225,186,u"D2 FDD+, нет дискеты",LIGHT);
    else {
        text(225,186,u"D2 FDD+,",LIGHT);
        unsigned kib=drive->value/2;
        if (kib%1024) text(number(297,186,kib,LIGHT),186,u" КиБ",LIGHT);
        else text(number(297,186,kib/1024,LIGHT),186,u" МиБ",LIGHT);
    }
}

static void post(int selected,int state) {
    d2_input_mode(D2_INPUT_POINTER);
    rect(0,0,WIDTH,HEIGHT,BLACK);
    hardware();
    int empty=slots[HDD].status && slots[FDD].status;
    const letter *title=empty?u"Загрузочный диск не найден":u"Загрузочное устройство";
    if (state==LOADING) title=u"Чтение и проверка программы...";
    else if (state<0) title=reason(state);
    text(24,240,title,WHITE|BOLD);
    for (int i=0;i<2;i++) {
        const drive *s=&slots[i];
        int y=268+i*21,color=LIGHT;
        if (!empty && selected==i) {
            color=BLACK;
            rect(24,y-2,584,19,LIGHT);
            text(32,y,u">",BLACK|BOLD);
        }
        text(56,y,i==HDD?u"HDD 0":u"FDD 0",color);
        if (s->device.handle)
            text(176,y,i==FDD?u"Дисковод":s->device.value==65536?u"HD32":u"HD128",color);
        text(384,y,s->status?reason(s->status):u"D2IR",color);
    }
    if (state!=LOADING) {
        text(24,356,empty?u"Enter  Повторить":u"Enter  Запуск       ↑↓  Выбор",GRAY);
        text(504,356,u"F2  Настройка",GRAY);
    }
    present();
}

static void setup(int settings,int focus,int error) {
    d2_input_mode(D2_INPUT_POINTER|D2_INPUT_ESCAPE);
    rect(0,0,WIDTH,HEIGHT,BLUE);
    text(24,16,u"Peka M1 BIOS Setup",WHITE|BOLD);
    text(584,16,u"1.10",WHITE);
    rect(0,48,WIDTH,304,PAPER);
    rect(15,60,610,278,INK);
    rect(16,61,608,276,PAPER);
    text(33,74,u"Загрузка",INK|BOLD);
    rect(16,101,608,1,INK);
    text(32,123,u"Порядок опроса устройств",INK);
    int first=(settings&HDD_FIRST)?HDD:FDD;
    for (int i=0;i<2;i++) {
        int y=157+i*30,active=!focus && !i;
        int device=i==0?first:1-first,color=active?WHITE:INK;
        if (active) rect(62,y-5,540,25,BLUE);
        text(33,y,i?u"2.":u"1.",INK);
        text(75,y,device==HDD?u"Жёсткий диск":u"Дисковод",color);
        text(542,y,device==HDD?u"HDD 0":u"FDD 0",color);
    }
    rect(32,224,576,1,INK);
    if (focus) rect(27,244,575,25,BLUE);
    text(32,249,u"Меню при включении",focus?WHITE:INK);
    text(settings&SKIP_MENU?510:518,249,settings&SKIP_MENU?u"Выключено":u"Включено",focus?WHITE:INK);
    if (error) text(32,301,u"Не удалось сохранить настройки",INK|BOLD);
    text(22,368,u"↑↓  Выбор      Пробел  Изменить      Enter  Применить      Esc  Отмена",WHITE);
    present();
}

/* Области нажатий знает только прошивка. Хост передаёт координаты пикселя */
static unsigned click(int *focus,int logo) {
    d2_mouse_event e;
    if (d2_mouse(&e)!=1) return 0;
    if (e.buttons&D2_MOUSE_RIGHT) return D2_KEY_ESCAPE;
    if (!(e.buttons&D2_MOUSE_LEFT)) return 0;
    int x=e.x,y=e.y;
    if (logo) {
        if (y<349 || y>387) return 0;
        if (x>=15 && x<100) return D2_KEY_F2;
        if (x>=450 && x<621) return D2_KEY_F10;
        return 0;
    }
    if (*focus<0) {
        if (x>=24 && x<608 && y>=266 && y<306)
            return D2_KEY_ENTER|(y<286?D2_KEY_1:D2_KEY_2);
        if (y>=348 && y<380) {
            if (x>=496 && x<616) return D2_KEY_F2;
            if (x>=16 && x<164) return D2_KEY_ENTER;
            if (x>=176 && x<296) return D2_KEY_SPACE;
        }
    } else {
        if (x>=27 && x<602 && ((y>=152 && y<207) || (y>=244 && y<269))) {
            *focus=y>=244;
            return D2_KEY_SPACE;
        }
        if (y>=352 && x>=135 && x<279) return D2_KEY_SPACE;
        if (y>=352 && x>=300 && x<465) return D2_KEY_ENTER;
        if (y>=352 && x>=480 && x<592) return D2_KEY_ESCAPE;
    }
    return 0;
}

static int boot(int selected) {
    drive *slot=&slots[selected];
    inspect(slot);
    if (slot->status) return slot->status;
    post(selected,LOADING);
    unsigned request[8]={32,1,slot->device.handle,slot->device.generation,
                         slot->record.first,slot->record.bytes,slot->record.checksum,0};
    return d2_sys(D2_BOOT,(int)(__UINTPTR_TYPE__)request);
}

/* Заставка принадлежит плате. Её можно пропустить или сразу остановить запуск */
static void splash(void) {
    static const d2_u8 mark[4][7]={
        {62,51,51,62,48,48,48},{0,0,30,51,63,48,31},
        {48,48,51,54,60,54,51},{0,0,30,3,31,51,31}
    };
    rect(0,0,WIDTH,HEIGHT,BLACK);
    for (int n=0;n<4;n++) for (int y=0;y<7;y++) for (int x=0;x<6;x++)
        if (mark[n][y]&(32>>x)) rect(182+(8*n+x)*6,161+y*6,6,6,n?WHITE:COPPER);
    rect(383,158,1,48,GRAY);
    for (int i=0;i<7;i++) {
        rect(411+6*i,154,3,56,GRAY);
        rect(403,162+6*i,55,3,GRAY);
    }
    rect(408,159,46,46,LIGHT);
    rect(410,161,42,42,BLACK);
    text(423,174,u"M1",WHITE|BOLD);
    text(24,361,u"F2",WHITE|BOLD);
    text(54,361,u"BIOS",GRAY);
    text(463,361,u"F10",WHITE|BOLD);
    text(501,361,u"Меню загрузки",GRAY);
    present();
}

int main(void) {
    scan();
    int settings=d2_sys(D2_BIOS_SETTINGS,-1);
    if (settings<0) settings=0;
    int selected=preferred(settings), focus=-1, draft=settings;
    int state=MANUAL, logo=1, redraw=1;
    unsigned previous=0;
    d2_input_mode(D2_INPUT_POINTER);
    splash();
    unsigned begin=d2_millis();
    for (;;) {
        unsigned keys=d2_keyboard(), pressed=keys&~previous;
        previous=keys;
        pressed|=click(&focus,logo);
        if (changed()) {
            logo=0;
            state=MANUAL;
            if (focus<0) redraw=1;
        }
        if (logo) {
            unsigned mask=D2_KEY_F2|D2_KEY_F10|D2_KEY_ENTER|D2_KEY_SPACE|
                          D2_KEY_1|D2_KEY_2|D2_KEY_UP|D2_KEY_DOWN;
            if (!(pressed&mask)) {
                if (((d2_millis()-begin)&0x7fffffffu)<1450) {
                    d2_sleep_ms(20);
                    continue;
                }
                /* Если выбирать нечего, второй таймер после логотипа не нужен */
                if (!slots[selected].status && ((settings&SKIP_MENU) || slots[1-selected].status))
                    pressed=D2_KEY_ENTER;
            }
            logo=0;
        }
        if (focus>=0) {
            if (pressed&(D2_KEY_ESCAPE|D2_KEY_F2|D2_KEY_BACKSPACE)) {
                focus=-1;
            } else if (pressed&D2_KEY_ENTER) {
                if (d2_sys(D2_BIOS_SETTINGS,draft)==0) {
                    focus=-1;
                    settings=draft;
                    selected=preferred(settings);
                } else setup(draft,focus,1);
            } else if (pressed&(D2_KEY_UP|D2_KEY_DOWN|D2_KEY_TAB)) {
                focus=1-focus;
                setup(draft,focus,0);
            } else if (pressed&(D2_KEY_SPACE|D2_KEY_LEFT|D2_KEY_RIGHT)) {
                draft^=focus?SKIP_MENU:HDD_FIRST;
                setup(draft,focus,0);
            }
            if (focus<0) redraw=1;
        } else if (pressed&D2_KEY_F2) {
            state=MANUAL;
            draft=settings;
            focus=0;
            setup(draft,focus,0);
        } else {
            if (pressed&(D2_KEY_1|D2_KEY_2|D2_KEY_UP|D2_KEY_DOWN|D2_KEY_SPACE)) {
                if (pressed&D2_KEY_1) selected=HDD;
                else if (pressed&D2_KEY_2) selected=FDD;
                else if (pressed&(D2_KEY_UP|D2_KEY_DOWN)) selected=1-selected;
                state=MANUAL;
                redraw=1;
            }
            if (pressed&D2_KEY_ENTER) {
                state=boot(selected);
                redraw=1;
            }
        }
        if (focus<0 && redraw) {
            post(selected,state);
            redraw=0;
        }
        d2_sleep_ms(35);
    }
}
