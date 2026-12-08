/*
 * password.c - 비밀번호 변경 (담당: B)
 *
 * 사물함을 연 상태에서만 허용한다 (가이드 12절). 열기에서 이미 비밀번호를 확인했고
 * 그 칸에 잠금을 쥐고 있으므로, 여기서는 잠그지 않고 레코드의 password만 고쳐 쓴다
 * (8절 "내용물 저장"과 같은 규칙).
 *
 * 메시지 순서
 *   C -> S : REQCHANGEPW, 새 비밀번호
 *   S -> C : RESOK | RESNOTOPEN | RESBADLENGTH + 맞는 자릿수
 *
 * 클라이언트는 새 비밀번호를 두 번 입력받아 strcmp로 같은지 확인한 뒤에 보낸다
 * ("비밀번호 2회 입력 확인" 기능. 서버는 관여하지 않는다).
 *
 * 사용한 함수: common.c의 공통 함수, strcmp/strcpy/strlen (3장), printf (7장)
 * 직접 부르는 시스템 호출은 없다. 파일 입출력은 common.c의 readlocker/writelocker(lseek, read, write)를 거친다.
 */

#include <stdio.h>
#include <string.h>
#include "locker.h"

/* ===================== 서버 쪽 ===================== */

/*
 * 비밀번호 변경 (서버)
 * server.c의 자식 프로세스가 REQCHANGEPW를 받은 뒤 부른다.
 * 거절하는 경우에도 새 비밀번호를 먼저 받는다. 안 받으면 다음 요청을 읽을 때 그 값이 요청으로 읽힌다.
 */
int serverchangepassword(int sock, int fd, int *opened)
{
    char          password[MSGLEN];   /* 클라이언트가 보낸 새 비밀번호 */
    struct locker record;

    if (recvmessage(sock, password, sizeof(password)) == -1)
        return -1;

    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    /*
     * 비밀번호 자릿수 검사 (A 추가, pwlength.c)
     * 서버를 열 때 정한 자릿수와 다르면 거절하고, 맞는 자릿수를 이어서 보낸다 (assign.c의 할당과 같은 규칙).
     * 자릿수는 PASSWORDLEN 이하로만 정할 수 있으므로, 이 검사를 통과하면
     * 레코드의 password 칸(PASSWORDLEN + 1 크기)을 넘쳐 content를 덮는 일도 없다.
     */
    if (checkpwlength(password) == -1) {
        if (sendmessage(sock, RESBADLENGTH) == -1)
            return -1;
        sprintf(password, "%d", getpwlength());
        return sendmessage(sock, password);
    }

    /* 레코드를 읽어 password만 바꿔 다시 쓴다 (id, inuse, type, content 등은 유지) */
    if (readlocker(fd, *opened, &record) == -1)
        return sendmessage(sock, RESNOTOPEN);

    strcpy(record.password, password);

    if (writelocker(fd, *opened, &record) == -1)
        return sendmessage(sock, RESNOTOPEN);

    return sendmessage(sock, RESOK);
}

/* ===================== 클라이언트 쪽 ===================== */

/*
 * 비밀번호 변경 (클라이언트)
 * 새 비밀번호를 두 번 입력받아 같을 때만 서버에 보낸다.
 * 입력은 요청을 보내기 전에 다 받아 둔다 (서버가 입력을 기다리며 멈추지 않게).
 */
int clientchangepassword(int sock)
{
    char password[MSGLEN];   /* 새 비밀번호 */
    char confirm[MSGLEN];    /* 확인용 재입력 */
    char result[MSGLEN];

    printf("새 비밀번호 (%d자 이하): ", PASSWORDLEN);
    if (readline(password, sizeof(password)) == -1)
        return -1;
    printf("새 비밀번호 확인: ");
    if (readline(confirm, sizeof(confirm)) == -1)
        return -1;

    /* 보내기 전에 여기서 걸러낸다 */
    if (strlen(password) == 0) {
        printf("비밀번호를 입력해야 합니다.\n");
        return 0;
    }
    if (strlen(password) > PASSWORDLEN) {
        printf("비밀번호가 너무 깁니다.\n");
        return 0;
    }
    if (strcmp(password, confirm) != 0) {
        printf("두 입력이 다릅니다. 다시 시도하세요.\n");
        return 0;
    }

    /* 요청 보내기: REQCHANGEPW, 새 비밀번호 */
    if (sendmessage(sock, REQCHANGEPW) == -1)  return -1;
    if (sendmessage(sock, password) == -1)     return -1;

    /* 결과 받기 */
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0)
        printf("비밀번호를 바꿨습니다.\n");
    else if (strcmp(result, RESNOTOPEN) == 0)
        printf("열어 둔 사물함이 없습니다.\n");
    else if (strcmp(result, RESBADLENGTH) == 0) {
        /* 자릿수가 틀리면 서버가 맞는 자릿수를 한 번 더 보낸다 (A 추가) */
        if (recvmessage(sock, result, sizeof(result)) == -1)
            return -1;
        printf("비밀번호는 %s자리여야 합니다.\n", result);
    }
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}
