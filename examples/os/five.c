/* Партия 9 на 9. Оба компьютера проверяют очередь хода и результат независимо */
#include "../../system/os/system.h"
#include "../../system/os/netio.h"

enum { N=9 };
static unsigned char board[N*N];
static int x=4,y=4,moves,last=-1,win;

static int play(int square,int player) {
    if ((unsigned)square>=N*N || board[square] || player!=(moves%2+1)) return -71;
    board[last=square]=player;
    moves++;
    static const int dx[]={1,0,1,1},dy[]={0,1,1,-1};
    for (int i=0;i<4;i++) {
        int count=1;
        for (int d=-1;d<=1;d+=2) {
            int u=square%N,v=square/N;
            for (;;) {
                u+=dx[i]*d; v+=dy[i]*d;
                if ((unsigned)u>=N || (unsigned)v>=N || board[v*N+u]!=player) break;
                count++;
            }
        }
        if (count>=5) win=player;
    }
    return 0;
}

static void draw(const char *peer,int mine) {
    char line[48];
    clear(BLACK);
    banner(BLACK,"Пять в ряд");
    at(7,3,"A   B   C   D   E   F   G   H   I",GRAY);
    for (int j=0;j<N;j++) {
        snprintf(line,sizeof(line),"%d",j+1);
        at(3,5+2*j,line,GRAY);
        for (int i=0;i<N;i++) {
            int square=j*N+i;
            int piece=board[square],fg=!piece?GRAY:piece==mine?MINT:YELLOW;
            int bg=(i==x && j==y)?BLUE:BLACK;
            const char *mark=piece==1?" X ":piece==2?" O ":" . ";
            at(6+4*i,5+2*j,mark,ATTR(fg,bg));
            if (square==last) at(8+4*i,5+2*j,"*",ATTR(WHITE,bg));
        }
    }
    at(48,5,"Вы",MINT);
    at(68,5,mine==1?"X":"O",MINT);
    at(48,7,peer,YELLOW);
    at(68,7,mine==1?"O":"X",YELLOW);
    if (win) at(48,11,win==mine?"Вы выиграли":"Соперник выиграл",win==mine?MINT:YELLOW);
    else if (moves==N*N) at(48,11,"Ничья",WHITE);
    else at(48,11,mine==moves%2+1?"Ваш ход":"Ход соперника",WHITE);
    snprintf(line,sizeof(line),"Поле 9 x 9    Ходов %d",moves);
    at(48,13,line,GRAY);
    if (last>=0) {
        snprintf(line,sizeof(line),"* Последний ход  %c%d",'A'+last%N,last/N+1);
        at(48,15,line,GRAY);
    }
    area(3,22,74,1,0x2500,GRAY);
    at(3,23,"Стрелки   Выбор     Enter   Ход                              Esc   Выход",GRAY);
    present(-1,-1);
}

static int five(int fd,const char *peer,int hosting) {
    int mine=hosting?1:2,dirty=1;
    for (;;) {
        if (dirty) { draw(peer,mine); dirty=0; }
        if (win || moves==N*N) {
            int k=key();
            if (k==27 || k==13 || k==3) return 0;
            continue;
        }
        int ready=d2_net_wait(fd,D2_NET_IN,d2_key_count()?0:32);
        if (ready<0) return ready;
        if (ready) {
            unsigned char square;
            int rc=net_exact(fd,&square,1,0);
            if (!rc) rc=play(square,3-mine);
            if (rc) return rc;
            dirty=1;
            continue;
        }
        int k=d2_getkey();
        if (k<=0) continue;
        if (k==27 || k==3) return 0;
        if (k==D2_LEFT_ARROW && x>0) x--;
        if (k==D2_RIGHT_ARROW && x+1<N) x++;
        if (k==D2_UP_ARROW && y>0) y--;
        if (k==D2_DOWN_ARROW && y+1<N) y++;
        if ((k==13 || k==32) && mine==moves%2+1 && !board[y*N+x]) {
            unsigned char square=y*N+x;
            int rc=net_exact(fd,&square,1,1);
            if (!rc) rc=play(square,mine);
            if (rc) return rc;
        }
        dirty=1;
    }
}

int main(void) {
    return net_screen("FIVE","Пять в ряд",7412,"D2G1",five);
}
