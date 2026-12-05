#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/*
 * list.c : 사물함 정보 조회
 *
 * 서버 쪽 함수(listserver)와 클라이언트 쪽 함수(listclient)가 같이 있다.
 *
 * 주고받는 순서
 *   클라이언트 -> 서버 : rlist
 *   서버 -> 클라이언트 : ok
 *                        "1번 사물함 : 빈 칸"
 *                        "2번 사물함 : 할당됨"
 *                        ...                    (사물함마다 한 줄)
 *                        end                    (끝 표시)
 *
 * 연결을 끊지 않고 계속 쓰기 때문에, 클라이언트는 어디까지가
 * 조회 결과인지 알 수 없다. 그래서 마지막에 끝 표시를 보낸다.
 */

/*
 * listserver : 서버 쪽. 모든 사물함의 상태를 한 줄씩 보낸다.
 *
 * connfd : 클라이언트와 연결된 소켓
 * dbfd   : lockers.db 를 open 한 fd
 */
void listserver(int connfd,int dbfd)
{
    int cnt;
    char msg[maxl];
    struct locker rec;

    /*
     * 사물함을 열어 둔 상태에서는 조회를 받지 않는다.
     * 조회는 칸마다 잠금을 걸었다가 푸는데, 내가 열어 둔 칸에
     * 그렇게 하면 열어 둔 잠금까지 같이 풀려 버리기 때문이다.
     */
    if(open_id!=0)
    {
        sendm(connfd,deny);

        return;
    }

    /* 결과 코드를 먼저 보낸다 */
    sendm(connfd,ok);

    /* 사물함이 몇 칸인지 구한다. (파일 크기 / 레코드 크기) */
    cnt = lockercount(dbfd);

    for(int i=1;i<=cnt;i++)
    {
        /*
         * i번 칸에 쓰기 잠금을 시도한다.
         * 실패(0)했다는 건 다른 사용자가 그 칸을 열어 두고 있다는 뜻이다.
         * 기다리지 않고 바로 "사용 중" 이라고 표시한다.
         */
        if(lockrec(dbfd,i)==0)
        {
            sprintf(msg,"%d번 사물함 : 사용 중 (다른 사용자가 열어 둠)",i);
        }
        else
        {
            /*
             * 잠금에 성공했으면 레코드를 읽고 바로 잠금을 푼다.
             * 조회할 때마다 파일에서 새로 읽기 때문에
             * 다른 사용자가 방금 바꾼 내용도 바로 보인다.
             */
            readrec(dbfd,i,&rec);
            unlockrec(dbfd,i);

            if(rec.in_use==1)
            {
                sprintf(msg,"%d번 사물함 : 할당됨",i);
            }
            else
            {
                sprintf(msg,"%d번 사물함 : 빈 칸",i);
            }
        }

        sendm(connfd,msg);
    }

    /* 여기까지가 조회 결과라고 알려 주는 끝 표시 */
    sendm(connfd,end);
}

/*
 * listclient : 클라이언트 쪽. 조회를 요청하고 받은 줄을 출력한다.
 *
 * clientfd : 서버와 연결된 소켓
 */
void listclient(int clientfd)
{
    char msg[maxl];

    /* 요청 종류를 보낸다. 조회는 같이 보낼 값이 없다 */
    sendm(clientfd,rlist);

    /* 결과 코드를 먼저 받는다. 못 받으면 서버가 꺼진 것이다 */
    if(recvm(clientfd,msg)==0)
    {
        printf("서버와 연결이 끊겼습니다.\n");
        exit(1);
    }

    if(strcmp(msg,ok)!=0)
    {
        printf("사물함을 열어 둔 동안에는 조회할 수 없습니다.\n");

        return;
    }

    printf("\n----- 사물함 목록 -----\n");

    /* 끝 표시가 나올 때까지 한 줄씩 받아서 출력한다 */
    while(1)
    {
        if(recvm(clientfd,msg)==0)
        {
            printf("서버와 연결이 끊겼습니다.\n");
            exit(1);
        }

        if(strcmp(msg,end)==0)
        {
            break;
        }

        printf("%s\n",msg);
    }
}
