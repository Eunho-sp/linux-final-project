#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

#define DEFAULTPWLENGTH 4    /* 그냥 엔터를 쳤을 때 쓰는 기본 자릿수 */

/*
 * pwlength.c : 서버를 열 때 비밀번호 자릿수 설정 (추가 기능, 담당: A)
 *
 * 서버를 켤 때 "비밀번호는 몇 자리로 할지" 를 입력받는다.
 * 그 뒤로 사물함을 할당할 때 비밀번호가 그 자릿수와 같은지 검사한다.
 *
 * 자릿수는 아래 전역 변수 pwlength 에 넣어 둔다.
 * 서버는 클라이언트가 접속할 때마다 fork() 로 자식을 만드는데,
 * fork() 는 부모를 똑같이 복제하므로(9장) 자식도 같은 pwlength 값을 가진다.
 * 그래서 fork() 하기 전에 한 번만 정해 두면 된다.
 *
 * 자릿수는 파일에 저장하지 않는다. 서버를 다시 켜면 다시 묻는다.
 * 전에 다른 자릿수로 만든 사물함은 그대로 열린다.
 * (열기는 저장된 비밀번호와 문자열을 비교할 뿐이라 자릿수를 보지 않는다)
 *
 * 사용한 함수 : readline (common.c, 안에서 7장 fgets), atoi (13장 fserver.c), strlen
 */

int pwlength=DEFAULTPWLENGTH;    /* 이번 실행에서 쓰는 비밀번호 자릿수 */

/*
 * setpwlength : 서버가 시작할 때 자릿수를 입력받아 pwlength 에 넣는다.
 *
 * 레코드의 비밀번호 칸은 PASSWORDLEN 글자까지만 들어가므로
 * 1 ~ PASSWORDLEN 사이의 값만 받는다. 범위 밖이면 다시 묻는다.
 *
 * 반환값 : 정해진 자릿수
 */
int setpwlength()
{
    int n;
    char buf[MSGLEN];

    while(1)
    {
        printf("비밀번호 자릿수 입력 (1~%d, 그냥 엔터 : %d자리) : ",PASSWORDLEN,DEFAULTPWLENGTH);

        /* 입력이 끝났거나(Ctrl-D) 그냥 엔터를 쳤으면 기본 자릿수를 그대로 쓴다 */
        if(readline(buf,sizeof(buf))==-1 || strlen(buf)==0)
        {
            break;
        }

        /* 문자열로 받았으니 숫자로 바꾼다. 숫자가 아닌 글자면 0 이 되어 아래 검사에 걸린다 */
        n = atoi(buf);
        if(n>=1 && n<=PASSWORDLEN)
        {
            pwlength = n;
            break;
        }

        printf("1 ~ %d 사이의 숫자를 입력해 주세요.\n",PASSWORDLEN);
    }

    return pwlength;
}

/*
 * getpwlength : 지금 설정된 자릿수를 돌려준다.
 * 다른 파일(assign.c)이 자릿수를 알아야 할 때 이 함수를 부른다.
 */
int getpwlength()
{
    return pwlength;
}

/*
 * checkpwlength : 비밀번호가 설정된 자릿수와 같은지 검사한다.
 *
 * 반환값 : 0 자릿수가 맞음, -1 자릿수가 다름
 */
int checkpwlength(const char *pw)
{
    if(strlen(pw)!=pwlength)
    {
        return -1;
    }

    return 0;
}
