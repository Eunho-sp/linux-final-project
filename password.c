/*
 * password.c - 비밀번호 변경 (담당: B)
 *
 * 사물함을 연 상태에서만 허용한다 (가이드 12절). 열기에서 이미 비밀번호를 확인했고
 * 그 칸에 잠금을 쥐고 있으므로, 여기서는 잠그지 않고 레코드의 password만 고쳐 쓴다
 * (8절 "내용물 저장"과 같은 규칙).
 *
 * 메시지 순서 (A 수정: 자릿수를 먼저 알려 주도록 두 단계로 나눴다)
 *   1) C -> S : REQCHANGEPW
 *      S -> C : RESOK + 비밀번호 자릿수 | RESNOTOPEN
 *   2) C -> S : 새 비밀번호                 (1에서 RESOK를 받았을 때만)
 *      S -> C : RESOK | RESNOTOPEN | RESBADLENGTH + 맞는 자릿수
 *             | RESCANCELED (새 비밀번호 대신 빈 문자열이 옴: 엔터만 쳐서 취소)
 *
 * 자릿수를 먼저 받는 이유: 클라이언트는 자릿수를 모른다. 미리 알아야 첫 번째 입력을
 * 받자마자 자릿수를 검사할 수 있다 (두 번 다 치고 나서 거절당하지 않게).
 *
 * 클라이언트는 새 비밀번호를 두 번 입력받아 strcmp로 같은지 확인한 뒤에 보낸다
 * ("비밀번호 2회 입력 확인" 기능. 서버는 관여하지 않는다).
 *
 * 사용한 함수: common.c의 공통 함수, strcmp/strcpy/strlen (3장), printf/sprintf (7장), atoi (13장 fserver.c)
 * 직접 부르는 시스템 호출은 없다. 파일 입출력은 common.c의 readlocker/writelocker(lseek, read, write)를 거친다.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/* ===================== 서버 쪽 ===================== */

/*
 * 비밀번호 변경 (서버)
 * server.c의 자식 프로세스가 REQCHANGEPW를 받은 뒤 부른다.
 * 열어 둔 칸이 없으면 바로 거절한다. 있으면 RESOK와 자릿수를 보내고 새 비밀번호를 기다린다.
 * 사물함은 이미 열려 있어 잠금을 쥔 상태이므로, 기다리는 동안 따로 잠글 것은 없다.
 */
int serverchangepassword(int sock, int fd, int *opened)
{
    /* password : 클라이언트가 보낸 새 비밀번호
     * length   : 비밀번호 자릿수를 문자열로 바꿔 담는다 */
    char password[MSGLEN], length[MSGLEN];
    struct locker record;

    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    /* 1단계: 바꿔도 된다고 알리고 자릿수를 이어서 보낸다 (pwlength.c) */
    if (sendmessage(sock, RESOK) == -1)
        return -1;
    sprintf(length, "%d", getpwlength());
    if (sendmessage(sock, length) == -1)
        return -1;

    /* 2단계: 새 비밀번호를 기다린다 */
    if (recvmessage(sock, password, sizeof(password)) == -1)
        return -1;

    /* 엔터만 쳐서 취소한 경우: 비밀번호를 바꾸지 않는다. 사물함은 계속 열린 상태다 */
    if (password[0] == '\0')
        return sendmessage(sock, RESCANCELED);

    /*
     * 비밀번호 자릿수 검사 (A 추가, pwlength.c)
     * 클라이언트가 이미 맞춰서 보내지만 서버에서도 한 번 더 본다.
     * 서버를 열 때 정한 자릿수와 다르면 거절하고, 맞는 자릿수를 이어서 보낸다 (assign.c의 사용과 같은 규칙).
     * 자릿수는 PASSWORDLEN 이하로만 정할 수 있으므로, 이 검사를 통과하면
     * 레코드의 password 칸(PASSWORDLEN + 1 크기)을 넘쳐 content를 덮는 일도 없다.
     */
    if (checkpwlength(password) == -1) {
        if (sendmessage(sock, RESBADLENGTH) == -1)
            return -1;
        return sendmessage(sock, length);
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
 * 먼저 요청만 보내 자릿수를 받아 온다. 그 다음 새 비밀번호를 두 번 입력받아 같을 때만 서버에 보낸다.
 * 첫 번째 입력을 받자마자 자릿수를 검사하고, 틀리면 확인 입력을 묻지 않고 다시 받는다.
 * 서버가 새 비밀번호를 기다리고 있으므로, 맞는 입력이 나올 때까지 여기서 다시 묻는다.
 * 첫 번째 입력에서 엔터만 치면 취소다. 빈 문자열을 그대로 보내면 서버가 취소로 처리한다.
 */
int clientchangepassword(int sock)
{
    /* password : 새 비밀번호, confirm : 확인용 재입력, result : 서버가 보낸 응답 */
    char password[MSGLEN], confirm[MSGLEN], result[MSGLEN];
    int  length;             /* 서버가 알려 준 비밀번호 자릿수 */

    /* 1단계: 요청 보내기 REQCHANGEPW -> RESOK + 자릿수 */
    if (sendmessage(sock, REQCHANGEPW) == -1)
        return -1;
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;
    if (strcmp(result, RESOK) != 0) {
        printf("열어 둔 사물함이 없습니다.\n");
        return 0;
    }
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;
    length = atoi(result);

    /* 2단계: 자릿수가 맞고 두 입력이 같을 때까지 다시 입력받는다 */
    while (1) {
        printf("새 비밀번호 (%d자리, 취소는 엔터): ", length);
        if (readline(password, sizeof(password)) == -1)
            return -1;

        /* 엔터만 침: 취소. 빈 문자열인 채로 반복문을 나가 그대로 보낸다 */
        if (password[0] == '\0')
            break;

        /* 첫 입력에서 자릿수부터 검사한다. 틀리면 확인 입력은 묻지 않는다 */
        if (strlen(password) != length) {
            printf("비밀번호는 %d자리여야 합니다.\n", length);
            continue;
        }

        printf("새 비밀번호 확인: ");
        if (readline(confirm, sizeof(confirm)) == -1)
            return -1;

        if (strcmp(password, confirm) == 0)
            break;
        printf("두 입력이 다릅니다. 다시 입력해 주세요.\n");
    }

    /* 새 비밀번호 보내기 */
    if (sendmessage(sock, password) == -1)
        return -1;

    /* 결과 받기 */
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0)
        printf("비밀번호를 바꿨습니다.\n");
    else if (strcmp(result, RESCANCELED) == 0)
        printf("취소했습니다. 비밀번호는 그대로입니다.\n");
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
