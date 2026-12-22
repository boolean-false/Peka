#ifndef DESK_UI_H
#define DESK_UI_H

#include "../os/system.h"
#include <d2_app.h>
#include "desk_art.h"

enum { ARROW, IBEAM, DIAGONAL, CROSS, MOVE, POINTER_COUNT };
enum { WINDOWS=10, MAX_W=1024, MAX_H=640 };
extern int W,H,pointer_speed;
#define BAR (H-29)
void set_screen(int width,int height,int speed);
enum { FILES, TERM, SETTINGS, APPS, JOBS, CLIENT, ABOUT, LOGOUT, POWER, PIN1, PIN2 };
enum { OPEN, DRAW, PRESS, DOUBLE, KEY, WHEEL, TICK, CLOSE, RESIZE, TRACK, RELEASE, FOCUS };
enum {
    INK=1, LIGHT=2, FACE=3, CANVAS=4, EDGE=5, SHADE=6, SLATE=7, NAVY=8, SELECT=9,
    TINT=10, FAINT=11, MINT_INK=12, TRAY=13, SEA=14, SHADOW=15, ACCENT=23, NIGHT=26,
    CAPTION=28, TERM_SOFT=29, TERM_INK=30, BORDER=41, RIM=45
};
extern int theme;
void apply_theme(int index);
void load_coast(int mode);
void coast(void);
void tile(int x,int y,int w,int h,int color,int radius);
void panel(int x,int y,int w,int h,int color);
void logo(int x,int y,int scale,int ink,int sun,int phase);
void logotype(int x,int y,int scale,int ink);
void gull(int x,int y);
void heading(int x,int y,int w,const char *title);
void splash(void);

typedef struct {
    int used,type,icon,x,y,w,h,hidden,maximized,by_rule;
    int x0,y0,w0,h0;
    char title[80];
    char key[FS_NAMES];
    int pid,hot;
    void *state;
} Window;

typedef struct {
    char value[LINE];
    int at,selected;
} Field;

static inline int min(int a,int b) { return a<b?a:b; }
static inline int max(int a,int b) { return a>b?a:b; }
static inline int clamp(int x,int a,int b) { return min(max(x,a),b); }
static inline int inside(int x,int y,int u,int v,int w,int h) {
    return x>=u && x<u+w && y>=v && y<v+h;
}

void clip(int x,int y,int w,int h);
void rect(int x,int y,int w,int h,int color);
void box(int x,int y,int w,int h,int color,int edge);
void line(int x,int y,int x1,int y1,int color);
void bevel(int x,int y,int w,int h,int bg,int down);
void icon(int x,int y,int id,int small);
void bitmap(int x,int y,int w,int h,const unsigned char *data,int cols,int rows);
void terminal_palette(void);
void draw_cells(int x,int y,const d2_cell *cells,int width);
void mono(int x,int y,const char *s,int color,int width,int bold);
int text_width(const char *s);
void label(int x,int y,const char *s,int color,int width,int bold);
void middle(int x,int y,const char *s,int color,int width);
void button(int x,int y,int w,const char *s,int down);
void frame(Window *win,int active);
int flip(void);
void input_set(Field *f,const char *value);
int input_key(Field *f,int key);
void input_draw(Field *f,int x,int y,int w,int fg,int bg);
int byte_at(const char *s,int col);

extern int dirty,system_drive;
extern unsigned now;
extern Window windows[WINDOWS];
Window *front(void);
Window *window_at(int x,int y);
extern unsigned modifiers;
Window *find_window(int type);
Window *open_window(int type);
Window *new_window(int type);
void activate(Window *win);
void close_window(Window *win);
void request_close(Window *win);
void choose_action(const char *title,const char *one,const char *two,const char *three,void (*done)(int));
void message(const char *s);
void confirm(const char *title,const char *ok,void (*done)(const char *));
void query(const char *title,const char *value,void (*done)(const char *));
void choose_program(const char *title,const char *initial,void (*done)(const char *));
void choose_file(const char *title,const char *initial,void (*done)(const char *));
void picker_begin(Field *field);
void picker_end(void);
void picker_draw(int x,int y,Field *field);
void picker_key(Field *field,int key);
int picker_press(Field *field,int x,int y,int twice);
void picker_scroll(int delta);
int picker_result(Field *field,int program);
void desktop_input(void);
void refresh_desktop(void);
void error_box(int code);
void build_document(Window *v,const char *path,int run);
int execute(const char *name,const char *args,int background,int terminal);
int change_dir(const char *name);
void folder_changed(void);
void open_path(const char *path);
void open_program(const char *path);
void open_folder(const char *path);
int path_icon(const char *path,int type);
int has_extension(const char *name,const char *ext);
int shortcuts_draw(int selected);
int shortcut_at(int x,int y);
void shortcut_open(int id);
void shortcuts_changed(void);
void short_name(char *dst,const char *name,int width);
int terminal_prefill(const char *text);
void open_editor(const char *path);
void open_guide(int type);
int join_path(char *dst,const char *folder,const char *file);
int same_file(const char *a,const char *b);
const char *leaf(const char *name);
int app_icon(unsigned id);
int program_icon(const char *path,int fallback,char *title);
void custom_icon(int x,int y,int id,int small);
enum { FIRST_CUSTOM=128 };
int start_app(const char *name,const char *args,int icon);
int client_close(Window *win);
int client_dirty(Window *win);
int client_fits(Window *win,int width);
int client_cursor(Window *win,int x,int y);
int modal(void);
void prompt_client(Window *win,int kind,const char *title,const char *initial,const char *second);
void client_form(Window *win,int action,const char *text,const char *second);
void client_answer(Window *win,const char *text);
int ini_load(const char *path,void (*pair)(const char *,const char *));
int ini_merge(const char *path,const char *const *keys,const char *const *values,int count);
int ini_update(const char *path,const char *key,const char *value);
int handlers(const char *path,char list[][LINE],int capacity);
int remember_handler(const char *path,const char *program);
void load_settings(void);
void draw_background(void);
void invalidate_desktop(void);
int draw_desktop(int selected);
void sound_settings(void);
void ask_password(const char *title,void (*done)(const char *));
void network_settings(void);
int network_visible(void);
void network_tick(void);
void network_icon(int x,int y);
void network_page(Window *v,int op,int a,int b);
void files(Window *win,int op,int a,int b);
extern const char trash[];
const char *plural(int n);
int ensure_dir(const char *path,int final);
int under(const char *path,const char *folder);
int in_trash(const char *path);
int trash_full(void);
void forget_origin(const char *path);
int origin(const char *path,char *out);
int trash_put(const char *path);
int trash_restore(const char *path);
void empty_trash(void);
int move_file(const char *from,const char *to,int replace);
int unique_name(char *target,const char *dest,const char *name,int folder);
int folder_icon(const char *name);
int package_main(const char *path,char *exe);
int package_icon(const char *exe,char *title);
int shortcut_info(int id,char *title);
void shortcut_position(int i,int *x,int *y);
int shortcut_target(int id,char *path);
void drag_icon(int x,int y,int id,int small);
void group_begin(int drag,int cut,unsigned generation);
int group_add(int drag,const char *path,int folder);
void group_place(int x,int y);
void group_paste(int drag,const char *dir,unsigned generation);
int can_paste(void);
int copying(void);
int copy_running(void);
void copy_tick(void);
void copy_draw(void);
void copy_input(int key,int x,int y);
void desktop_context(int x,int y,int id);
void desktop_action(int id,int key);
void desktop_drag(int id,int x,int y);
void program_drag(const char *path,int packaged,int icon,const char *name,int x,int y,int cx,int top);
void drop_input(int x,int y,int pressed);
void drop_draw(void);
int dropping(void);
void cancel_drag(void);
void arrange_icons(void);
void load_layout(void);
void save_layout(void);
void restore_geometry(Window *v,int minw,int minh,int size);
void save_geometry(Window *v);
int icon_cell(const char *name);
void save_cell(const char *name,int cell);
void place_icon(const char *name,int x,int y);
int shortcut_path(int id,char *path);
int create_shortcut(const char *path,const char *name,int x,int y);
void program_properties(const char *path,unsigned flags);
void open_with(const char *path);
int file_dialog(void);
void file_dialog_draw(void);
void file_dialog_input(int key,int x,int y,int twice);
extern int file_menu;
void file_context(Window *v,int x,int y);
void file_menu_draw(void);
void file_menu_input(int key,int x,int y,int press);
void terminal(Window *win,int op,int a,int b);
void settings(Window *win,int op,int a,int b);
void about(Window *v,int op,int a,int b);
void programs(Window *win,int op,int a,int b);
void jobs(Window *win,int op,int a,int b);
void programs_changed(void);
int program_center(Window *v,int op,int a,int b);
void install_package(const char *path);
void draw_package_dialog(Window *v);
void client(Window *win,int op,int a,int b);

#endif
