/* Изолированная проверка отказа оконного приложения и остановки из списка задач */
#include <desk.h>

int main(void) {
    desk_view v;
    desk_begin(&v,"Проверка окна",216,48);
    v.features=DESK_ON_CLOSE;
    desk_label(&v,8,12,"H   Зависание     !   Сбой",DESK_INK);
    if (desk_show(&v)<0) return 1;
    for (;;) {
        desk_event e;
        int rc=desk_poll(&e);
        if (rc<0) return 1;
        if (!rc) { d2_sleep_ms(30); continue; }
        if (e.kind==DESK_CLOSE) return 0;
        if (e.kind!=DESK_KEY) continue;
        if (e.value=='!') __builtin_trap();
        if (e.value=='h') d2_sleep_ms(60000);
    }
}
