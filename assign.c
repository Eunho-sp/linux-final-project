#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/*
 * assign.c : 사물함 할당, 비밀번호 지정 (담당: A)
 *
 * 서버 쪽 함수(serverassign)와 클라이언트 쪽 함수(clientassign)가 같이 있다.
 *
 * 주고받는 순서
 *   클라이언트 -> 서버 : REQASSIGN, 번호, 비밀번호
 *   서버 -> 클라이언트 : 결과 코드 하나
 *       RESOK           성공
 *       RESASSIGNED     이미 할당된 칸
 *       RESBADID        없는 번호
 *       RESBADLENGTH    비밀번호 자릿수가 서버 설정과 다름 (뒤에 맞는 자릿수가 하나 더 온다)
 *       RESALREADYOPEN  사물함을 열어 둔 상태라 거절
 *
 * 반환값은 두 함수 모두 0 정상, -1 통신 실패(상대가 끊김)다.
 */

/*
 * serverassign : 서버 쪽. 빈 칸이면 할당하고 비밀번호를 저장한다.
 *
 * connfd : 클라이언트와 연결된 소켓
 * dbfd   : lockers.db 를 open 한 fd
 * opened : 이 클라이언트가 열어 둔 사물함 번호가 들어 있는 변수의 주소
 */
int serverassign(int connfd,int dbfd,int *opened)
{
    int n;
    char num[MSGLEN];
    char pw[MSGLEN];
    struct locker rec;

    /*
     * 클라이언트가 번호, 비밀번호 순서로 보내니까 같은 순서로 받는다.
     * 거절할 경우라도 일단 둘 다 받아야 한다.
     * 안 받고 남겨 두면 다음 요청을 읽을 때 이 값이 요청으로 읽힌다.
     */
    if(recvmessage(connfd,num,sizeof(num))==-1)
    {
        return -1;
    }
    if(recvmessage(connfd,pw,sizeof(pw))==-1)
    {
        return -1;
    }

    /* 사물함을 열어 둔 상태에서는 할당을 받지 않는다. (이유는 list.c 와 같다) */
    if(*opened!=0)
    {
        return sendmessage(connfd,RESALREADYOPEN);
    }

    /*
     * 번호는 문자열로 오니까 숫자로 바꾼다.
     * 숫자가 아닌 글자가 오면 atoi 는 0 을 돌려주므로 아래 검사에 걸린다.
     */
    n = atoi(num);

    /* 번호가 1 ~ 사물함 수 범위인지 검사한다 */
    if(n<1 || n>lockercount(dbfd))
    {
        return sendmessage(connfd,RESBADID);
    }

    /*
     * 비밀번호 자릿수 검사. (pwlength.c)
     * 서버를 열 때 정한 자릿수와 다르면 거절하고, 몇 자리여야 하는지 이어서 보낸다.
     * 클라이언트는 자릿수를 모르기 때문에 서버가 알려 줘야 한다.
     *
     * 자릿수는 PASSWORDLEN 이하로만 정할 수 있으므로, 이 검사를 통과한 비밀번호는
     * 레코드의 password 칸(PASSWORDLEN 글자 + NULL 문자)에 반드시 들어간다.
     * 검사 없이 긴 비밀번호를 strcpy 하면 옆 칸(content)을 덮어쓴다.
     */
    if(checkpwlength(pw)==-1)
    {
        if(sendmessage(connfd,RESBADLENGTH)==-1)
        {
            return -1;
        }
        sprintf(num,"%d",getpwlength());

        return sendmessage(connfd,num);
    }

    /*
     * n번 칸에 쓰기 잠금을 시도한다.
     * 실패(-1)했다는 건 다른 사용자가 그 칸을 열어 두고 있다는 뜻이고,
     * 열려 있다는 건 이미 할당된 칸이라는 뜻이다.
     */
    if(locklocker(dbfd,n)==-1)
    {
        return sendmessage(connfd,RESASSIGNED);
    }

    /*
     * 잠근 다음에 읽는다. 순서가 중요하다.
     * 읽고 나서 잠그면, 두 사람이 동시에 "빈 칸이네" 하고 읽은 뒤
     * 둘 다 할당해 버릴 수 있다. (6장 "잠금이 필요한 예")
     */
    readlocker(dbfd,n,&rec);

    if(rec.inuse==1)
    {
        unlocklocker(dbfd,n);

        return sendmessage(connfd,RESASSIGNED);
    }

    /* 빈 칸이 맞으면 레코드를 채워서 파일에 쓴다 */
    rec.id = n;
    rec.inuse = 1;
    strcpy(rec.password,pw);
    strcpy(rec.content,"");
    rec.charge = 0;    /* 아직 물건이 없으니 충전율은 0. 물건을 넣을 때(저장) 정해진다 */

    writelocker(dbfd,n,&rec);

    /* 다 썼으니 잠금을 푼다. 이제 다른 사용자의 조회에 "할당됨" 으로 보인다 */
    unlocklocker(dbfd,n);

    return sendmessage(connfd,RESOK);
}

/*
 * clientassign : 클라이언트 쪽. 번호와 비밀번호를 입력받아 할당을 요청한다.
 *
 * clientfd : 서버와 연결된 소켓
 */
int clientassign(int clientfd)
{
    char num[MSGLEN];
    char pw[MSGLEN];
    char res[MSGLEN];

    /*
     * 입력은 요청을 보내기 전에 전부 받아 둔다.
     * 서버가 잠금을 건 채로 사용자의 입력을 기다리는 일이 없게 하기 위해서다.
     * readline 은 한 줄을 읽는다. -1 이면 입력이 끝난 것(Ctrl-D)이다.
     */
    printf("할당받을 사물함 번호 : ");
    if(readline(num,sizeof(num))==-1)
    {
        return -1;
    }

    /*
     * 비밀번호는 두 번 입력받아 둘이 같을 때만 넘어간다. (pwconfirm.c)
     * 오타가 난 비밀번호로 할당되는 것을 막기 위해서다.
     */
    if(confirmpassword(pw,sizeof(pw))==-1)
    {
        return -1;
    }

    /* 비밀번호가 비었거나 너무 길면 서버에 보내지 않고 여기서 끝낸다 */
    if(strlen(pw)==0)
    {
        printf("비밀번호를 입력해야 합니다.\n");

        return 0;
    }
    if(strlen(pw)>PASSWORDLEN)
    {
        printf("비밀번호가 너무 깁니다.\n");

        return 0;
    }

    /* 요청 종류를 먼저 보내고, 값을 하나씩 이어서 보낸다 */
    if(sendmessage(clientfd,REQASSIGN)==-1)
    {
        return -1;
    }
    if(sendmessage(clientfd,num)==-1)
    {
        return -1;
    }
    if(sendmessage(clientfd,pw)==-1)
    {
        return -1;
    }

    /* 결과 코드를 받는다. 못 받으면 서버가 꺼진 것이다 */
    if(recvmessage(clientfd,res,sizeof(res))==-1)
    {
        return -1;
    }

    /* 결과 코드에 맞는 안내를 출력한다 */
    if(strcmp(res,RESOK)==0)
    {
        printf("%s번 사물함이 할당되었습니다.\n",num);
    }
    else if(strcmp(res,RESASSIGNED)==0)
    {
        printf("이미 할당된 사물함입니다.\n");
    }
    else if(strcmp(res,RESBADID)==0)
    {
        printf("없는 사물함 번호입니다.\n");
    }
    else if(strcmp(res,RESBADLENGTH)==0)
    {
        /* 자릿수가 틀리면 서버가 맞는 자릿수를 한 번 더 보낸다. 그걸 받아서 알려 준다 */
        if(recvmessage(clientfd,res,sizeof(res))==-1)
        {
            return -1;
        }
        printf("비밀번호는 %s자리여야 합니다.\n",res);
    }
    else
    {
        printf("사물함을 열어 둔 동안에는 할당받을 수 없습니다.\n");
    }

    return 0;
}
