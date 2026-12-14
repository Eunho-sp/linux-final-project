#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/*
 * assign.c : 사물함 사용 (빈 칸 고르기, 비밀번호 지정) (담당: A)
 *
 * 메뉴의 "2. 사물함 사용" 이다.
 * 서버 쪽 함수(serverassign)와 클라이언트 쪽 함수(clientassign)가 같이 있다.
 *
 * 주고받는 순서
 *   1) 클라이언트 -> 서버 : REQASSIGN, 번호
 *      서버 -> 클라이언트 : 결과 코드
 *          RESOK           쓸 수 있는 칸. 뒤에 비밀번호 자릿수가 하나 더 온다
 *          RESASSIGNED     이미 사용 중인 칸  -> 여기서 끝. 비밀번호는 묻지 않는다
 *          RESBADID        없는 번호          -> 여기서 끝
 *          RESALREADYOPEN  사물함을 열어 둔 상태라 거절 -> 여기서 끝
 *   2) 클라이언트 -> 서버 : 비밀번호          (1 에서 RESOK 를 받았을 때만)
 *      서버 -> 클라이언트 : 결과 코드
 *          RESOK           성공. 사물함이 열린 상태가 된다
 *          RESCANCELED     취소. 비밀번호 대신 빈 문자열이 왔다 (사용자가 엔터만 침)
 *          RESBADLENGTH    자릿수가 다름 (뒤에 맞는 자릿수가 하나 더 온다)
 *
 * 번호를 먼저 보내서 검사받는 이유
 *   번호와 비밀번호를 다 입력받은 뒤에 보내면, 이미 사용 중인 칸이어도
 *   비밀번호까지 다 치고 나서야 거절당한다. 그래서 번호부터 확인한다.
 *
 * 잠금
 *   서버는 1 에서 그 칸에 잠금을 걸고, 풀지 않은 채로 비밀번호를 기다린다.
 *   그 사이에 다른 사용자가 같은 번호를 고르면 잠금에 실패해서 바로 거절된다.
 *   성공한 뒤에도 잠금을 풀지 않는다. 그대로 "열린 상태" 가 되어
 *   물건을 넣고 닫을 때(access.c 의 닫기) 풀린다.
 *   클라이언트는 비밀번호 -> 물건 넣기 -> 닫기를 묻지 않고 이어서 한다.
 *   그래서 번호를 고른 순간부터 닫힐 때까지 잠금 하나가 계속 걸려 있다.
 *
 * 반환값은 두 함수 모두 0 정상, -1 통신 실패(상대가 끊김)다.
 */

/*
 * serverassign : 서버 쪽. 빈 칸이면 잠그고, 비밀번호를 받아 저장한 뒤 열린 상태로 만든다.
 *
 * connfd : 클라이언트와 연결된 소켓
 * dbfd   : lockers.db 를 open 한 fd
 * opened : 이 클라이언트가 열어 둔 사물함 번호가 들어 있는 변수의 주소
 */
int serverassign(int connfd,int dbfd,int *opened)
{
    int n;
    char num[MSGLEN];
    char len[MSGLEN];    /* 비밀번호 자릿수를 문자열로 바꿔 담는다 */
    char pw[MSGLEN];
    struct locker rec;

    /* 번호만 먼저 받는다. 비밀번호는 이 칸을 쓸 수 있다고 답한 뒤에 온다 */
    if(recvmessage(connfd,num,sizeof(num))==-1)
    {
        return -1;
    }

    /* 사물함을 열어 둔 상태에서는 받지 않는다. (이유는 list.c 와 같다) */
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
     * n번 칸에 쓰기 잠금을 시도한다. 기다리지 않는다. (6장 F_SETLK)
     * 실패(-1)했다는 건 다른 사용자가 그 칸을 잠그고 있다는 뜻이다.
     * 물건을 넣거나 찾는 중이거나, 방금 같은 번호를 골라서 비밀번호를 입력하는 중이다.
     * 어느 쪽이든 이 사용자는 쓸 수 없으므로 바로 "사용 중" 으로 답한다.
     */
    if(locklocker(dbfd,n)==-1)
    {
        return sendmessage(connfd,RESASSIGNED);
    }

    /*
     * 잠근 다음에 읽는다. 순서가 중요하다.
     * 읽고 나서 잠그면, 두 사람이 동시에 "빈 칸이네" 하고 읽은 뒤
     * 둘 다 써 버릴 수 있다. (6장 "잠금이 필요한 예")
     */
    readlocker(dbfd,n,&rec);

    /* 잠금은 얻었지만 이미 주인이 있는 칸이다. (주인이 지금 열어 두지 않았을 뿐) */
    if(rec.inuse==1)
    {
        unlocklocker(dbfd,n);

        return sendmessage(connfd,RESASSIGNED);
    }

    /*
     * 쓸 수 있는 칸이다. RESOK 에 이어서 비밀번호 자릿수를 보낸다. (pwlength.c)
     * 클라이언트는 자릿수를 모르기 때문에 서버가 알려 줘야 한다.
     * 클라이언트는 이 자릿수에 맞는 비밀번호가 입력될 때까지 다시 묻는다. (pwconfirm.c)
     */
    if(sendmessage(connfd,RESOK)==-1)
    {
        return -1;
    }
    sprintf(len,"%d",getpwlength());
    if(sendmessage(connfd,len)==-1)
    {
        return -1;
    }

    /*
     * 잠금을 쥔 채로 비밀번호를 기다린다.
     * 사용자가 입력하는 동안 이 칸은 다른 사용자에게 "사용 중" 으로 보인다.
     *
     * 여기서 -1 이면 클라이언트가 비밀번호를 치다가 끊긴 것이다.
     * 아직 파일에 아무것도 쓰지 않았으므로 이 칸은 빈 칸 그대로다.
     * 잠금은 이 프로세스가 끝나면서 파일을 닫을 때 저절로 풀린다.
     */
    if(recvmessage(connfd,pw,sizeof(pw))==-1)
    {
        return -1;
    }

    /*
     * 빈 문자열이 왔으면 사용자가 비밀번호 입력에서 엔터만 쳐서 취소한 것이다.
     * 파일에는 아직 아무것도 쓰지 않았으므로 잠금만 풀면 이 칸은 빈 칸 그대로다.
     */
    if(strlen(pw)==0)
    {
        unlocklocker(dbfd,n);

        return sendmessage(connfd,RESCANCELED);
    }

    /*
     * 비밀번호 자릿수 검사. (pwlength.c)
     * 클라이언트가 이미 맞춰서 보내지만 서버에서도 한 번 더 본다.
     * 자릿수는 PASSWORDLEN 이하로만 정할 수 있으므로, 이 검사를 통과한 비밀번호는
     * 레코드의 password 칸(PASSWORDLEN 글자 + NULL 문자)에 반드시 들어간다.
     * 검사 없이 긴 비밀번호를 strcpy 하면 옆 칸(content)을 덮어쓴다.
     */
    if(checkpwlength(pw)==-1)
    {
        unlocklocker(dbfd,n);

        if(sendmessage(connfd,RESBADLENGTH)==-1)
        {
            return -1;
        }

        return sendmessage(connfd,len);
    }

    /* 레코드를 채워서 파일에 쓴다. 이제 이 칸은 주인이 있는 칸이다 */
    rec.id = n;
    rec.inuse = 1;
    strcpy(rec.password,pw);
    strcpy(rec.content,"");
    rec.charge = 0;    /* 아직 물건이 없으니 충전율은 0. 물건을 넣을 때(저장) 정해진다 */

    writelocker(dbfd,n,&rec);

    /*
     * 잠금을 풀지 않고, 열어 둔 번호로 기억한다.
     * 열기(access.c 의 serveropen)에 성공했을 때와 같은 상태가 된다.
     * 그래서 이어지는 물건 넣기(저장), 닫기는 access.c 의 함수를 그대로 쓴다.
     */
    *opened = n;

    return sendmessage(connfd,RESOK);
}

/*
 * clientassign : 클라이언트 쪽. 번호를 먼저 확인받고, 비밀번호를 정한 뒤 물건을 넣고 닫는다.
 *
 * clientfd : 서버와 연결된 소켓
 * opened   : 열어 둔 사물함 번호를 담는 변수의 주소. 성공하면 여기에 번호를 적는다
 */
int clientassign(int clientfd,int *opened)
{
    char num[MSGLEN];
    char len[MSGLEN];    /* 서버가 알려 준 비밀번호 자릿수 */
    char pw[MSGLEN];
    char res[MSGLEN];
    int r;

    /* readline 은 한 줄을 읽는다. -1 이면 입력이 끝난 것(Ctrl-D)이다 */
    printf("사용할 사물함 번호 : ");
    if(readline(num,sizeof(num))==-1)
    {
        return -1;
    }

    /* 요청 종류와 번호만 먼저 보낸다 */
    if(sendmessage(clientfd,REQASSIGN)==-1)
    {
        return -1;
    }
    if(sendmessage(clientfd,num)==-1)
    {
        return -1;
    }

    /* 이 번호를 쓸 수 있는지 결과 코드를 받는다. 못 받으면 서버가 꺼진 것이다 */
    if(recvmessage(clientfd,res,sizeof(res))==-1)
    {
        return -1;
    }

    /* 쓸 수 없는 칸이면 비밀번호를 묻지 않고 여기서 끝낸다 */
    if(strcmp(res,RESASSIGNED)==0)
    {
        printf("이미 사용 중인 사물함입니다.\n");

        return 0;
    }
    if(strcmp(res,RESBADID)==0)
    {
        printf("없는 사물함 번호입니다.\n");

        return 0;
    }
    if(strcmp(res,RESOK)!=0)
    {
        printf("사물함을 열어 둔 동안에는 다른 사물함을 쓸 수 없습니다.\n");

        return 0;
    }

    /* RESOK 뒤에는 비밀번호 자릿수가 한 번 더 온다 */
    if(recvmessage(clientfd,len,sizeof(len))==-1)
    {
        return -1;
    }

    /*
     * 비밀번호를 입력받는다. (pwconfirm.c)
     * 서버가 알려 준 자릿수를 숫자로 바꿔서 넘긴다.
     * confirmpassword 는 첫 번째 입력을 받자마자 자릿수를 검사하고,
     * 맞으면 한 번 더 입력받아 둘이 같을 때만 돌아온다. 틀리면 그 안에서 다시 묻는다.
     *
     * 돌려주는 값이 1 이면 사용자가 엔터만 쳐서 취소한 것이다.
     * 서버가 이 칸을 잠근 채로 비밀번호를 기다리고 있으므로 그냥 돌아가면 안 된다.
     * 빈 문자열을 보내서 취소를 알린다. 그러면 서버가 잠금을 풀고 RESCANCELED 로 답한다.
     */
    r = confirmpassword(pw,sizeof(pw),atoi(len));
    if(r==-1)
    {
        return -1;
    }
    if(r==1)
    {
        strcpy(pw,"");
    }

    if(sendmessage(clientfd,pw)==-1)
    {
        return -1;
    }

    if(recvmessage(clientfd,res,sizeof(res))==-1)
    {
        return -1;
    }

    if(strcmp(res,RESCANCELED)==0)
    {
        printf("취소했습니다.\n");

        return 0;
    }
    if(strcmp(res,RESBADLENGTH)==0)
    {
        /* 위에서 자릿수를 맞췄으니 보통은 오지 않는다. 오면 맞는 자릿수가 한 번 더 온다 */
        if(recvmessage(clientfd,len,sizeof(len))==-1)
        {
            return -1;
        }
        printf("비밀번호는 %s자리여야 합니다.\n",len);

        return 0;
    }

    /*
     * 성공. 서버에서 이 칸은 내가 열어 둔 상태다.
     * opened 에 번호를 적어 둔다. 아래 닫기 함수가 이 번호를 안내에 쓰고 0 으로 되돌린다.
     */
    *opened = atoi(num);
    printf("%d번 사물함을 사용합니다.\n",*opened);

    /* 이어서 바로 물건을 넣는다. 물건과 현재 충전율을 묻는다. (access.c 의 clientsave) */
    if(clientsave(clientfd)==-1)
    {
        return -1;
    }

    /*
     * 물건을 넣었으면 더 할 일이 없으므로 묻지 않고 바로 닫는다. (access.c 의 clientclose)
     * 닫아야 서버가 잠금을 풀고, 그때부터 충전 프로세스가 이 칸을 충전한다.
     * 물건을 넣지 않고(그냥 엔터) 넘어왔으면 서버가 이 칸을 빈 칸으로 반납한다.
     * 닫기가 끝나면 opened 가 0 이 되어 처음 메뉴로 돌아간다.
     */
    return clientclose(clientfd,opened);
}
