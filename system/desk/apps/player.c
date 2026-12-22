/* Читаем WAV порциями. Длительность записи не влияет на объём памяти проигрывателя */
#include <desk.h>
#include <pek_app.h>
#include <stdlib.h>

enum { LINE=256, FS_IO=-5, FS_MISSING=-2, FS_INVALID=-22 };
static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
static int clamp(int x,int a,int b) { return min(b,max(x,a)); }
static int dirty=1,owned;
static const char *notice;

static void message(const char *text) {
    notice=text;
    dirty=1;
}
static void error_box(int code) {
    message(code==-12?"Не хватает ОЗУ, выделенной плееру":code==FS_MISSING?"Запись не найдена":"Ошибка чтения");
}


typedef struct {
    FILE *file;
    int offset,rate,channels,bits,step,frames;
    int position,buffered,playing,progress;
    char name[LINE];
    short samples[4096*2];
} Track;

static Track *track;
enum { QUEUE=32 };
static char playlist[QUEUE][LINE];
static int available,count,playing,first,repeat,gain=100,dragging,preview,resume;
static void select_track(int index);

static unsigned word(const unsigned char *p) { return p[0]+256u*p[1]; }
static unsigned number(const unsigned char *p) { return word(p)+65536u*word(p+2); }

static int parse(Track *t) {
    unsigned char head[16];
    FILE *f=t->file;
    if (fseek(f,0,SEEK_END)) return FS_IO;
    long len=ftell(f);
    if (len<44 || len>134217728 || fseek(f,0,SEEK_SET) || fread(head,1,12,f)!=12 ||
        memcmp(head,"RIFF",4) || memcmp(head+8,"WAVE",4)) return FS_INVALID;
    unsigned end=number(head+4);
    if (end>(unsigned)len-8) return FS_INVALID;
    end+=8;
    for (unsigned pos=12,i=0;pos+8<=end && i<256;i++) {
        if (fseek(f,pos,SEEK_SET) || fread(head,1,8,f)!=8) return FS_IO;
        pos+=8;
        unsigned n=number(head+4);
        if (n>end-pos) return FS_INVALID;
        if (!memcmp(head,"fmt ",4)) {
            if (n<16 || fread(head,1,16,f)!=16 || word(head)!=1) return FS_INVALID;
            t->channels=word(head+2);
            t->rate=number(head+4);
            t->bits=word(head+14);
            t->step=word(head+12);
            if ((t->channels!=1 && t->channels!=2) || (t->bits!=8 && t->bits!=16) ||
                t->rate<4000 || t->rate>48000 || t->step!=t->channels*t->bits/8) return FS_INVALID;
        } else if (!memcmp(head,"data",4) && t->step && n>=(unsigned)t->step) {
            t->frames=n/t->step;
            t->offset=pos;
            return 0;
        }
        pos+=n+(n&1);
    }
    return FS_INVALID;
}

static int position(void) {
    if (!track) return 0;
    int queued=track->playing?max(0,d2_pcm_pending()):0;
    return max(0,track->position-queued);
}

static void release(void) {
    if (owned) d2_audio_release();
    owned=0;
}

static void seek_to(int frame,int play) {
    Track *t=track;
    if (owned) d2_pcm_close();
    if (play && !owned) {
        int caps=d2_audio_acquire();
        if (caps<0 || !(caps&D2_AUDIO_STREAM)) {
            if (caps>=0) d2_audio_release();
            message(caps==-16?"Звуковая карта занята":"Нет звукового выхода PCM");
            play=0;
        } else {
            owned=1;
            notice=NULL;
        }
    }
    if (!play) release();
    t->position=clamp(frame,0,t->frames);
    t->buffered=0;
    t->playing=play;
    if (fseek(t->file,t->offset+t->position*t->step,SEEK_SET)) {
        t->playing=0;
        release();
        error_box(FS_IO);
    }
    dirty=1;
}

static void stop_playback(void) {
    if (track && track->playing) seek_to(position(),0);
}

static void clear_track(void) {
    dragging=0;
    if (!track) return;
    if (owned) d2_pcm_close();
    release();
    fclose(track->file);
    free(track);
    track=NULL;
}

static int fill(Track *t) {
    int n=min(min(t->frames-t->position,t->rate/4),4096);
    unsigned char *raw=(unsigned char *)t->samples;
    if (fread(raw,t->step,n,t->file)!=(unsigned)n) return FS_IO;
    if (t->step!=4) {
        for (int i=n-1;i>=0;i--) {
            unsigned char *p=raw+i*t->step;
            short l=t->bits==8?(p[0]-128)*256:(short)word(p);
            short r=t->channels==1?l:t->bits==8?(p[1]-128)*256:(short)word(p+2);
            t->samples[2*i]=l;
            t->samples[2*i+1]=r;
        }
    }
    if (gain!=100) for (int i=0;i<2*n;i++) t->samples[i]=t->samples[i]*gain/100;
    t->buffered=n;
    return 0;
}

static void pump(void) {
    Track *t=track;
    if (!t || !t->playing) return;
    int pending=d2_pcm_pending();
    if (pending<0) {
        seek_to(t->position,0);
        message("Звуковой выход отключён");
        return;
    }
    int at=max(0,t->position-pending);
    if (at==t->frames) {
        if (playing+1<count) select_track(playing+1);
        else if (repeat && count>1) select_track(0);
        else seek_to(0,repeat);
        return;
    }
    int units=at/(t->rate/5);
    if (t->progress!=units) { t->progress=units; dirty=1; }
    if (t->position==t->frames || t->position-at>t->rate/6) return;
    if (!t->buffered && fill(t)) {
        clear_track();
        error_box(FS_IO);
        return;
    }
    int sent=d2_pcm_write(t->rate,t->samples,t->buffered);
    if (sent<0) { clear_track(); message("Нет звукового выхода PCM"); return; }
    if (sent>0) {
        t->position+=sent;
        t->buffered-=sent;
        if (t->buffered) memmove(t->samples,t->samples+sent*2,t->buffered*4);
    }
}

static int prepare(const char *name,int play) {
    int caps=d2_audio_caps();
    available=caps>0 && (caps&D2_AUDIO_STREAM);
    if (!available) { message("Для воспроизведения нужна звуковая карта"); return 0; }
    Track *next=calloc(1,sizeof(Track));
    if (!next) { error_box(-12); return 0; }
    strcpy(next->name,name);
    next->file=fopen(name,"rb");
    int rc=next->file?parse(next):FS_MISSING;
    if (rc) {
        if (next->file) fclose(next->file);
        free(next);
        if (rc==FS_INVALID) message("Нужен WAV с PCM 8 или 16 бит, 4-48 кГц");
        else error_box(rc);
        return 0;
    }
    clear_track();
    track=next;
    notice=NULL;
    seek_to(0,play);
    return 1;
}

static void select_track(int index) {
    if (!count) return;
    index=(index+count)%count;
    if (!prepare(playlist[index],1)) { stop_playback(); return; }
    playing=index;
    first=clamp(index-1,0,max(0,count-3));
}

static void remove_track(int index) {
    if (index<0 || index>=count) return;
    int play=track && track->playing;
    count--;
    if (index<count) memmove(playlist[index],playlist[index+1],(count-index)*LINE);
    first=min(first,max(0,count-3));
    notice=NULL;
    if (playing>index) playing--;
    else if (playing==index) {
        clear_track();
        playing=count?min(index,count-1):0;
        if (count) prepare(playlist[playing],play);
    }
    dirty=1;
}

static void play_file(const char *name) {
    if (!*name || !prepare(name,1)) return;
    count=1;
    first=playing=0;
    strcpy(playlist[0],name);
    pump();
}

static void append(const char *name) {
    if (!count) { play_file(name); return; }
    if (count==QUEUE) { message("В списке уже 32 записи"); return; }
    const char *ext=strrchr(name,'.');
    if (!ext || strcasecmp(ext,".wav")) { message("Выберите файл WAV"); return; }
    strcpy(playlist[count++],name);
    first=max(0,count-3);
    dirty=1;
}

static void add(void) {
    char name[LINE];
    if (desk_ask(DESK_OPEN,"Добавить WAV",track?track->name:"C:/home/",name)==1) append(name);
    dirty=1;
}

static void toggle(void) {
    if (!count) add();
    else if (!track) select_track(playing);
    else if (track->playing) stop_playback();
    else seek_to(track->position,1);
}

static void volume(int value) {
    int next=clamp(value,0,100);
    if (next==gain) return;
    gain=next;
    if (track && track->playing) seek_to(position(),1);
    dirty=1;
}

enum { BACK=1, PLAY, NEXT, LOOP, ADD, ROW=10, DROP=20 };

static int show(void) {
    desk_view v;
    desk_begin(&v,"Проигрыватель",378,215);
    v.features=DESK_ON_CLOSE|DESK_TRACK|DESK_ON_FOCUS;
    desk_rect(&v,6,7,366,88,DESK_PAPER);
    if (!count) desk_label(&v,21,42,available?"Нет записей":"Нет звуковой карты",DESK_SLATE);
    for (int i=0;i<3 && first+i<count;i++) {
        int row=12+i*25,n=first+i;
        desk_control(&v,DESK_MENU,ROW+i,11,row,328,pek_leaf(playlist[n]),n==playing);
        desk_control(&v,DESK_MENU,DROP+i,340,row,22,"×",0);
    }
    if (count>3) desk_rect(&v,368,11+63*first/(count-3),3,18,DESK_SLATE);
    Track *t=track;
    int frame=dragging==2?preview:position(),sec=t?frame/t->rate:0,total=t?(t->frames+t->rate-1)/t->rate:0;
    char s[60];
    snprintf(s,sizeof(s),"%02d:%02d / %02d:%02d",sec/60,sec%60,total/60,total%60);
    desk_label(&v,255,104,s,DESK_INK);
    desk_rect(&v,11,108,233,7,DESK_FAINT);
    if (t) {
        int at=(int)((double)frame*233/t->frames);
        if (at) desk_rect(&v,11,108,at,7,DESK_TEAL);
        desk_rect(&v,9+at,105,5,13,DESK_INK);
    }
    desk_button(&v,BACK,9,134,33,"←");
    desk_control(&v,DESK_BUTTON,PLAY,48,134,78,t && t->playing?"Пауза":"Играть",t && t->playing);
    desk_button(&v,NEXT,132,134,33,"→");
    desk_control(&v,DESK_BUTTON,LOOP,173,134,85,"Повтор",repeat);
    desk_button(&v,ADD,264,134,104,"Добавить");
    if (notice) desk_label(&v,12,177,notice,DESK_RED);
    else {
        desk_label(&v,12,177,"Громкость",DESK_SLATE);
        desk_rect(&v,96,182,214,6,DESK_FAINT);
        if (gain) desk_rect(&v,96,182,214*gain/100,6,DESK_TEAL);
        desk_rect(&v,94+214*gain/100,178,5,14,DESK_INK);
        snprintf(s,sizeof(s),"%d%%",gain);
        desk_label(&v,326,177,s,DESK_INK);
    }
    return desk_show(&v);
}

static int saved_gain,saved_repeat;

static void preferences(int save) {
    char path[LINE],s[64];
    if (save && saved_gain==gain && saved_repeat==repeat) return;
    if (pek_profile(path,"player","player.ini",save)) return;
    FILE *f=fopen(path,save?"w":"r");
    if (f) {
        if (save) fprintf(f,"volume=%d\nrepeat=%d\n",gain,repeat);
        else while (fgets(s,sizeof(s),f)) {
            if (!strncmp(s,"volume=",7)) gain=clamp(atoi(s+7),0,100);
            if (!strncmp(s,"repeat=",7)) repeat=!!atoi(s+7);
        }
        fclose(f);
    }
    saved_gain=gain;
    saved_repeat=repeat;
}

static void scrub(int x) {
    preview=(int)((double)clamp(x-11,0,233)*(track->frames-1)/233);
}

static void end_drag(void) {
    if (dragging==2 && track) seek_to(preview,resume);
    dragging=0;
}

static void input(desk_event *e) {
    int a=e->value;
    dirty=1;
    if (e->kind==DESK_KEY) {
        end_drag();
        if (a==15) add();
        else if (a==D2_DELETE) remove_track(playing);
        else if (a==32 || a==13) toggle();
        else if (d2_command_key(a)=='r') repeat=!repeat;
        else if (a=='+' || a=='-') volume(gain+(a=='+'?5:-5));
        else if (a==D2_UP_ARROW || a==D2_DOWN_ARROW) select_track(playing+(a==D2_UP_ARROW?-1:1));
        else if (track && (a==D2_LEFT_ARROW || a==D2_RIGHT_ARROW))
            seek_to(position()+(a==D2_LEFT_ARROW?-5:5)*track->rate,track->playing);
    } else if (e->kind==DESK_WHEEL) first=clamp(first-a,0,max(0,count-3));
    else if (e->kind==DESK_CLICK || e->kind==DESK_DOUBLE) {
        end_drag();
        if (a==BACK) select_track(playing-1);
        else if (a==PLAY) toggle();
        else if (a==NEXT) select_track(playing+1);
        else if (a==LOOP) repeat=!repeat;
        else if (a==ADD) add();
        else if (a>=DROP) { if (e->kind==DESK_CLICK) remove_track(first+a-DROP); }
        else if (a>=ROW && first+a-ROW<count) select_track(first+a-ROW);
        else if (track && e->y>=102 && e->y<121 && e->x>=9 && e->x<247) {
            resume=track->playing;
            stop_playback();
            dragging=2;
            scrub(e->x);
        } else if (e->y>=175 && e->y<197 && e->x>=90 && e->x<316) {
            dragging=1;
            volume((e->x-96)*100/214);
        }
    } else if (e->kind==DESK_DRAG && dragging==1) volume((e->x-96)*100/214);
    else if (e->kind==DESK_DRAG && dragging==2) scrub(e->x);
    else if (e->kind==DESK_RELEASE || (e->kind==DESK_FOCUS && !a)) end_drag();
}

int main(void) {
    char name[LINE];
    preferences(0);
    int caps=d2_audio_caps();
    available=caps>0 && (caps&D2_AUDIO_STREAM);
    if (pek_argument(name)>0) play_file(name);
    for (;;) {
        pump();
        if (dirty && show()<0) return 1;
        dirty=0;
        desk_event e;
        int n=desk_poll(&e);
        if (n<0) return 1;
        if (!n) { d2_sleep_ms(track && track->playing?16:30); continue; }
        do {
            if (e.kind==DESK_CLOSE || (e.kind==DESK_KEY && e.value==27)) {
                clear_track();
                preferences(1);
                return 0;
            }
            input(&e);
        } while (desk_poll(&e)>0);
    }
}
