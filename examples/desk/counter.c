/* Отдельная программа для PekOS. Всё взаимодействие с окном проходит через SDK */
#include <desk.h>
#include <stdio.h>

int main(void) {
    unsigned count=0;
    for (;;) {
        desk_view window;
        char text[48];
        desk_begin(&window,"Счётчик",192,84);
        snprintf(text,sizeof(text),"Нажатий   %u",count);
        desk_rect(&window,6,6,180,30,DESK_TEAL);
        desk_label(&window,16,13,text,DESK_LIGHT);
        desk_button(&window,1,6,49,86,"+1");
        desk_button(&window,2,100,49,86,"Сброс");
        if (desk_show(&window)<0) return 1;

        for (;;) {
            desk_event e;
            int rc=desk_poll(&e);
            if (rc<0) return 1;
            if (!rc) { d2_sleep_ms(30); continue; }
            if (e.kind==DESK_KEY && e.value==27) return 0;
            if ((e.kind==DESK_CLICK && e.value==1) || (e.kind==DESK_KEY && e.value==' ')) count++;
            else if (e.kind==DESK_CLICK && e.value==2) count=0;
            else continue;
            break;
        }
    }
}
