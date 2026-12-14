/*
 * access.c - 사물함 열기 / 내용물 저장 / 닫기 (담당: B)
 *
 * 한 파일 안에 서버 쪽 함수(server_*)와 클라이언트 쪽 함수(client_*)를 함께 둔다.
 * 요청과 응답 순서는 가이드 7절, 잠금 규칙은 8절을 따른다.
 *
 * 메시지 순서
 *   열기  : 번호를 먼저 보내 검사받고, 통과했을 때만 비밀번호를 보낸다 (A 수정, assign.c와 같은 방식)
 *        1) C -> S : REQOPEN, 번호
 *           S -> C : RESOK (비밀번호를 보내도 됨)
 *                  | RESBADID | RESEMPTY | RESBUSY | RESALREADYOPEN
 *                  | RESLOCKED + 남은 잠금 초
 *        2) C -> S : 비밀번호                       (1에서 RESOK를 받았을 때만)
 *           S -> C : RESOK + 충전 종류 + 내용물 + 충전율
 *                  | RESCANCELED                    (비밀번호 대신 빈 문자열이 옴: 엔터만 쳐서 취소)
 *                  | RESWRONGPASSWORD + 남은 시도 횟수
 *                  | RESLOCKED + 남은 잠금 초       (방금 틀려서 잠긴 경우)
 *   저장  : C -> S : REQSAVE, 내용물, 충전율
 *           S -> C : RESOK | RESNOTOPEN
 *   닫기  : C -> S : REQCLOSE
 *           S -> C : RESOK | RESRETURNED | RESNOTOPEN
 *
 * 메뉴 이름 (A 수정)
 *   열기는 메뉴에서 "물건 찾기"로 보인다. 처음 쓰는 사람은 "사물함 사용"(assign.c)으로 들어오는데,
 *   거기서도 성공하면 잠금을 쥔 채 opened에 번호를 적으므로 열기에 성공한 것과 같은 상태가 된다.
 *   그래서 저장 / 닫기 / 비밀번호 변경은 어느 쪽으로 들어왔든 똑같이 동작한다.
 *
 * 자동 반납 (A 추가)
 *   닫을 때 물건이 없으면 그 칸을 빈 칸으로 되돌린다 (closelocker).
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
 *   1. 번호만 받는다. 비밀번호는 이 칸에 찾을 물건이 있다고 답한 뒤에 온다
 *   2. 이미 열어 둔 칸이 있으면 거절 (같은 프로세스는 자기 잠금을 다시 걸 수 있어 막아야 한다: 8절)
 *   3. 번호 범위 검사
 *   4. 잠금 시도. 실패하면 "사용 중"
 *   5. 레코드를 읽어 빈 칸 / 잠김 검사. 실패하면 잠금을 풀고 거절
 *      - 잠긴 칸(locksec > 0)은 남은 초를 함께 보낸다
 *   6. 통과하면 RESOK를 보내고, 잠금을 쥔 채로 비밀번호를 기다린다
 *      - 빈 칸이나 사용 중인 칸에서 비밀번호까지 입력하게 하지 않으려고 번호부터 검사한다
 *      - 사용자가 비밀번호를 치는 동안 이 칸은 다른 사용자에게 "사용 중"으로 보인다
 *   7. 비밀번호 검사. 틀리면 failcount를 올려 저장하고, MAXFAIL이면 잠그고 타이머를 띄운다. 잠금을 풀고 거절
 *   8. 성공: failcount를 0으로 되돌리고, opened에 번호를 기억하고 RESOK, 충전 종류, 내용물을 보낸다. 잠금은 유지
 */
int serveropen(int sock, int fd, int *opened)
{
    char          charge[MSGLEN];    /* 성공 시 보낼 충전율 문자열 */
    char          number[MSGLEN];   /* 번호는 문자열로 받아 atoi로 바꾼다 */
    char          password[MSGLEN];
    char          seconds[MSGLEN];  /* 남은 초 / 남은 시도 횟수를 문자열로 보낼 때 쓴다 */
    int           id;
    struct locker record;             /* 파일에서 읽은 사물함 레코드 */

    /* 1. 번호 받기 */
    if (recvmessage(sock, number, sizeof(number)) == -1)
        return -1;
    id = atoi(number);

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

    /* 6. 찾을 물건이 있는 칸: 비밀번호를 보내라고 알리고, 잠금을 쥔 채로 기다린다.
     *    여기서 -1이면 비밀번호를 치다가 끊긴 것이다. 레코드는 고친 것이 없고,
     *    잠금은 이 프로세스가 끝나면서 파일을 닫을 때 저절로 풀린다 */
    if (sendmessage(sock, RESOK) == -1)
        return -1;
    if (recvmessage(sock, password, sizeof(password)) == -1)
        return -1;

    /* 엔터만 쳐서 취소한 경우: 틀린 횟수로 세지 않고 잠금만 푼다 (A 추가) */
    if (password[0] == '\0') {
        unlocklocker(fd, id);
        return sendmessage(sock, RESCANCELED);
    }

    /* 7. 비밀번호 검사 */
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

    /* 8. 성공: 실패 횟수를 되돌리고(잠금을 쥔 상태라 바로 써도 된다), 잠금을 유지한 채 번호를 기억한다 */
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
 * 열어 둔 칸 닫기 + 자동 반납 (A 추가)
 * 닫는 순간 물건이 없으면(content가 빈 문자열) 그 칸을 빈 칸으로 되돌린다.
 * 물건을 찾아간 사물함은 더 쓸 일이 없으므로 다음 사람이 쓸 수 있게 하는 것이다.
 *   - 물건 있음: 레코드는 그대로 두고 잠금만 푼다 (주인이 나중에 다시 찾으러 온다)
 *   - 물건 없음: inuse를 0으로, 비밀번호·충전율·실패 횟수를 지운 뒤 잠금을 푼다
 * 잠금을 쥔 상태에서 고쳐 쓰고 그 다음에 풀어야 한다. 먼저 풀면 그 사이에 다른 사용자가 이 칸을 집을 수 있다.
 * 메시지를 보내지 않는다. 그래서 닫기 요청(serverclose)뿐 아니라, 클라이언트가
 * 열어 둔 채 끊겼을 때 server.c가 정리용으로도 부른다.
 * 반환값: 1 반납함, 0 반납하지 않음(물건이 있거나 열어 둔 칸이 없음)
 */
int closelocker(int fd, int *opened)
{
    int           returned = 0;
    struct locker record;

    if (*opened == 0)
        return 0;

    if (readlocker(fd, *opened, &record) == 0 && record.content[0] == '\0') {
        record.inuse       = 0;
        record.failcount   = 0;
        record.charge      = 0;
        record.password[0] = '\0';
        if (writelocker(fd, *opened, &record) == 0)
            returned = 1;
    }

    unlocklocker(fd, *opened);
    *opened = 0;

    return returned;
}

/*
 * 닫기 (서버)
 * 열기에서 건 잠금을 풀고 opened를 0으로 되돌린다. (closelocker)
 * 물건이 없어서 반납됐으면 RESRETURNED, 물건이 남아 있으면 RESOK를 보낸다.
 */
int serverclose(int sock, int fd, int *opened)
{
    if (*opened == 0)
        return sendmessage(sock, RESNOTOPEN);

    if (closelocker(fd, opened) == 1)
        return sendmessage(sock, RESRETURNED);

    return sendmessage(sock, RESOK);
}

/* ===================== 클라이언트 쪽 ===================== */

/*
 * 열기 (클라이언트)
 * 번호를 먼저 보내 검사받고, 통과하면 비밀번호를 입력받아 보낸다. 결과에 따라 메시지를 출력한다.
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

    /* 번호만 먼저 입력받아 보낸다: REQOPEN, 번호 */
    printf("물건을 찾을 사물함 번호: ");
    if (readline(number, sizeof(number)) == -1)
        return -1;

    if (sendmessage(sock, REQOPEN) == -1)   return -1;
    if (sendmessage(sock, number) == -1)    return -1;

    /* 이 번호에 찾을 물건이 있는지 결과 받기 */
    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    /* 찾을 수 있는 칸(RESOK)일 때만 비밀번호를 입력받아 보내고, 두 번째 결과를 받는다.
     * 빈 칸 / 사용 중 / 잠김 / 없는 번호는 비밀번호를 묻지 않고 아래에서 안내만 한다 */
    if (strcmp(result, RESOK) == 0) {
        printf("비밀번호 (취소는 엔터): ");
        if (readline(password, sizeof(password)) == -1)
            return -1;
        /* 엔터만 쳤으면 빈 문자열이 그대로 간다. 서버가 그걸 취소로 보고 잠금을 푼다 */
        if (sendmessage(sock, password) == -1)
            return -1;
        if (recvmessage(sock, result, sizeof(result)) == -1)
            return -1;
    }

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
    else if (strcmp(result, RESCANCELED) == 0)
        printf("취소했습니다.\n");
    else if (strcmp(result, RESBADID) == 0)
        printf("없는 사물함 번호입니다.\n");
    else if (strcmp(result, RESEMPTY) == 0)
        printf("비어 있는 사물함입니다. 찾을 물건이 없습니다.\n");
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
 * 내용물 저장 = 물건 넣기 (클라이언트)
 * 내용물을 입력받아 보낸다. 열어 둔 사물함에만 저장된다.
 * "사물함 사용"(assign.c의 clientassign)이 비밀번호를 정한 직후에 부른다.
 */
int clientsave(int sock)
{
    char content[MSGLEN];
    char charge[MSGLEN];     /* 넣는 물건의 현재 충전율 (문자열 그대로 보낸다) */
    char result[MSGLEN];

    /* 물건 이름은 받자마자 길이를 검사한다 (A 추가).
     * content 칸은 CONTENTLEN(64)바이트인데 한글은 한 글자가 3바이트라 21자쯤 들어간다.
     * 넘치는 채로 보내면 서버가 말없이 잘라 저장하고, 글자 중간에서 잘리면 깨져 보인다.
     * 그래서 넘치면 보내지 않고 다시 입력받는다. strlen은 글자 수가 아니라 바이트 수를 돌려준다 */
    while (1) {
        printf("넣을 물건 (20자 내외): ");
        if (readline(content, sizeof(content)) == -1)
            return -1;
        if (strlen(content) <= CONTENTLEN)
            break;
        printf("물건 이름이 너무 깁니다. 20자 내외로 입력해 주세요.\n");
    }

    /* 물건을 넣을 때만 현재 충전율을 묻는다. 꺼낼 때(빈 줄)는 0으로 보낸다 */
    strcpy(charge, "0");
    while (content[0] != '\0') {
        printf("소지한 기기의 배터리 잔량 (0~%d): ", CHARGEMAX);
        if (readline(charge, sizeof(charge)) == -1)
            return -1;
        /* 첫 글자가 숫자인지부터 본다. atoi는 숫자가 아닌 글자를 0으로 바꾸기 때문에
         * 이 검사가 없으면 "abc"나 빈 줄이 0%로 들어간다 (A 추가) */
        if (charge[0] >= '0' && charge[0] <= '9' && atoi(charge) <= CHARGEMAX)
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

    if (strcmp(result, RESOK) == 0) {
        if (content[0] == '\0')
            printf("물건을 넣지 않았습니다.\n");
        else
            printf("물건을 넣었습니다. 충전을 시작합니다.\n");
    }
    else if (strcmp(result, RESNOTOPEN) == 0)
        printf("열어 둔 사물함이 없습니다.\n");
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}

/*
 * 물건 꺼내기 (클라이언트, A 추가)
 * "물건 찾기"로 연 사물함에서 물건을 꺼낸다. 묻는 것 없이 바로 꺼내고 사물함까지 닫는다.
 *
 * 서버에 새 요청을 만들지 않고 있던 요청 두 개를 이어서 보낸다.
 *   1. REQSAVE에 빈 내용물을 보낸다 -> 서버가 content를 빈 문자열로 덮어쓴다 (물건이 없어짐)
 *   2. REQCLOSE를 보낸다           -> 물건이 없으므로 서버가 빈 칸으로 반납한다 (closelocker)
 * 그래서 서버 쪽 코드는 고칠 것이 없다.
 */
int clienttakeout(int sock, int *opened)
{
    char result[MSGLEN];

    /* 요청 보내기: REQSAVE, 빈 내용물, 충전율 0 */
    if (sendmessage(sock, REQSAVE) == -1)   return -1;
    if (sendmessage(sock, "") == -1)         return -1;
    if (sendmessage(sock, "0") == -1)        return -1;

    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) != 0) {
        printf("열어 둔 사물함이 없습니다.\n");
        return 0;
    }

    printf("물건을 꺼냈습니다.\n");

    /* 이어서 닫는다. 물건이 없으니 반납되었다는 안내가 나온다 */
    return clientclose(sock, opened);
}

/*
 * 닫기 (클라이언트)
 * 닫기 요청을 보내고 성공하면 opened를 0으로 되돌린다.
 * 성공 응답은 두 가지다: RESOK(물건이 남아 있음), RESRETURNED(물건이 없어 반납됨).
 */
int clientclose(int sock, int *opened)
{
    char result[MSGLEN];

    if (sendmessage(sock, REQCLOSE) == -1)
        return -1;

    if (recvmessage(sock, result, sizeof(result)) == -1)
        return -1;

    if (strcmp(result, RESOK) == 0) {
        printf("%d번 사물함을 닫았습니다. 물건은 '물건 찾기'에서 번호와 비밀번호로 찾을 수 있습니다.\n", *opened);
        *opened = 0;
    }
    else if (strcmp(result, RESRETURNED) == 0) {
        /* 물건 없이 닫음: 서버가 이 칸을 빈 칸으로 되돌렸다 (closelocker) */
        printf("%d번 사물함을 닫았습니다. 물건이 없어 사물함을 반납했습니다.\n", *opened);
        *opened = 0;
    }
    else if (strcmp(result, RESNOTOPEN) == 0)
        printf("열어 둔 사물함이 없습니다.\n");
    else
        printf("알 수 없는 응답: %s\n", result);

    return 0;
}
