#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "locker.h"

/*
 * client.c : 사물함 클라이언트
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
    int menu;
    int r;
    struct sockaddr_un serveraddr;

    /* 1. 소켓을 만든다 */
    clientfd = socket(AF_UNIX,SOCK_STREAM,proto);

    /* 2. 연결할 서버 소켓의 이름을 채운다. 서버가 bind 한 이름과 같아야 한다 */
    serveraddr.sun_family = AF_UNIX;
    strcpy(serveraddr.sun_path,sock);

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
         * open_id : 지금 내가 열어 둔 사물함 번호. 0 이면 열어 둔 게 없다.
         * (access.c 에 있는 전역 변수)
         * 열어 둔 사물함이 있을 때와 없을 때 보여 주는 메뉴가 다르다.
         */
        if(open_id==0)
        {
            printf("\n===== 사물함 메뉴 =====\n");
            printf("1. 사물함 조회\n");
            printf("2. 사물함 할당\n");
            printf("3. 사물함 열기\n");
            printf("0. 종료\n");
        }
        else
        {
            printf("\n===== %d번 사물함 열림 =====\n",open_id);
            printf("1. 내용물 저장\n");
            printf("2. 사물함 닫기\n");
            printf("0. 종료\n");
        }
        printf("번호 입력 : ");

        /*
         * scanf 는 읽는 데 성공한 개수를 돌려준다.
         *   1   : 숫자를 제대로 읽음
         *   0   : 숫자가 아닌 글자가 들어옴
         *   EOF : 입력이 끝남 (Ctrl-D)
         */
        r = scanf("%d",&menu);
        if(r==EOF)
        {
            menu = 0;
        }
        else if(r!=1)
        {
            /* 잘못 들어온 글자를 읽어서 버린다. 안 버리면 계속 같은 글자에 걸린다 */
            scanf("%*s");
            printf("숫자를 입력하세요.\n");

            continue;
        }

        /* 종료는 두 메뉴에서 똑같이 0 번이다 */
        if(menu==0)
        {
            /* 서버에 종료를 알린다. 서버의 자식 프로세스가 이걸 받고 끝난다 */
            sendm(clientfd,rquit);
            break;
        }

        /*
         * 번호에 따라 해당 기능 함수를 부른다. (요청 분기)
         * 기능을 추가하면 여기에 else if 한 줄을 추가한다.
         */
        if(open_id==0)
        {
            if(menu==1)
            {
                listclient(clientfd);
            }
            else if(menu==2)
            {
                assignclient(clientfd);
            }
            else if(menu==3)
            {
                openclient(clientfd);
            }
            else
            {
                printf("없는 번호입니다.\n");
            }
        }
        else
        {
            if(menu==1)
            {
                saveclient(clientfd);
            }
            else if(menu==2)
            {
                closeclient(clientfd);
            }
            else
            {
                printf("없는 번호입니다.\n");
            }
        }
    }

    close(clientfd);
    printf("종료합니다.\n");

    return 0;
}
