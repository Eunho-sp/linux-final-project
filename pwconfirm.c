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
 * 자릿수도 여기서 본다. 첫 번째 입력을 받자마자 자릿수가 맞는지 검사한다.
 * 두 번 다 치고 나서야 "자릿수가 틀렸다" 고 하면 두 번째 입력이 헛수고가 되기 때문이다.
 *
 * 클라이언트 쪽에서만 하는 일이다.
 * 서버에는 확인이 끝난 비밀번호 하나만 가므로 서버와 메시지 규칙은 바뀌지 않는다.
 *
 * 사용한 함수 : readline (common.c, 안에서 7장 fgets), strcmp
 */

/*
 * confirmpassword : 자릿수가 맞는 비밀번호를 두 번 입력받아 같으면 pw 에 담아 준다.
 *
 * pw   : 확인이 끝난 비밀번호를 담을 배열
 * size : pw 배열의 크기
 * len  : 비밀번호 자릿수. 서버가 알려 준 값을 호출한 쪽(assign.c)이 넘겨 준다
 *
 * 반환값 : 0 성공, 1 취소(첫 입력에서 엔터만 침), -1 입력이 끝남(Ctrl-D)
 */
int confirmpassword(char *pw,int size,int len)
{
    char again[MSGLEN];    /* 두 번째로 입력받은 비밀번호 */

    while(1)
    {
        /* 몇 자리인지 미리 알려 준다 */
        printf("사용할 비밀번호 (%d자리, 취소는 엔터) : ",len);
        if(readline(pw,size)==-1)
        {
            return -1;
        }

        /*
         * 아무것도 안 치고 엔터만 쳤으면 취소로 본다.
         * 이게 없으면 번호를 잘못 골랐을 때 맞는 비밀번호를 넣기 전에는 빠져나갈 수 없다.
         * 1 을 돌려주면 호출한 쪽(assign.c)이 서버에 취소를 알린다.
         */
        if(strlen(pw)==0)
        {
            return 1;
        }

        /*
         * 첫 번째 입력의 자릿수부터 검사한다. strlen 은 글자 수를 돌려준다.
         * 틀리면 continue 로 반복문 처음으로 돌아가 다시 입력받는다.
         * 두 번째 입력은 묻지 않는다.
         */
        if(strlen(pw)!=len)
        {
            printf("비밀번호는 %d자리여야 합니다.\n",len);
            continue;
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
