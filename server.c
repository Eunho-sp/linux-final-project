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

/*
 * server.c : 사물함 서버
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
 */

/*
 * serve : 자식 프로세스가 클라이언트 한 명을 상대하는 함수
 *
 * connfd : 이 클라이언트와 연결된 소켓 (accept가 돌려준 값)
 */
void serve(int connfd)
{
    int dbfd;
    char req[maxl];

    /*
     * 자식 프로세스마다 lockers.db 를 직접 open 한다.
     * 레코드 잠금(6장)은 프로세스 단위로 걸리기 때문에
     * 자식마다 자기 fd 를 따로 가지고 있어야 한다.
     * 읽기와 쓰기를 다 하므로 O_RDWR (4장 dbupdate.c).
     */
    dbfd = open(db,O_RDWR);
    if(dbfd==-1)
    {
        perror(db);
        close(connfd);
        exit(2);
    }

    printf("[서버] 클라이언트 접속 (담당 프로세스 %d)\n",getpid());

    while(1)
    {
        /*
         * 클라이언트가 보낸 요청 종류를 읽는다.
         * recvm 가 0 을 돌려주면 읽기에 실패한 것이다.
         * 클라이언트가 Ctrl-C 등으로 끊긴 경우이므로 반복문을 나간다.
         */
        if(recvm(connfd,req)==0)
        {
            break;
        }

        /*
         * 요청 종류에 따라 해당 기능 함수를 부른다. (요청 분기)
         * 기능을 추가하면 여기에 else if 한 줄을 추가한다.
         */
        if(strcmp(req,rlist)==0)
        {
            listserver(connfd,dbfd);
        }
        else if(strcmp(req,rassign)==0)
        {
            assignserver(connfd,dbfd);
        }
        else if(strcmp(req,ropen)==0)
        {
            openserver(connfd,dbfd);
        }
        else if(strcmp(req,rsave)==0)
        {
            saveserver(connfd,dbfd);
        }
        else if(strcmp(req,rclose)==0)
        {
            closeserver(connfd,dbfd);
        }
        else if(strcmp(req,rquit)==0)
        {
            break;
        }
    }

    printf("[서버] 클라이언트 종료 (담당 프로세스 %d)\n",getpid());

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
     * lockers.db 가 없으면 빈 사물함을 채워서 만든다. (common.c)
     * 이미 있으면 그대로 둔다. 그래서 서버를 껐다 켜도 내용이 남는다.
     */
    if(initdb()==-1)
    {
        perror(db);
        exit(1);
    }

    /* 1. 소켓을 만든다. 같은 컴퓨터 안에서 통신하므로 유닉스 소켓(AF_UNIX) */
    listenfd = socket(AF_UNIX,SOCK_STREAM,proto);

    /* 2. 소켓에 붙일 이름(주소)을 채운다. 유닉스 소켓은 파일 이름이 주소다 */
    serveraddr.sun_family = AF_UNIX;
    strcpy(serveraddr.sun_path,sock);

    /*
     * 3. 전에 실행했을 때 남은 소켓 파일을 지운다.
     *    안 지우면 같은 이름이 이미 있어서 bind 가 실패한다.
     */
    unlink(sock);

    /* 4. 소켓에 이름을 붙인다 */
    if(bind(listenfd,(struct sockaddr *)&serveraddr,sizeof(serveraddr))==-1)
    {
        perror("bind");
        exit(1);
    }

    /* 5. 연결 요청을 쌓아 둘 대기 큐를 만든다. 길이는 강의자료와 같이 5 */
    listen(listenfd,5);

    printf("[서버] 사물함 서버 시작\n");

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
