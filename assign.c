#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/*
 * assign.c : 사물함 할당, 비밀번호 지정
 *
 * 서버 쪽 함수(assignserver)와 클라이언트 쪽 함수(assignclient)가 같이 있다.
 *
 * 주고받는 순서
 *   클라이언트 -> 서버 : rassign, 번호, 비밀번호
 *   서버 -> 클라이언트 : 결과 코드 하나
 *       ok     성공
 *       used   이미 할당된 칸
 *       badnum 없는 번호
 *       badpw  비밀번호가 너무 김
 *       deny   사물함을 열어 둔 상태라 거절
 */

/*
 * assignserver : 서버 쪽. 빈 칸이면 할당하고 비밀번호를 저장한다.
 *
 * connfd : 클라이언트와 연결된 소켓
 * dbfd   : lockers.db 를 open 한 fd
 */
void assignserver(int connfd,int dbfd)
{
    int n;
    char num[maxl];
    char pw[maxl];
    struct locker rec;

    /*
     * 클라이언트가 번호, 비밀번호 순서로 보내니까 같은 순서로 받는다.
     * 거절할 경우라도 일단 둘 다 받아야 한다.
     * 안 받고 남겨 두면 다음 요청을 읽을 때 이 값이 요청으로 읽힌다.
     */
    if(recvm(connfd,num)==0)
    {
        return;
    }
    if(recvm(connfd,pw)==0)
    {
        return;
    }

    /* 사물함을 열어 둔 상태에서는 할당을 받지 않는다. (이유는 list.c 와 같다) */
    if(open_id!=0)
    {
        sendm(connfd,deny);

        return;
    }

    /*
     * 번호는 문자열로 오니까 숫자로 바꾼다.
     * 숫자가 아닌 글자가 오면 atoi 는 0 을 돌려주므로 아래 검사에 걸린다.
     */
    n = atoi(num);

    /* 번호가 1 ~ 사물함 수 범위인지 검사한다 */
    if(n<1 || n>lockercount(dbfd))
    {
        sendm(connfd,badnum);

        return;
    }

    /*
     * 비밀번호 길이 검사. 클라이언트도 검사하지만 서버도 한 번 더 한다.
     * 레코드의 password 칸(pwmax)보다 길면 strcpy 할 때 옆 칸을 덮어쓴다.
     */
    if(strlen(pw)>=pwmax)
    {
        sendm(connfd,badpw);

        return;
    }

    /*
     * n번 칸에 쓰기 잠금을 시도한다.
     * 실패(0)했다는 건 다른 사용자가 그 칸을 열어 두고 있다는 뜻이고,
     * 열려 있다는 건 이미 할당된 칸이라는 뜻이다.
     */
    if(lockrec(dbfd,n)==0)
    {
        sendm(connfd,used);

        return;
    }

    /*
     * 잠근 다음에 읽는다. 순서가 중요하다.
     * 읽고 나서 잠그면, 두 사람이 동시에 "빈 칸이네" 하고 읽은 뒤
     * 둘 다 할당해 버릴 수 있다. (6장 "잠금이 필요한 예")
     */
    readrec(dbfd,n,&rec);

    if(rec.in_use==1)
    {
        unlockrec(dbfd,n);
        sendm(connfd,used);

        return;
    }

    /* 빈 칸이 맞으면 레코드를 채워서 파일에 쓴다 */
    rec.id = n;
    rec.in_use = 1;
    strcpy(rec.password,pw);
    strcpy(rec.content,"");

    writerec(dbfd,n,&rec);

    /* 다 썼으니 잠금을 푼다. 이제 다른 사용자의 조회에 "할당됨" 으로 보인다 */
    unlockrec(dbfd,n);

    sendm(connfd,ok);
}

/*
 * assignclient : 클라이언트 쪽. 번호와 비밀번호를 입력받아 할당을 요청한다.
 *
 * clientfd : 서버와 연결된 소켓
 */
void assignclient(int clientfd)
{
    char num[maxl];
    char pw[maxl];
    char res[maxl];

    /*
     * 입력은 요청을 보내기 전에 전부 받아 둔다.
     * 서버가 잠금을 건 채로 사용자의 입력을 기다리는 일이 없게 하기 위해서다.
     *
     * %99s : 최대 99글자까지만 읽는다. 배열 크기(maxl=100)를 넘지 않게 한다.
     */
    printf("할당받을 사물함 번호 : ");
    scanf("%99s",num);

    printf("사용할 비밀번호 (%d자 이하, 공백 없이) : ",pwmax-1);
    scanf("%99s",pw);

    /* 비밀번호가 너무 길면 서버에 보내지 않고 여기서 끝낸다 */
    if(strlen(pw)>=pwmax)
    {
        printf("비밀번호가 너무 깁니다.\n");

        return;
    }

    /* 요청 종류를 먼저 보내고, 값을 하나씩 이어서 보낸다 */
    sendm(clientfd,rassign);
    sendm(clientfd,num);
    sendm(clientfd,pw);

    /* 결과 코드를 받는다. 못 받으면 서버가 꺼진 것이다 */
    if(recvm(clientfd,res)==0)
    {
        printf("서버와 연결이 끊겼습니다.\n");
        exit(1);
    }

    /* 결과 코드에 맞는 안내를 출력한다 */
    if(strcmp(res,ok)==0)
    {
        printf("%s번 사물함이 할당되었습니다.\n",num);
    }
    else if(strcmp(res,used)==0)
    {
        printf("이미 할당된 사물함입니다.\n");
    }
    else if(strcmp(res,badnum)==0)
    {
        printf("없는 사물함 번호입니다.\n");
    }
    else if(strcmp(res,badpw)==0)
    {
        printf("비밀번호가 너무 깁니다.\n");
    }
    else
    {
        printf("사물함을 열어 둔 동안에는 할당받을 수 없습니다.\n");
    }
}
