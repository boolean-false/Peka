#ifndef PEK_WORKSPACE_H
#define PEK_WORKSPACE_H
#include "ui.h"

enum { HELP_KEY, SWITCH_KEY, MENU_KEY, CLOSE_KEY, TERM_KEY, FILES_KEY, LAUNCH_KEY, HOTKEYS };
enum { ICONS_ONLY, SHOW_NETWORK, SHOW_SOUND, SHOW_TIME, PANEL_FLAGS };
enum { PANEL_PAGE=5, KEYS_PAGE, START_PAGE, PAGE_COUNT };
typedef struct {
    char path[LINE],title[56];
    int icon,available;
} Favorite;

typedef struct {
    Favorite pin[2],clock,guide,launch,start[4];
    int key[HOTKEYS],show[PANEL_FLAGS];
} Preferences;

extern Preferences prefs;
void read_preferences(void);
void edit_preferences(void);
int save_preferences(void);
void draw_preferences(int page,int x,int y);
void press_preferences(int page,int x,int y);
int bind_key(int k);
void stop_binding(void);
void run_startup(void);
void read_rules(void);
void apply_rule(Window *v,int minw,int minh,int flexible);
void rule_created(Window *v);
void rule_event(Window *v,int opening);
void run_rules(void);
void load_colors(void);
void refresh_menu(void);
void update_favorites(void);
void refresh_sound(void);
#endif
