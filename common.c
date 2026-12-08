/*
 * common.c - 공통 함수 (담당: B, 가이드 6절)
 *
 * 기능 파일(list.c, assign.c, access.c)은 read/write/fcntl을 직접 부르지 않고
 * 이 파일의 함수를 쓴다.
 *
 * 사용한 시스템 호출
 *   - write, read, lseek, open, close : 4장 (레코드 단위 입출력)
 *   - fcntl (F_SETLK, F_SETLKW, struct flock) : 6장 (레코드 잠금)
 *   - fstat                            : 5장 (파일 크기)
 *   - fgets                            : 7장 (표준 입력)
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "locker.h"

/* ===================== 메시지 송수신 (가이드 7절) ===================== */

/*
 * 메시지 보내기
 * 문자열을 NULL 문자까지 포함해서 소켓에 쓴다.
 * 받는 쪽은 NULL 문자가 나올 때까지 읽으므로, NULL 문자가 메시지의 경계가 된다.
 */
int sendmessage(int sock, const char *message)
{
    int length = strlen(message) + 1;   /* +1: NULL 문자까지 보낸다 */

    if (write(sock, message, length) != length)
        return -1;
    return 0;
}

/*
 * 메시지 받기 (13장 readline 방식)
 * NULL 문자가 나올 때까지 한 글자씩 읽어 buffer에 넣는다.
 * read가 0을 돌려주면 상대가 연결을 끊은 것이므로 -1을 돌려준다.
 * size-1 글자까지만 담고, 넘치는 글자는 버린다.
 */
int recvmessage(int sock, char *buffer, int size)
{
    char ch;
    int  count = 0;

    while (1) {
        if (read(sock, &ch, 1) != 1)    /* 0: 연결 끊김, -1: 오류 */
            return -1;
        if (ch == '\0')
            break;
        if (count < size - 1)
            buffer[count++] = ch;
    }
    buffer[count] = '\0';
    return 0;
}

/* ===================== 레코드 읽기/쓰기 (4장 dbquery.c, dbupdate.c) ===================== */

/*
 * 레코드 읽기
 * id번 사물함의 위치 (id-1) * sizeof(struct locker) 로 lseek 한 뒤 레코드 하나를 읽는다.
 */
int readlocker(int fd, int id, struct locker *locker)
{
    off_t offset = (off_t)(id - 1) * sizeof(struct locker);

    if (lseek(fd, offset, SEEK_SET) == -1)
        return -1;
    if (read(fd, locker, sizeof(struct locker)) != sizeof(struct locker))
        return -1;
    return 0;
}

/*
 * 레코드 쓰기
 * readLocker와 같은 위치로 lseek 한 뒤 레코드 하나를 덮어쓴다.
 */
int writelocker(int fd, int id, const struct locker *locker)
{
    off_t offset = (off_t)(id - 1) * sizeof(struct locker);

    if (lseek(fd, offset, SEEK_SET) == -1)
        return -1;
    if (write(fd, locker, sizeof(struct locker)) != sizeof(struct locker))
        return -1;
    return 0;
}

/* ===================== 레코드 잠금 (6장 wrlock.c) ===================== */

/*
 * id번 레코드 범위에 맞는 struct flock을 채운다.
 * l_type만 호출한 쪽에서 F_WRLCK / F_UNLCK으로 바꿔 쓴다.
 */
static void setlockrange(struct flock *lock, int id)
{
    lock->l_whence = SEEK_SET;                            /* l_start의 기준: 파일 처음 */
    lock->l_start  = (off_t)(id - 1) * sizeof(struct locker); /* 레코드 시작 위치 */
    lock->l_len    = sizeof(struct locker);               /* 레코드 하나 크기만큼 */
    lock->l_pid    = 0;
}

/*
 * 잠금 시도
 * F_SETLK는 기다리지 않는다. 다른 프로세스가 이미 잠갔으면 바로 -1을 돌려준다.
 * (F_SETLKW를 쓰면 풀릴 때까지 기다리므로 "사용 중" 응답을 줄 수 없다)
 * 쓰기 잠금(F_WRLCK)이므로 한 번에 한 프로세스만 가질 수 있다.
 * 주의: 자기가 이미 잠근 레코드에 다시 걸면 성공한다. 이중 열기는 access.c에서 막는다.
 */
int locklocker(int fd, int id)
{
    struct flock lock;

    setlockrange(&lock, id);
    lock.l_type = F_WRLCK;

    if (fcntl(fd, F_SETLK, &lock) == -1)
        return -1;
    return 0;
}

/*
 * 잠금 해제
 * 같은 범위를 F_UNLCK으로 설정한다.
 */
int unlocklocker(int fd, int id)
{
    struct flock lock;

    setlockrange(&lock, id);
    lock.l_type = F_UNLCK;

    if (fcntl(fd, F_SETLK, &lock) == -1)
        return -1;
    return 0;
}

/*
 * 잠금 시도(기다림)
 * F_SETLKW는 다른 프로세스가 잠금을 풀 때까지 기다렸다가 잠근다 (6장 F_SETLKW).
 * lockout.c의 타이머 프로세스가 쓴다. 조회(list.c)가 순간적으로 잠근 칸과 겹쳐도
 * 건너뛰지 않고 기다렸다가 남은 초를 써야 하기 때문이다.
 * 열기처럼 "사용 중"으로 바로 답해야 하는 곳에서는 쓰지 않는다.
 */
int locklockerwait(int fd, int id)
{
    struct flock lock;

    setlockrange(&lock, id);
    lock.l_type = F_WRLCK;

    if (fcntl(fd, F_SETLKW, &lock) == -1)
        return -1;
    return 0;
}

/* ===================== 파일 초기화 / 사물함 수 ===================== */

/*
 * 이미 있는 lockers.db의 잠금 상태 정리
 * 서버가 30초 잠금 도중에 꺼지면 타이머 프로세스도 같이 죽어서 locksec이 0보다 큰 채로 남는다.
 * 그대로 두면 그 칸은 영원히 "잠김"이므로, 서버가 시작할 때 failcount와 locksec을 모두 0으로 되돌린다.
 * 서버 시작 시점에는 자식 프로세스가 없어 파일을 쓰는 다른 프로세스가 없으므로 잠금 없이 쓴다.
 * 레코드 크기가 다른 옛 파일이면(사물함 구조체가 바뀐 뒤 지우지 않은 경우) 읽기가 어긋나므로 -1을 돌려준다.
 */
static int resetlockouts(const char *path)
{
    int           fd;
    int           id;
    int           count;
    struct locker locker;

    fd = open(path, O_RDWR);
    if (fd == -1)
        return -1;

    count = lockercount(fd);
    for (id = 1; id <= count; id++) {
        if (readlocker(fd, id, &locker) == -1) {
            close(fd);
            return -1;
        }
        if (locker.failcount == 0 && locker.locksec == 0)
            continue;                       /* 고칠 것이 없으면 쓰지 않는다 */
        locker.failcount = 0;
        locker.locksec   = 0;
        if (writelocker(fd, id, &locker) == -1) {
            close(fd);
            return -1;
        }
    }

    close(fd);
    return 0;
}

/*
 * 파일 초기화 (4장 dbcreate.c)
 * lockers.db가 없을 때만 빈 레코드를 count개 써서 만든다.
 * O_EXCL: 파일이 이미 있으면 open이 실패한다 -> 기존 내용은 두고 잠금 상태만 정리한다(resetlockouts).
 * server.c가 시작할 때 한 번 부른다.
 *
 * 충전 종류: 앞 절반은 일반 충전, 뒤 절반은 급속 충전.
 *   count/2 는 정수 나눗셈이라 홀수면 앞 절반이 하나 적다 -> 급속 충전이 하나 많다.
 *   예) 10칸: 1~5 일반, 6~10 급속 / 7칸: 1~3 일반, 4~7 급속
 */
int initdb(const char *path, int count)
{
    int           fd;
    int           id;
    struct locker locker;

    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd == -1)
        return resetlockouts(path);   /* 이미 있는 파일: 내용은 그대로, 잠금 상태만 되돌린다 */

    for (id = 1; id <= count; id++) {
        memset(&locker, 0, sizeof(locker));   /* inuse=0, failcount=0, locksec=0, 문자열은 모두 빈 문자열 */
        locker.id   = id;
        locker.type = (id <= count / 2) ? TYPENORMAL : TYPEFAST;
        if (write(fd, &locker, sizeof(locker)) != sizeof(locker)) {
            close(fd);
            return -1;
        }
    }

    close(fd);
    return 0;
}

/*
 * 사물함 수 (4장 fsize.c)
 * fstat으로 파일 크기를 구해 레코드 크기로 나눈다.
 * 번호가 범위 안인지 검사할 때 쓴다: 1 <= id <= lockercount(fd)
 */
int lockercount(int fd)
{
    struct stat info;

    if (fstat(fd, &info) == -1)
        return -1;
    return info.st_size / sizeof(struct locker);
}

/*
 * 충전 종류 이름
 * 레코드의 type 값을 화면에 보여 줄 문자열로 바꾼다. 조회(list.c)와 열기(access.c)에서 쓴다.
 * 문자열 상수를 돌려주므로 호출한 쪽이 free하거나 고치면 안 된다.
 */
const char *lockertypename(int type)
{
    if (type == TYPEFAST)
        return "급속충전";
    return "일반충전";
}

/* ===================== 클라이언트 입력 보조 (7장 fgets) ===================== */

/*
 * 표준 입력에서 한 줄을 읽는다.
 * fgets는 개행 문자('\n')까지 buffer에 넣으므로 그 자리를 NULL 문자로 바꾼다.
 * 공백이 들어간 내용물도 한 줄 전체를 받을 수 있다.
 * 입력이 size-1 글자보다 길면 나머지는 다음 fgets에 남으므로 버린다.
 * EOF(Ctrl-D)를 만나면 -1을 돌려준다.
 */
int readline(char *buffer, int size)
{
    int i;

    if (fgets(buffer, size, stdin) == NULL)
        return -1;

    for (i = 0; buffer[i] != '\0'; i++) {
        if (buffer[i] == '\n') {
            buffer[i] = '\0';
            return 0;           /* 개행까지 다 읽었다 */
        }
    }

    /* 개행이 없다: 입력이 버퍼보다 길었으므로 남은 글자를 줄 끝까지 버린다 */
    while (1) {
        int ch = fgetc(stdin);
        if (ch == '\n' || ch == EOF)
            break;
    }
    return 0;
}
