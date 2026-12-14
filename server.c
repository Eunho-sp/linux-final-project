#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "locker.h"

#define DEFAULT_PROTOCOL 0    /* socket 의 세 번째 인자. 13장 cserver.c 6행과 같다 */

/*
 * server.c : 사물함 서버 (담당: A)
 *
 * 하는 일
 *   1. lockers.db 파일을 준비한다.
 *   2. 유닉스 소켓을 만들고 클라이언트의 연결을 기다린다.
 *   3. 연결이 오면 fork()로 자식 프로세스를 만든다.
 *      자식은 그 클라이언트 한 명만 계속 상대하고,
 *      부모는 다음 클라이언트를 받으러 돌아간다.
 *
 * 강의자료 13장 cserver.c 와 같은 구조다.
 * 다른 점은 자식이 요청을 한 번만 처리하고 끝나는 게 아니라
 * 반복문으로 계속 처리한다는 것 하나다.
 *
 * 공통 함수(common.c)와 기능 함수는 시스템 호출처럼
 * 성공하면 0, 실패하면 -1 을 돌려준다.
 */

/*
 * serve : 자식 프로세스가 클라이언트 한 명을 상대하는 함수
 *
 * connfd : 이 클라이언트와 연결된 소켓 (accept가 돌려준 값)
 */
void serve(int connfd)
{
    int dbfd;
    int opened=0;    /* 이 클라이언트가 지금 열어 둔 사물함 번호. 0 이면 없음 */
    int r;
    char req[MSGLEN];

    /*
     * 자식 프로세스마다 lockers.db 를 직접 open 한다.
     * 레코드 잠금(6장)은 프로세스 단위로 걸리기 때문에
     * 자식마다 자기 fd 를 따로 가지고 있어야 한다.
     * 읽기와 쓰기를 다 하므로 O_RDWR (4장 dbupdate.c).
     */
    dbfd = open(DBFILE,O_RDWR);
    if(dbfd==-1)
    {
        perror(DBFILE);
        close(connfd);
        exit(2);
    }

    printf("[서버] 클라이언트 접속 (담당 프로세스 %d)\n",getpid());

    while(1)
    {
        /*
         * 클라이언트가 보낸 요청 종류를 읽는다.
         * -1 이면 읽기에 실패한 것이다.
         * 클라이언트가 Ctrl-C 등으로 끊긴 경우이므로 반복문을 나간다.
         */
        if(recvmessage(connfd,req,sizeof(req))==-1)
        {
            break;
        }

        /*
         * 요청 종류에 따라 해당 기능 함수를 부른다. (요청 분기)
         * 기능을 추가하면 여기에 else if 한 줄을 추가한다.
         *
         * &opened : 변수의 주소를 넘긴다.
         * 사용 함수와 찾기(열기) 함수가 이 변수에 번호를 적고, 닫기 함수가 0 으로 되돌린다.
         * 조회와 사용은 이 값을 보고 이미 "열어 둔 상태" 면 거절한다.
         */
        r = 0;
        if(strcmp(req,REQLIST)==0)
        {
            r = serverlist(connfd,dbfd,&opened);
        }
        else if(strcmp(req,REQASSIGN)==0)
        {
            r = serverassign(connfd,dbfd,&opened);
        }
        else if(strcmp(req,REQOPEN)==0)
        {
            r = serveropen(connfd,dbfd,&opened);
        }
        else if(strcmp(req,REQSAVE)==0)
        {
            r = serversave(connfd,dbfd,&opened);
        }
        else if(strcmp(req,REQCLOSE)==0)
        {
            r = serverclose(connfd,dbfd,&opened);
        }
        else if(strcmp(req,REQCHANGEPW)==0) { r = serverchangepassword(connfd,dbfd,&opened); }   /* B: 비밀번호 변경 (password.c) */
        else if(strcmp(req,REQQUIT)==0)
        {
            break;
        }

        /* 기능 함수가 -1 을 돌려주면 통신에 실패한 것이므로 끝낸다 */
        if(r==-1)
        {
            break;
        }
    }

    printf("[서버] 클라이언트 종료 (담당 프로세스 %d)\n",getpid());

    /*
     * 사물함을 열어 둔 채로 종료했거나 끊긴 경우 여기서 대신 닫아 준다. (access.c 의 closelocker)
     * 물건을 넣지 않았거나 꺼내 간 칸이면 빈 칸으로 반납된다.
     * 이걸 안 하면, 번호와 비밀번호만 정하고 Ctrl-C 로 나간 칸이
     * 물건도 없이 계속 "사용 중" 으로 남는다.
     * 열어 둔 칸이 없으면(opened 가 0) 아무 일도 하지 않는다.
     */
    closelocker(dbfd,&opened);

    /*
     * 소켓과 파일을 닫는다.
     * 파일을 닫으면 이 프로세스가 걸어 둔 잠금이 전부 풀린다.
     * 그래서 사물함을 열어 둔 채로 끊겨도 잠금이 남지 않는다.
     */
    close(connfd);
    close(dbfd);
}

int main()
{
    int listenfd;
    int connfd;
    socklen_t clientlen;    /* accept 에 넘기는 주소 길이. 강의자료는 int 인데 요즘 gcc 는 경고가 나서 이 타입을 쓴다 */
    struct sockaddr_un serveraddr;
    struct sockaddr_un clientaddr;

    /*
     * 자식 프로세스가 끝났을 때 좀비로 남지 않게 한다.
     * (13장 cserver.c 16행)
     */
    signal(SIGCHLD,SIG_IGN);

    /*
     * 사물함 수를 입력받아 lockers.db 를 준비한다. (lockernum.c)
     * 숫자를 입력하면 그 수만큼 malloc 으로 만들어 파일에 새로 쓴다.
     * 그냥 엔터를 치면 전에 쓰던 파일을 그대로 둔다. 그래서 서버를 껐다 켜도 내용이 남는다.
     */
    if(setlockernum(DBFILE)==-1)
    {
        perror(DBFILE);
        exit(1);
    }

    /*
     * 위에서 파일이 반드시 만들어졌으므로 initdb 는 파일을 새로 만들지 않는다. (common.c)
     * 대신 지난 실행에서 남은 "비밀번호 오류 잠금" 상태를 0 으로 되돌린다.
     * 서버가 30초 잠금 도중에 꺼졌으면 그 칸이 계속 잠긴 채로 남기 때문이다.
     */
    if(initdb(DBFILE,LOCKERCOUNT)==-1)
    {
        perror(DBFILE);
        exit(1);
    }

    /*
     * 비밀번호 자릿수를 입력받는다. (pwlength.c)
     * fork() 하기 전에 정해 두어야 자식 프로세스들이 같은 값을 물려받는다.
     */
    setpwlength();

    /* 1. 소켓을 만든다. 같은 컴퓨터 안에서 통신하므로 유닉스 소켓(AF_UNIX) */
    listenfd = socket(AF_UNIX,SOCK_STREAM,DEFAULT_PROTOCOL);

    /* 2. 소켓에 붙일 이름(주소)을 채운다. 유닉스 소켓은 파일 이름이 주소다 */
    serveraddr.sun_family = AF_UNIX;
    strcpy(serveraddr.sun_path,SOCKETFILE);

    /*
     * 3. 전에 실행했을 때 남은 소켓 파일을 지운다.
     *    안 지우면 같은 이름이 이미 있어서 bind 가 실패한다.
     */
    unlink(SOCKETFILE);

    /* 4. 소켓에 이름을 붙인다 */
    if(bind(listenfd,(struct sockaddr *)&serveraddr,sizeof(serveraddr))==-1)
    {
        perror("bind");
        exit(1);
    }

    /* 5. 연결 요청을 쌓아 둘 대기 큐를 만든다. 길이는 강의자료와 같이 5 */
    listen(listenfd,5);

    /*
     * 충전 프로세스를 만든다. (charge.c)
     * bind 가 성공한 다음에 만들어야 한다.
     * 먼저 만들면 bind 실패로 서버가 꺼졌을 때 충전 프로세스만 혼자 남는다.
     */
    if(startcharger(listenfd)==-1)
    {
        perror("fork");
        exit(1);
    }

    printf("[서버] 사물함 서버 시작 (비밀번호 %d자리로 사용중)\n",getpwlength());

    while(1)
    {
        /*
         * 6. 연결 요청을 수락한다. 요청이 올 때까지 여기서 기다린다.
         *    listenfd 는 계속 연결을 받는 용도로 남고,
         *    이 클라이언트와 실제로 말을 주고받는 소켓은 connfd 로 새로 생긴다.
         */
        clientlen = sizeof(clientaddr);
        connfd = accept(listenfd,(struct sockaddr *)&clientaddr,&clientlen);

        if(fork()==0)
        {
            /* 자식 프로세스 : 이 클라이언트만 상대하고 끝낸다 */
            serve(connfd);
            exit(0);
        }
        else
        {
            /*
             * 부모 프로세스 : connfd 는 자식이 쓰니까 부모는 닫는다.
             * 그리고 반복문 처음으로 돌아가 다음 클라이언트를 기다린다.
             */
            close(connfd);
        }
    }
}
