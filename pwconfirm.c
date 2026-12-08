#include <stdio.h>
#include <string.h>
#include "locker.h"

/*
 * pwconfirm.c : 비밀번호 두 번 입력 (추가 기능, 담당: A)
 *
 * 비밀번호를 정할 때 한 번만 입력받으면, 오타가 나도 모르고 지나간다.
 * 그러면 사용자는 자기가 정한 비밀번호를 모르게 되어 사물함을 못 연다.
 * 그래서 같은 비밀번호를 두 번 입력받아서 둘이 같을 때만 통과시킨다.
 *
 * 클라이언트 쪽에서만 하는 일이다.
 * 서버에는 확인이 끝난 비밀번호 하나만 가므로 서버와 메시지 규칙은 바뀌지 않는다.
 *
 * 사용한 함수 : readline (common.c, 안에서 7장 fgets), strcmp
 */

/*
 * confirmpassword : 비밀번호를 두 번 입력받아 같으면 pw 에 담아 준다.
 *
 * pw   : 확인이 끝난 비밀번호를 담을 배열
 * size : pw 배열의 크기
 *
 * 반환값 : 0 성공, -1 입력이 끝남(Ctrl-D)
 */
int confirmpassword(char *pw,int size)
{
    char again[MSGLEN];    /* 두 번째로 입력받은 비밀번호 */

    while(1)
    {
        printf("사용할 비밀번호 : ");
        if(readline(pw,size)==-1)
        {
            return -1;
        }

        printf("비밀번호 다시 입력 : ");
        if(readline(again,sizeof(again))==-1)
        {
            return -1;
        }

        /*
         * strcmp 는 두 문자열이 같으면 0 을 돌려준다.
         * 같으면 반복문을 나가고, 다르면 처음부터 다시 입력받는다.
         */
        if(strcmp(pw,again)==0)
        {
            break;
        }

        printf("두 비밀번호가 다릅니다. 다시 입력해 주세요.\n");
    }

    return 0;
}
