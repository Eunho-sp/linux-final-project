#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include "locker.h"

/*
 * charge.c : 배터리 충전 (담당: A)
 *
 * 서버가 시작할 때 "충전 프로세스" 를 하나 만든다. (startcharger)
 * 충전 프로세스는 1초마다 알람으로 깨어나서 사물함을 처음부터 끝까지 한 바퀴 돌며,
 * 물건이 들어 있는 칸의 충전율(charge)을 올려 파일에 쓴다.
 *   일반충전 칸 : 1초에 CHARGENORMAL(1) %
 *   급속충전 칸 : 1초에 CHARGEFAST(2) %
 *   CHARGEMAX(100) % 가 되면 더 올리지 않는다.
 *
 * 충전율이 파일(lockers.db)에 있으므로 어느 클라이언트가 조회하든 같은 값이 보인다.
 *
 * 1초마다 깨어나는 방법 (11장)
 *   signal(SIGALRM,처리함수) 로 알람 시그널의 처리함수를 정하고
 *   alarm(1) 로 1초 뒤에 SIGALRM 이 오게 한 다음
 *   pause() 로 시그널이 올 때까지 잠든다.
 *   처리함수 안에서 alarm(1) 을 다시 걸기 때문에 1초마다 계속 울린다.
 *   (11장 실습 ac_update.c 에서 5초마다 알람을 다시 건 것과 같은 방식이다)
 *
 * 사용한 시스템 호출
 *   fork                  : 9장.  충전 프로세스를 만든다
 *   signal, alarm, pause  : 11장. 1초마다 깨어난다
 *   getpid, getppid       : 8장.  부모(서버)가 살아 있는지 확인한다
 *   open, close           : 4장.  충전 프로세스가 lockers.db 를 직접 연다
 *   exit                  : 8장.  충전 프로세스 종료
 *   lseek, read, write, fcntl 은 common.c 의 함수를 거쳐서 쓴다
 */

/*
 * chargehandler : SIGALRM 처리함수
 *
 * 알람은 한 번 울리면 끝이라서, 다음 1초 뒤에 또 울리도록 다시 건다.
 * 충전하는 일은 여기서 하지 않고, pause() 에서 깨어난 반복문이 한다.
 */
void chargehandler(int signo)
{
    alarm(1);
}

/*
 * needcharge : 이 칸을 충전해야 하면 1, 아니면 0
 *
 * 할당된 칸이고, 물건(내용물)이 들어 있고, 아직 100% 가 아닐 때만 충전한다.
 */
int needcharge(struct locker *rec)
{
    if(rec->inuse==1 && strlen(rec->content)>0 && rec->charge<CHARGEMAX)
    {
        return 1;
    }

    return 0;
}

/*
 * chargeall : 사물함을 한 바퀴 돌면서 충전율을 올린다. (1초에 한 번 불린다)
 *
 * dbfd : 충전 프로세스가 open 한 lockers.db
 */
void chargeall(int dbfd)
{
    int cnt;
    struct locker rec;

    cnt = lockercount(dbfd);

    for(int i=1;i<=cnt;i++)
    {
        /* 먼저 잠금 없이 읽어 본다. 충전할 칸이 아니면 잠글 필요도 없다 */
        if(readlocker(dbfd,i,&rec)==-1)
        {
            continue;
        }
        if(needcharge(&rec)==0)
        {
            continue;
        }

        /*
         * 충전할 칸이면 쓰기 잠금을 시도한다. 기다리지 않는다. (F_SETLK)
         * 실패(-1)했다는 건 사용자가 그 칸을 열어 두었다는 뜻이다.
         * 문이 열려 있는 동안은 충전을 멈추는 것으로 보고 건너뛴다.
         */
        if(locklocker(dbfd,i)==-1)
        {
            continue;
        }

        /*
         * 잠근 다음에 다시 읽는다. (assign.c 와 같은 이유)
         * 위에서 읽은 뒤 잠그기 전 사이에 다른 프로세스가 이 칸을 바꿨을 수 있다.
         */
        readlocker(dbfd,i,&rec);

        if(needcharge(&rec)==1)
        {
            if(rec.type==TYPEFAST)
            {
                rec.charge = rec.charge + CHARGEFAST;
            }
            else
            {
                rec.charge = rec.charge + CHARGENORMAL;
            }

            /* 99% 에서 2 를 더하면 101 이 되므로 100 으로 맞춘다 */
            if(rec.charge>CHARGEMAX)
            {
                rec.charge = CHARGEMAX;
            }

            writelocker(dbfd,i,&rec);
        }

        unlocklocker(dbfd,i);
    }
}

/*
 * startcharger : 충전 프로세스를 만든다. server.c 가 listen 다음에 한 번 부른다.
 *
 * listenfd : 서버의 연결 대기 소켓. 충전 프로세스는 쓰지 않으므로 닫는다.
 * 부모(서버)에서는 성공 0, fork 실패 -1. 자식(충전 프로세스)은 돌아오지 않고 exit 한다.
 */
int startcharger(int listenfd)
{
    int pid;
    int dbfd;
    int serverpid;

    /* fork 하기 전에 서버(부모)의 프로세스 번호를 기억해 둔다. 아래에서 서버가 살아 있는지 볼 때 쓴다 */
    serverpid = getpid();

    pid = fork();
    if(pid==-1)
    {
        return -1;
    }
    if(pid!=0)
    {
        /* 부모(서버) : 바로 돌아가서 클라이언트를 받는다 */
        return 0;
    }

    /* ----- 여기부터 충전 프로세스 ----- */
    close(listenfd);

    /* 레코드 잠금은 프로세스 단위라서 충전 프로세스도 자기 fd 를 따로 연다 */
    dbfd = open(DBFILE,O_RDWR);
    if(dbfd==-1)
    {
        perror(DBFILE);
        exit(1);
    }

    signal(SIGALRM,chargehandler);
    alarm(1);

    while(1)
    {
        /* 알람이 울릴 때까지 잠든다. 울리면 chargehandler 가 실행된 뒤 여기로 돌아온다 */
        pause();

        /*
         * 부모(서버)가 죽으면 이 프로세스의 부모가 다른 프로세스로 바뀐다.
         * 그래서 getppid() 가 처음에 기억해 둔 서버 번호와 다르면 서버가 죽은 것이다.
         * 서버 없이 혼자 남아서 파일을 계속 고치면 안 되므로 끝낸다.
         */
        if(getppid()!=serverpid)
        {
            break;
        }

        chargeall(dbfd);
    }

    close(dbfd);
    exit(0);
}
