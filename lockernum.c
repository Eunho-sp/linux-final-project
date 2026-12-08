#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "locker.h"

#define MAXLOCKERNUM 1000    /* 한 번에 만들 수 있는 사물함 수의 상한 */

/*
 * lockernum.c : 서버를 열 때 사물함 수 설정, 동적 할당 (추가 기능, 담당: A)
 *
 * 서버를 켤 때 "사물함을 몇 칸 만들지" 를 입력받는다.
 * 몇 칸이 될지는 실행해 봐야 알기 때문에 배열 크기를 미리 정해 둘 수 없다.
 * 그래서 입력받은 수만큼 malloc 으로 레코드 배열을 만든다. (10장 stud1.c)
 *
 * 순서
 *   1. 전에 만든 lockers.db 가 있으면 몇 칸인지 알려 준다.
 *   2. 사물함 수를 입력받는다.
 *      - 그냥 엔터 : 전에 쓰던 파일을 그대로 쓴다. (내용이 남는다)
 *      - 숫자      : 그 수만큼 새로 만든다. (전에 있던 내용은 지워진다)
 *   3. malloc 으로 n칸짜리 배열을 만들어 빈 사물함으로 채운다.
 *   4. 배열을 lockers.db 에 한 번에 쓴다.
 *   5. free 로 배열을 돌려준다.
 *
 * 파일을 한 번 만들어 두면 다른 기능은 파일 크기로 칸 수를 구한다. (common.c 의 lockercount)
 * 그래서 칸 수가 바뀌어도 조회, 할당, 열기 코드는 고칠 필요가 없다.
 *
 * 사용한 함수와 시스템 호출
 *   malloc, free, memset : 10장
 *   open, write, close   : 4장
 */

/*
 * setlockernum : 사물함 수를 입력받아 lockers.db 를 준비한다.
 *
 * path : 사물함 파일 이름
 *
 * 반환값 : 0 성공, -1 실패
 */
int setlockernum(const char *path)
{
    int fd;
    int n;
    int old=0;    /* 전에 만든 파일의 사물함 수. 0 이면 파일이 없음 */
    char buf[MSGLEN];
    struct locker *ptr;    /* 동적 할당된 레코드 배열을 가리킬 포인터 */

    /* 1. 전에 만든 파일이 있는지 열어 본다. 있으면 몇 칸인지 구한다 */
    fd = open(path,O_RDONLY);
    if(fd!=-1)
    {
        old = lockercount(fd);
        close(fd);
    }

    /* 2. 사물함 수를 입력받는다. 올바른 값이 들어올 때까지 반복한다 */
    while(1)
    {
        if(old>0)
        {
            printf("기존 사물함 %d칸이 있습니다.\n",old);
            printf("사물함 수 입력 (그냥 엔터 : 기존 것 유지) : ");
        }
        else
        {
            printf("사물함 수 입력 (그냥 엔터 : %d칸) : ",LOCKERCOUNT);
        }

        /* 입력이 끝났거나(Ctrl-D) 그냥 엔터를 친 경우 */
        if(readline(buf,sizeof(buf))==-1 || strlen(buf)==0)
        {
            /* 전에 쓰던 파일이 있으면 건드리지 않고 그대로 쓴다 */
            if(old>0)
            {
                return 0;
            }

            /* 파일이 없으면 기본 칸 수로 만든다 */
            n = LOCKERCOUNT;
            break;
        }

        /* 문자열로 받았으니 숫자로 바꾼다. 숫자가 아닌 글자면 0 이 되어 아래 검사에 걸린다 */
        n = atoi(buf);
        if(n>=1 && n<=MAXLOCKERNUM)
        {
            break;
        }

        printf("1 ~ %d 사이의 숫자를 입력해 주세요.\n",MAXLOCKERNUM);
    }

    /*
     * 3. 레코드 n개가 들어갈 메모리를 힙에 할당한다.
     *    레코드 하나의 크기 * n 바이트를 요청한다.
     *    실패하면 malloc 이 NULL 을 돌려준다.
     */
    ptr = (struct locker *) malloc(n * sizeof(struct locker));
    if(ptr==NULL)
    {
        perror("malloc");

        return -1;
    }

    /*
     * 배열 전체를 0 으로 채운다.
     * inuse 는 0(빈 칸), 비밀번호와 내용물은 빈 문자열이 된다.
     * 그 다음 칸마다 번호를 1번부터 매긴다.
     *
     * 충전 종류는 common.c 의 initdb 와 같은 규칙으로 정한다.
     * 앞 절반은 일반 충전, 뒤 절반은 급속 충전이다.
     * n/2 는 정수 나눗셈이라 홀수면 급속 충전이 하나 많다. (예: 7칸이면 1~3 일반, 4~7 급속)
     */
    memset(ptr,0,n * sizeof(struct locker));
    for(int i=0;i<n;i++)
    {
        ptr[i].id = i+1;

        if(i+1<=n/2)
        {
            ptr[i].type = TYPENORMAL;
        }
        else
        {
            ptr[i].type = TYPEFAST;
        }
    }

    /*
     * 4. 파일을 연다.
     *    O_CREAT : 없으면 만든다.
     *    O_TRUNC : 이미 있으면 내용을 지운다. 그래서 손으로 파일을 지울 필요가 없다.
     */
    fd = open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd==-1)
    {
        free(ptr);

        return -1;
    }

    /* 배열 전체(n칸)를 한 번에 파일에 쓴다 */
    if(write(fd,ptr,n * sizeof(struct locker))!=n * sizeof(struct locker))
    {
        close(fd);
        free(ptr);

        return -1;
    }

    close(fd);

    /* 5. 파일에 다 썼으니 배열은 더 필요 없다. 메모리를 돌려준다 */
    free(ptr);

    printf("사물함 %d칸을 새로 만들었습니다.\n",n);

    return 0;
}
