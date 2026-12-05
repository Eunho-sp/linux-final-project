/*
 * access.c - 사물함 열기 / 내용물 저장 / 닫기 (담당: B)
 *
 * 한 파일 안에 서버 쪽 함수(server_*)와 클라이언트 쪽 함수(client_*)를 함께 둔다.
 * 요청과 응답 순서는 가이드 7절, 잠금 규칙은 8절을 따른다.
 *
 * 메시지 순서
 *   열기  : C -> S : REQOPEN, 번호, 비밀번호
 *           S -> C : RESOK + 내용물  |  RESBADID | RESEMPTY | RESBUSY | RESWRONGPASSWORD | RESALREADYOPEN
 *   저장  : C -> S : REQSAVE, 내용물
 *           S -> C : RESOK | RESNOTOPEN
 *   닫기  : C -> S : REQCLOSE
 *           S -> C : RESOK | RESNOTOPEN
 *
 * 잠금 흐름 (8절)
 *   열기에서 locklocker 성공 -> 닫기(또는 자식 프로세스 종료)까지 잠금 유지
 *   저장은 열기에서 건 잠금을 그대로 쓴다
 *   닫기에서 unlocklocker
 *
 * 사용한 함수: common.c의 공통 함수, strcmp/strncpy (3장), printf/sprintf (7장)
 * 직접 부르는 시스템 호출은 없다. 파일 입출력과 잠금은 모두 common.c를 거친다.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "locker.h"

/* ===================== 비밀번호 확인 ===================== */

/*
 * 레코드에 저장된 비밀번호와 입력받은 비밀번호를 비교한다.
 * 일치 1, 불일치 0
 */
int checkpassword(const struct locker *record, const char *password)
{
    return strcmp(record->password, password) == 0;
}

/* ===================== 서버 쪽 ===================== */

/*
 * 열기 (서버)
 * server.c의 자식 프로세스가 REQOPEN을 받은 뒤 부른다.
 *
 * 순서
 *   1. 번호, 비밀번호를 받는다 (입력은 잠그기 전에 다 받아 둔다: 8절)
 *   2. 이미 열어 둔 칸이 있으면 거절 (같은 프로세스는 자기 잠금을 다시 걸 수 있어 막아야 한다: 8절)
 *   3. 번호 범위 검사
 *   4. 잠금 시도. 실패하면 "사용 중"
 *   5. 레코드를 읽어 빈 칸 / 비밀번호 검사. 실패하면 잠금을 풀고 거절
 *   6. 성공: opened에 번호를 기억하고 RESOK와 내용물을 보낸다. 잠금은 유지
 */
int serveropen(int sock, int fd, int *opened)
{
    char          number[MSGLEN];   /* 번호는 문자열로 받아 atoi로 바꾼다 */
    char          password[MSGLEN];
    int           id;
    struct locker record;             /* 파일에서 읽은 사물함 레코드 */

    /* 1. 번호, 비밀번호 받기 */
    if (recvmessage(sock, number, sizeof(number)) == -1)
        return -1;
    id = atoi(number);
    if (recvmessage(sock, password, sizeof(password)) == -1)
        return -1;

    /* 2. 이미 다른 칸을 열어 둔 상태 */
    if (*opened != 0)
        return sendmessage(sock, RESALREADYOPEN);

    /* 3. 번호 범위 검사 */
    if (id < 1 || id > lockercount(fd))
        return sendmessage(sock, RESBADID);

    /* 4. 잠금 시도: 다른 사용자가 열어 둔 칸이면 실패한다 */
    if (locklocker(fd, id) == -1)
        return sendmessage(sock, RESBUSY);

    /* 5. 레코드 읽기와 검사. 거절할 때는 반드시 잠금을 푼다 */
    if (readlocker(fd, id, &record) == -1) {
        unlocklocker(fd, id);
        return sendmessage(sock, RESBADID);
    }
    if (record.inuse == 0) {
        unlocklocker(fd, id);
        return sendmessage(sock, RESEMPTY);
    }
    if (!checkpassword(&record, password)) {
        unlocklocker(fd, id);
        return sendmessage(sock, RESWRONGPASSWORD);
    }

    /* 6. 성공: 잠금을 유지한 채 번호를 기억하고 내용물을 보낸다 */
    *opened = id;
    if (sendmessage(sock, RESOK) == -1)
        return -1;
    return sendmessage(sock, record.content);
}

/*
 * 내용물 저장 (서버)
 * 열어 둔 사물함의 content 필드를 새 내용물로 덮어쓴다.
 * 열기에서 건 잠금을 그대로 쓰므로 여기서는 잠그지 않는다.
 */
int serversave(int sock, int fd, int *opened)
{
    char          content[MSGLEN];   /* 클라이언트가 보낸 새 내용물 */
    struct locker record;             /* 파일에서 읽은 사물함 레코드 */

    /* 내용물 받기 (열린 칸이 없어도 메시지 순서를 맞추기 위해 먼저 받는다) */
    if (recvmessage(sock, content, sizeof(content)) == -1)
        return -1;

    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    /* 레코드를 읽어 content만 바꿔 다시 쓴다 (id, inuse, password는 유지) */
    if (readlocker(fd, *opened, &record) == -1)
        return sendmessage(sock, RESNOTOPEN);

    strncpy(record.content, content, CONTENTLEN);
    record.content[CONTENTLEN] = '\0';   /* strncpy는 길이가 꽉 차면 NULL을 안 붙이므로 직접 붙인다 */

    if (writelocker(fd, *opened, &record) == -1)
        return sendmessage(sock, RESNOTOPEN);

    return sendmessage(sock, RESOK);
}

/*
 * 닫기 (서버)
 * 열기에서 건 잠금을 풀고 opened를 0으로 되돌린다.
 */
int serverclose(int sock, int fd, int *opened)
{
    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    unlocklocker(fd, *opened);
    *opened = 0;

    return sendmessage(sock, RESOK);
}

/* ===================== 클라이언트 쪽 ===================== */

/*
 * 열기 (클라이언트)
 * 번호와 비밀번호를 입력받아 보내고, 결과에 따라 메시지를 출력한다.
 * 성공하면 opened에 번호를 기억한다. client.c는 이 값이 0이 아니면
 * 저장 / 닫기 / 종료 메뉴만 보여 준다 (8절).
 */
int clientopen(int sock, int *opened)
{
    char number[MSGLEN];    /* 입력받은 사물함 번호 (문자열 그대로 보낸다) */
    char password[MSGLEN];   /* 입력받은 비밀번호 */
    char result[MSGLEN];     /* 서버가 보낸 결과 코드 (RES*) */
    char content[MSGLEN];    /* 성공 시 서버가 보낸 현재 내용물 */

    /* 입력 받기 */
    printf("사물함 번호: ");
    if (readline(number, sizeof(number)) == -1)
        return -1;
    printf("비밀번호: ");
    if (readline(password, sizeof(password)) == -1)
        return -1;

    /* 요청 보내기: REQOPEN, 번호, 비밀번호 */
    if (sendmessage(sock, REQOPEN) == -1)   return -1;
    if (sendmessage(sock, number) == -1)    return -1;
    if (sendmessage(sock, password) == -1)   return -1;

    /* 결과 받기 */
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0) {
        /* 성공이면 내용물이 한 줄 더 온다 */
        if (recvmessage(sock, content, sizeof(content)) == -1)
            return -1;
        *opened = atoi(number);
        printf("%d번 사물함을 열었습니다.\n", *opened);
        printf("현재 내용물: %s\n", content[0] == '\0' ? "(비어 있음)" : content);
    }
    else if (strcmp(result, RESBADID) == 0)
        printf("없는 사물함 번호입니다.\n");
    else if (strcmp(result, RESEMPTY) == 0)
        printf("할당되지 않은 사물함입니다.\n");
    else if (strcmp(result, RESBUSY) == 0)
        printf("다른 사용자가 사용 중인 사물함입니다.\n");
    else if (strcmp(result, RESWRONGPASSWORD) == 0)
        printf("비밀번호가 틀렸습니다.\n");
    else if (strcmp(result, RESALREADYOPEN) == 0)
        printf("이미 열어 둔 사물함이 있습니다. 먼저 닫아 주세요.\n");
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}

/*
 * 내용물 저장 (클라이언트)
 * 내용물을 입력받아 보낸다. 열어 둔 사물함에만 저장된다.
 */
int clientsave(int sock)
{
    char content[MSGLEN];
    char result[MSGLEN];

    printf("저장할 내용물 (최대 %d자): ", CONTENTLEN);
    if (readline(content, sizeof(content)) == -1)
        return -1;

    /* 요청 보내기: REQSAVE, 내용물 */
    if (sendmessage(sock, REQSAVE) == -1)   return -1;
    if (sendmessage(sock, content) == -1)    return -1;

    /* 결과 받기 */
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0)
        printf("저장했습니다.\n");
    else if (strcmp(result, RESNOTOPEN) == 0)
        printf("열어 둔 사물함이 없습니다.\n");
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}

/*
 * 닫기 (클라이언트)
 * 닫기 요청을 보내고 성공하면 opened를 0으로 되돌린다.
 */
int clientclose(int sock, int *opened)
{
    char result[MSGLEN];

    if (sendmessage(sock, REQCLOSE) == -1)
        return -1;

    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0) {
        printf("%d번 사물함을 닫았습니다.\n", *opened);
        *opened = 0;
    }
    else if (strcmp(result, RESNOTOPEN) == 0)
        printf("열어 둔 사물함이 없습니다.\n");
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}
