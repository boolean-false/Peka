#include "quakedef.h"
#include "d2.h"
#include "../keys.h"

static unsigned last, buttons;
static int dx,dy;

void IN_ClearStates(void) { last=buttons=0; dx=dy=0; }
void IN_Init(void) { IN_ClearStates(); }
void IN_Shutdown(void) { IN_ClearStates(); }
void IN_Commands(void) {}

void Sys_SendKeyEvents(void) {
    static const byte keys[]={
        K_UPARROW,K_DOWNARROW,K_LEFTARROW,K_RIGHTARROW,'a','d',K_CTRL,K_SPACE,
        K_SHIFT,K_ENTER,K_ESCAPE,K_TAB,'1','2','3','4','5','6','7','y','n','-','=',
        K_PAUSE,K_ALT,K_BACKSPACE,K_F2,K_F3,K_F6,K_F9,K_F10
    };
    _Static_assert(D2_KEY_F10==(1u<<(sizeof(keys)-1)),"Изменилось число клавиш D2");
    /* Если гость пропустил несколько тиков, дочитываем пары нажатие/отпускание
       за один кадр. Пустая очередь клавиатуры повторяет последнюю маску */
    for (int n=0;n<32;n++) {
        unsigned next=game_keys();
        unsigned changes=next^last;
        if (!changes) break;
        for (int i=0;changes;i++,changes>>=1)
            if (changes&1) Key_Event(keys[i],(next>>i)&1);
        last=next;
    }
    d2_mouse_event m;
    for (int n=0;n<32 && d2_mouse(&m)>0;n++) {
        for (int i=0;i<3;i++)
            if ((buttons^m.buttons)&(1u<<i)) Key_Event(K_MOUSE1+i,(m.buttons>>i)&1);
        buttons=m.buttons;
        dx+=m.x;
        dy+=m.y;
        if (m.wheel) Cbuf_AddText(m.wheel>0?"impulse 10\n":"impulse 12\n");
    }
}

void IN_Move(usercmd_t *cmd) {
    if (key_dest==key_game) {
        float x=dx*sensitivity.value, y=dy*sensitivity.value;
        if (in_strafe.state&1) cmd->sidemove+=m_side.value*x;
        else cl.viewangles[YAW]-=m_yaw.value*x;
        if (dy) V_StopPitchDrift();
        float pitch=cl.viewangles[PITCH]+m_pitch.value*y;
        cl.viewangles[PITCH]=pitch>80?80:pitch< -70?-70:pitch;
    }
    dx=dy=0;
}
