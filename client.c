#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "locker.h"

#define DEFAULT_PROTOCOL 0    /* socket 의 세 번째 인자. 13장 cclient.c 6행과 같다 */

/*
 * client.c : 사물함 클라이언트 (담당: A)
 *
 * 하는 일
 *   1. 유닉스 소켓을 만들어 서버에 연결한다.
 *   2. 메뉴를 보여 주고 번호를 입력받는다.
 *   3. 번호에 맞는 기능 함수를 부른다.
 *      기능 함수가 서버에 요청을 보내고 응답을 받아 출력한다.
 *   4. 종료를 고를 때까지 2~3 을 반복한다.
 *
 * 강의자료 13장 cclient.c 와 같은 구조다.
 * 다른 점은 한 번 보내고 끝나는 게 아니라 메뉴를 반복한다는 것이다.
 */

int main()
{
    int clientfd;
    int result;
    int opened=0;    /* 지금 내가 열어 둔 사물함 번호. 0 이면 없음 */
    int r;
    char menu[MSGLEN];
    struct sockaddr_un serveraddr;

    /* 1. 소켓을 만든다 */
    clientfd = socket(AF_UNIX,SOCK_STREAM,DEFAULT_PROTOCOL);

    /* 2. 연결할 서버 소켓의 이름을 채운다. 서버가 bind 한 이름과 같아야 한다 */
    serveraddr.sun_family = AF_UNIX;
    strcpy(serveraddr.sun_path,SOCKETFILE);

    /*
     * 3. 서버에 연결을 요청한다.
     *    실패하면(-1) 1초 쉬고 다시 시도한다. (13장 cclient.c 20~23행)
     *    서버가 아직 안 켜져 있으면 켜질 때까지 여기서 기다리게 된다.
     */
    do
    {
        result = connect(clientfd,(struct sockaddr *)&serveraddr,sizeof(serveraddr));
        if(result==-1)
        {
            sleep(1);
        }
    } while(result==-1);

    printf("사물함 서버에 연결되었습니다.\n");

    while(1)
    {
        /*
         * 열어 둔 사물함이 있을 때와 없을 때 보여 주는 메뉴가 다르다.
         * 열린 메뉴는 "3. 물건 찾기" 로 열었을 때만 나온다.
         * "2. 사물함 사용" 은 물건을 넣으면 스스로 닫고 돌아오기 때문이다. (assign.c)
         */
        if(opened==0)
        {
            printf("\n===== 사물함 메뉴 =====\n");
            printf("1. 사물함 조회\n");
            printf("2. 사물함 사용\n");
            printf("3. 물건 찾기\n");
            printf("0. 종료\n");
        }
        else
        {
            printf("\n===== %d번 사물함 열림 =====\n",opened);
            printf("1. 물건 꺼내기\n");
            printf("2. 그대로 닫기\n");
            printf("3. 비밀번호 변경\n");   /* B: password.c */
            printf("0. 종료\n");
        }
        printf("번호 입력 : ");

        /*
         * 메뉴 번호를 한 줄로 읽는다. (common.c 의 readline, 안에서 fgets 사용)
         * scanf("%d") 를 쓰면 엔터가 입력에 남아서, 그 다음에 한 줄을 읽는
         * 함수가 빈 줄을 읽어 버린다. 그래서 입력은 전부 readline 으로 받는다.
         * -1 이면 입력이 끝난 것(Ctrl-D)이므로 종료로 처리한다.
         */
        if(readline(menu,sizeof(menu))==-1)
        {
            strcpy(menu,"0");
        }

        /* 종료는 두 메뉴에서 똑같이 0 번이다 */
        if(strcmp(menu,"0")==0)
        {
            /* 서버에 종료를 알린다. 서버의 자식 프로세스가 이걸 받고 끝난다 */
            sendmessage(clientfd,REQQUIT);
            break;
        }

        /*
         * 번호에 따라 해당 기능 함수를 부른다. (요청 분기)
         * 기능을 추가하면 여기에 else if 한 줄을 추가한다.
         * 입력을 문자열로 받았으니 strcmp 로 비교한다.
         *
         * &opened : 사용 함수와 찾기(열기) 함수가 이 변수에 번호를 적고,
         *           닫기 함수가 0 으로 되돌린다.
         *           사용(2번)도 물건을 넣는 동안은 사물함이 열린 상태라서 주소를 넘긴다.
         *           꺼내기(열린 메뉴 1번)는 꺼낸 뒤 닫기까지 하므로 역시 주소를 넘긴다.
         */
        r = 0;
        if(opened==0)
        {
            if(strcmp(menu,"1")==0)
            {
                r = clientlist(clientfd);
            }
            else if(strcmp(menu,"2")==0)
            {
                r = clientassign(clientfd,&opened);
            }
            else if(strcmp(menu,"3")==0)
            {
                r = clientopen(clientfd,&opened);
            }
            else
            {
                printf("없는 번호입니다.\n");
            }
        }
        else
        {
            if(strcmp(menu,"1")==0)
            {
                r = clienttakeout(clientfd,&opened);
            }
            else if(strcmp(menu,"2")==0)
            {
                r = clientclose(clientfd,&opened);
            }
            else if(strcmp(menu,"3")==0) { r = clientchangepassword(clientfd); }   /* B: 비밀번호 변경 (password.c) */
            else
            {
                printf("없는 번호입니다.\n");
            }
        }

        /* 기능 함수가 -1 을 돌려주면 서버와 통신에 실패한 것이므로 끝낸다 */
        if(r==-1)
        {
            printf("서버와 연결이 끊겼습니다.\n");
            break;
        }
    }

    close(clientfd);
    printf("종료합니다.\n");

    return 0;
}
