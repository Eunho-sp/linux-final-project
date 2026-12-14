/*
 * access.c - 사물함 열기 / 내용물 저장 / 닫기 (담당: B)
 *
 * 한 파일 안에 서버 쪽 함수(server_*)와 클라이언트 쪽 함수(client_*)를 함께 둔다.
 * 요청과 응답 순서는 가이드 7절, 잠금 규칙은 8절을 따른다.
 *
 * 메시지 순서
 *   열기  : C -> S : REQOPEN, 번호, 비밀번호
 *           S -> C : RESOK + 충전 종류 + 내용물 + 충전율
 *                  | RESWRONGPASSWORD + 남은 시도 횟수
 *                  | RESLOCKED + 남은 잠금 초
 *                  | RESBADID | RESEMPTY | RESBUSY | RESALREADYOPEN
 *   저장  : C -> S : REQSAVE, 내용물, 충전율
 *           S -> C : RESOK | RESNOTOPEN
 *   닫기  : C -> S : REQCLOSE
 *           S -> C : RESOK | RESNOTOPEN
 *
 * 잠금 흐름 (8절)
 *   열기에서 locklocker 성공 -> 닫기(또는 자식 프로세스 종료)까지 잠금 유지
 *   저장은 열기에서 건 잠금을 그대로 쓴다
 *   닫기에서 unlocklocker
 *
 * 비밀번호 오류 잠금 (추가 기능)
 *   틀릴 때마다 레코드의 failcount를 1 올려 저장한다. MAXFAIL에 닿으면 locksec을 LOCKOUTSEC으로
 *   놓고 lockout.c의 타이머 프로세스를 띄운다. locksec이 0보다 큰 칸은 비밀번호가 맞아도 거절한다.
 *
 * 사용한 함수: common.c의 공통 함수, lockout.c의 startlockout, strcmp/strncpy (3장), printf/sprintf (7장)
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
 *   5. 레코드를 읽어 빈 칸 / 잠김 / 비밀번호 검사. 실패하면 잠금을 풀고 거절
 *      - 잠긴 칸(locksec > 0)은 남은 초를 함께 보낸다
 *      - 비밀번호가 틀리면 failcount를 올려 저장하고, MAXFAIL이면 잠그고 타이머를 띄운다
 *   6. 성공: failcount를 0으로 되돌리고, opened에 번호를 기억하고 RESOK, 충전 종류, 내용물을 보낸다. 잠금은 유지
 */
int serveropen(int sock, int fd, int *opened)
{
    char          charge[MSGLEN];    /* 성공 시 보낼 충전율 문자열 */
    char          number[MSGLEN];   /* 번호는 문자열로 받아 atoi로 바꾼다 */
    char          password[MSGLEN];
    char          seconds[MSGLEN];  /* 남은 초 / 남은 시도 횟수를 문자열로 보낼 때 쓴다 */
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

    /* 잠긴 칸: 비밀번호를 보지 않고 거절한다. 남은 초는 타이머 프로세스가 1초마다 줄여 둔 값이다 */
    if (record.locksec > 0) {
        unlocklocker(fd, id);
        sprintf(seconds, "%d", record.locksec);
        if (sendmessage(sock, RESLOCKED) == -1)
            return -1;
        return sendmessage(sock, seconds);
    }

    if (!checkpassword(&record, password)) {
        record.failcount++;

        if (record.failcount >= MAXFAIL) {
            /* MAXFAIL번째 실패: 잠금 시작. 횟수는 0으로 돌리고 남은 초를 LOCKOUTSEC으로 놓는다 */
            record.failcount = 0;
            record.locksec   = LOCKOUTSEC;
            writelocker(fd, id, &record);
            unlocklocker(fd, id);
            /* 잠금을 푼 뒤에 타이머를 띄운다. 타이머는 자기 fd로 1초마다 locksec을 줄인다 (lockout.c) */
            startlockout(sock, fd, id);
            sprintf(seconds, "%d", LOCKOUTSEC);
            if (sendmessage(sock, RESLOCKED) == -1)
                return -1;
            return sendmessage(sock, seconds);
        }

        /* 아직 여유가 있음: 횟수만 저장하고 남은 시도 횟수를 알려 준다 */
        writelocker(fd, id, &record);
        unlocklocker(fd, id);
        sprintf(seconds, "%d", MAXFAIL - record.failcount);
        if (sendmessage(sock, RESWRONGPASSWORD) == -1)
            return -1;
        return sendmessage(sock, seconds);
    }

    /* 6. 성공: 실패 횟수를 되돌리고(잠금을 쥔 상태라 바로 써도 된다), 잠금을 유지한 채 번호를 기억한다 */
    if (record.failcount != 0) {
        record.failcount = 0;
        writelocker(fd, id, &record);
    }
    *opened = id;
    if (sendmessage(sock, RESOK) == -1)
        return -1;
    if (sendmessage(sock, lockertypename(record.type)) == -1)
        return -1;
    if (sendmessage(sock, record.content) == -1)
        return -1;
    /* 충전율도 문자열로 바꿔 보낸다. 열어 둔 동안은 충전 프로세스가 이 칸을 건너뛰므로 이 값에서 멈춰 있다 (charge.c) */
    sprintf(charge, "%d", record.charge);
    return sendmessage(sock, charge);
}

/*
 * 내용물 저장 (서버)
 * 열어 둔 사물함의 content 필드를 새 내용물로 덮어쓴다.
 * 열기에서 건 잠금을 그대로 쓰므로 여기서는 잠그지 않는다.
 */
int serversave(int sock, int fd, int *opened)
{
    char          content[MSGLEN];   /* 클라이언트가 보낸 새 내용물 */
    char          charge[MSGLEN];    /* 클라이언트가 보낸 현재 충전율 (문자열) */
    struct locker record;             /* 파일에서 읽은 사물함 레코드 */

    /* 내용물, 충전율 받기 (열린 칸이 없어도 메시지 순서를 맞추기 위해 먼저 받는다) */
    if (recvmessage(sock, content, sizeof(content)) == -1)
        return -1;
    if (recvmessage(sock, charge, sizeof(charge)) == -1)
        return -1;

    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    /* 레코드를 읽어 content만 바꿔 다시 쓴다 (id, inuse, password는 유지) */
    if (readlocker(fd, *opened, &record) == -1)
        return sendmessage(sock, RESNOTOPEN);

    strncpy(record.content, content, CONTENTLEN);
    record.content[CONTENTLEN] = '\0';   /* strncpy는 길이가 꽉 차면 NULL을 안 붙이므로 직접 붙인다 */

    /* 넣은 물건의 현재 충전율. 범위를 벗어난 값이면 0으로 둔다. 닫은 뒤부터 충전 프로세스가 올린다 (charge.c) */
    record.charge = atoi(charge);
    if (record.charge < 0 || record.charge > CHARGEMAX)
        record.charge = 0;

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
    char typename[MSGLEN];   /* 성공 시 서버가 보낸 충전 종류 이름 */
    char content[MSGLEN];    /* 성공 시 서버가 보낸 현재 내용물 */
    char charge[MSGLEN];     /* 성공 시 서버가 보낸 충전율 */
    char extra[MSGLEN];      /* 비밀번호 틀림: 남은 시도 횟수 / 잠김: 남은 초 */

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
        /* 성공이면 충전 종류, 내용물, 충전율이 한 줄씩 더 온다 */
        if (recvmessage(sock, typename, sizeof(typename)) == -1)
            return -1;
        if (recvmessage(sock, content, sizeof(content)) == -1)
            return -1;
        if (recvmessage(sock, charge, sizeof(charge)) == -1)
            return -1;
        *opened = atoi(number);
        printf("%d번 사물함(%s)을 열었습니다.\n", *opened, typename);
        printf("현재 내용물: %s\n", content[0] == '\0' ? "(비어 있음)" : content);
        if (content[0] != '\0')      /* 물건이 있을 때만 충전율을 보여 준다 */
            printf("충전율: %s%%\n", charge);
    }
    else if (strcmp(result, RESBADID) == 0)
        printf("없는 사물함 번호입니다.\n");
    else if (strcmp(result, RESEMPTY) == 0)
        printf("할당되지 않은 사물함입니다.\n");
    else if (strcmp(result, RESBUSY) == 0)
        printf("다른 사용자가 사용 중인 사물함입니다.\n");
    else if (strcmp(result, RESWRONGPASSWORD) == 0) {
        /* 남은 시도 횟수가 한 줄 더 온다 */
        if (recvmessage(sock, extra, sizeof(extra)) == -1)
            return -1;
        printf("비밀번호가 틀렸습니다. (%s회 더 틀리면 %d초 동안 잠깁니다)\n", extra, LOCKOUTSEC);
    }
    else if (strcmp(result, RESLOCKED) == 0) {
        /* 남은 잠금 초가 한 줄 더 온다 */
        if (recvmessage(sock, extra, sizeof(extra)) == -1)
            return -1;
        printf("비밀번호 오류로 잠긴 사물함입니다. %s초 후 다시 시도하세요.\n", extra);
    }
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
    char charge[MSGLEN];     /* 넣는 물건의 현재 충전율 (문자열 그대로 보낸다) */
    char result[MSGLEN];

    printf("저장할 내용물 (최대 %d자, 그냥 엔터: 물건을 꺼냄): ", CONTENTLEN);
    if (readline(content, sizeof(content)) == -1)
        return -1;

    /* 물건을 넣을 때만 현재 충전율을 묻는다. 꺼낼 때(빈 줄)는 0으로 보낸다 */
    strcpy(charge, "0");
    while (content[0] != '\0') {
        printf("현재 충전율 (0~%d): ", CHARGEMAX);
        if (readline(charge, sizeof(charge)) == -1)
            return -1;
        if (atoi(charge) >= 0 && atoi(charge) <= CHARGEMAX)
            break;
        printf("0 ~ %d 사이의 숫자를 입력해 주세요.\n", CHARGEMAX);
    }

    /* 요청 보내기: REQSAVE, 내용물, 충전율 */
    if (sendmessage(sock, REQSAVE) == -1)   return -1;
    if (sendmessage(sock, content) == -1)    return -1;
    if (sendmessage(sock, charge) == -1)     return -1;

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
