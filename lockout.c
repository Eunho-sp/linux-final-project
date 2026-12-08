/*
 * lockout.c - 비밀번호 오류 30초 잠금 타이머 (담당: B)
 *
 * access.c의 serveropen이 비밀번호를 MAXFAIL번 틀린 칸의 locksec을 LOCKOUTSEC으로 써 둔 뒤
 * 이 파일의 startlockout을 부른다. startlockout은 fork로 타이머 프로세스를 하나 만들고,
 * 타이머는 1초마다 그 칸의 locksec을 1씩 줄여 파일에 쓴다. 0이 되면 끝난다.
 *
 * 왜 프로세스인가
 *   강의자료에 시계를 읽는 함수(time)가 없다. 대신 9장 fork와 11장 sleep으로
 *   "1초마다 한 번 깨어나 숫자를 줄이는 프로세스"를 만들어 시간을 센다.
 *   남은 초가 파일에 있으므로 어느 클라이언트의 서버 프로세스든 읽어서 보여 줄 수 있다.
 *
 * 사용한 시스템 호출
 *   - fork            : 9장. 타이머 프로세스를 만든다
 *   - sleep           : 11장. 1초 기다린다
 *   - open, close     : 4장. 타이머가 자기 fd로 lockers.db를 연다
 *   - exit            : 8장. 타이머 프로세스 종료
 *   - lseek/read/write, fcntl(F_SETLKW) : common.c의 readlocker/writelocker/locklockerwait를 거친다
 *
 * 주의할 점 (구두 확인용)
 *   - 부모가 쥔 레코드 잠금은 fork로 상속되지 않는다. 타이머는 잠금 없이 시작해서
 *     쓰기 직전에만 F_SETLKW로 잠그고, 쓰고 나면 바로 푼다.
 *   - fork로 물려받은 fd는 부모와 파일 오프셋을 공유한다. 레코드 입출력이 lseek 뒤 read이므로
 *     두 프로세스가 같은 fd로 lseek을 하면 서로 어긋난다. 그래서 물려받은 fd는 닫고 새로 open한다.
 *   - server.c가 signal(SIGCHLD, SIG_IGN)을 걸어 두었고 fork한 프로세스는 이 설정을 물려받는다.
 *     그래서 타이머가 끝나도 좀비로 남지 않는다 (13장 cserver.c와 같은 원리).
 *   - 서버를 Ctrl-C로 끄면 타이머도 같은 프로세스 그룹이라 함께 끝난다. 파일에 남은 locksec은
 *     다음 서버 시작 때 initdb(common.c)가 0으로 되돌린다.
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include "locker.h"

/*
 * 타이머 프로세스 본문
 * 1초마다: 잠금(기다림) -> 읽기 -> locksec 1 감소 -> 쓰기 -> 해제. locksec이 0이 되면 끝낸다.
 */
static void runtimer(int id)
{
    int           fd;
    struct locker record;

    fd = open(DBFILE, O_RDWR);   /* 타이머 전용 fd */
    if (fd == -1)
        exit(1);

    while (1) {
        sleep(1);

        if (locklockerwait(fd, id) == -1)
            break;
        if (readlocker(fd, id, &record) == -1) {
            unlocklocker(fd, id);
            break;
        }
        if (record.locksec > 0)
            record.locksec--;
        writelocker(fd, id, &record);
        unlocklocker(fd, id);

        if (record.locksec == 0)
            break;
    }

    close(fd);
    exit(0);
}

/*
 * 타이머 시작
 * sock : 클라이언트 소켓. 타이머는 쓰지 않으므로 닫는다
 * fd   : 서버 자식 프로세스의 lockers.db fd. 오프셋을 공유하므로 타이머에서는 닫고 새로 연다
 * id   : 잠긴 사물함 번호
 * 부모에서 0, fork 실패 -1. 자식(타이머)은 돌아오지 않고 exit한다.
 * 호출하는 쪽은 id번 레코드의 잠금을 푼 뒤에 불러야 한다. 타이머가 1초 뒤 그 칸을 잠그기 때문이다.
 */
int startlockout(int sock, int fd, int id)
{
    pid_t pid;

    pid = fork();
    if (pid == -1)
        return -1;
    if (pid != 0)
        return 0;               /* 부모: 바로 돌아가 클라이언트 요청을 계속 처리한다 */

    /* ---- 여기부터 타이머 프로세스 ---- */
    close(sock);
    close(fd);
    runtimer(id);               /* 돌아오지 않는다 */
    return 0;
}
