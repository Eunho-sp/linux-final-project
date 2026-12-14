#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/*
 * list.c : 사물함 정보 조회 (담당: A)
 *
 * 서버 쪽 함수(serverlist)와 클라이언트 쪽 함수(clientlist)가 같이 있다.
 *
 * 주고받는 순서
 *   클라이언트 -> 서버 : REQLIST
 *   서버 -> 클라이언트 : RESOK
 *                        "1번 사물함 : 빈 칸"
 *                        "2번 사물함 (일반충전) : 사용 중, 충전 62%"
 *                        ...                    (사물함마다 한 줄)
 *                        RESEND                 (끝 표시)
 *
 * 연결을 끊지 않고 계속 쓰기 때문에, 클라이언트는 어디까지가
 * 조회 결과인지 알 수 없다. 그래서 마지막에 끝 표시를 보낸다.
 *
 * 반환값은 두 함수 모두 0 정상, -1 통신 실패(상대가 끊김)다.
 */

/*
 * serverlist : 서버 쪽. 모든 사물함의 상태를 한 줄씩 보낸다.
 *
 * connfd : 클라이언트와 연결된 소켓
 * dbfd   : lockers.db 를 open 한 fd
 * opened : 이 클라이언트가 열어 둔 사물함 번호가 들어 있는 변수의 주소
 */
int serverlist(int connfd,int dbfd,int *opened)
{
    int cnt;
    char msg[MSGLEN];
    struct locker rec;

    /*
     * 사물함을 열어 둔 상태에서는 조회를 받지 않는다.
     * 조회는 칸마다 잠금을 걸었다가 푸는데, 내가 열어 둔 칸에
     * 그렇게 하면 열어 둔 잠금까지 같이 풀려 버리기 때문이다.
     */
    if(*opened!=0)
    {
        return sendmessage(connfd,RESALREADYOPEN);
    }

    /* 결과 코드를 먼저 보낸다 */
    if(sendmessage(connfd,RESOK)==-1)
    {
        return -1;
    }

    /* 사물함이 몇 칸인지 구한다. (파일 크기 / 레코드 크기) */
    cnt = lockercount(dbfd);

    for(int i=1;i<=cnt;i++)
    {
        /*
         * i번 칸에 쓰기 잠금을 시도한다.
         * 실패(-1)했다는 건 다른 사용자가 그 칸을 열어 두고 있다는 뜻이다.
         * (물건을 넣거나 찾는 중, 또는 방금 그 칸을 골라 비밀번호를 정하는 중)
         * 기다리지 않고 바로 "사용 중" 이라고 표시한다.
         * 잠금을 못 얻은 칸은 레코드를 읽지 않으므로 충전 종류는 표시하지 않는다.
         */
        if(locklocker(dbfd,i)==-1)
        {
            sprintf(msg,"%d번 사물함 : 사용 중 ",i);
        }
        else
        {
            /*
             * 잠금에 성공했으면 레코드를 읽고 바로 잠금을 푼다.
             * 조회할 때마다 파일에서 새로 읽기 때문에
             * 다른 사용자가 방금 바꾼 내용도 바로 보인다.
             */
            readlocker(dbfd,i,&rec);
            unlocklocker(dbfd,i);

            /*
             * 충전 종류(일반충전/급속충전)도 같이 보여 준다.
             * lockertypename 은 레코드의 type 값을 이름 문자열로 바꿔 준다. (common.c)
             * 사물함을 고르기 전에 어느 칸이 급속충전인지 알 수 있게 하기 위해서다.
             */
            if(rec.inuse==0)
            {
                sprintf(msg,"%d번 사물함 (%s) : 빈 칸",i,lockertypename(rec.type));
            }
            else if(strlen(rec.content)==0)
            {
                /*
                 * 주인은 있는데 물건이 없는 칸. 충전할 것이 없다.
                 * 물건 없이 닫으면 반납되므로 보통은 생기지 않는다.
                 * (서버가 강제로 꺼져서 닫기 처리를 못 한 경우에만 남는다)
                 */
                sprintf(msg,"%d번 사물함 (%s) : 사용 중",i,lockertypename(rec.type));
            }
            else if(rec.charge>=CHARGEMAX)
            {
                sprintf(msg,"%d번 사물함 (%s) : 사용 중, 충전 완료",i,lockertypename(rec.type));
            }
            else
            {
                /*
                 * 충전율은 충전 프로세스(charge.c)가 1초마다 파일에 올려 쓴다.
                 * 그래서 조회할 때마다 숫자가 올라가 있다. %% 는 % 글자 하나를 찍는다.
                 */
                sprintf(msg,"%d번 사물함 (%s) : 사용 중, 충전 %d%%",i,lockertypename(rec.type),rec.charge);
            }
        }

        if(sendmessage(connfd,msg)==-1)
        {
            return -1;
        }
    }

    /* 여기까지가 조회 결과라고 알려 주는 끝 표시 */
    return sendmessage(connfd,RESEND);
}

/*
 * clientlist : 클라이언트 쪽. 조회를 요청하고 받은 줄을 출력한다.
 *
 * clientfd : 서버와 연결된 소켓
 */
int clientlist(int clientfd)
{
    char msg[MSGLEN];

    /* 요청 종류를 보낸다. 조회는 같이 보낼 값이 없다 */
    if(sendmessage(clientfd,REQLIST)==-1)
    {
        return -1;
    }

    /* 결과 코드를 먼저 받는다. 못 받으면 서버가 꺼진 것이다 */
    if(recvmessage(clientfd,msg,sizeof(msg))==-1)
    {
        return -1;
    }

    if(strcmp(msg,RESOK)!=0)
    {
        printf("사물함을 열어 둔 동안에는 조회할 수 없습니다.\n");

        return 0;
    }

    printf("\n----- 사물함 목록 -----\n");

    /* 끝 표시가 나올 때까지 한 줄씩 받아서 출력한다 */
    while(1)
    {
        if(recvmessage(clientfd,msg,sizeof(msg))==-1)
        {
            return -1;
        }

        if(strcmp(msg,RESEND)==0)
        {
            break;
        }

        printf("%s\n",msg);
    }

    return 0;
}
