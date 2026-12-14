/*
 * locker.h - 사물함 관리 시스템 공통 헤더 (담당: B)
 *
 * 모든 .c 파일이 이 헤더를 include 한다.
 * 내용: 파일 이름, 크기 상수, 레코드 구조체, 요청 종류, 결과 코드, 함수 선언
 */

#ifndef LOCKERH
#define LOCKERH

/* ---------- 파일 이름 ---------- */
#define DBFILE      "lockers.db"   /* 사물함 레코드를 저장하는 파일 (4장 레코드 입출력) */
#define SOCKETFILE  "locker_socket"  /* 유닉스 도메인 소켓 주소로 쓰는 파일 (13장). .gitignore와 같은 이름 */

/* ---------- 크기 상수 (14절 "정할 것": A와 확정 후 수정) ---------- */
#define LOCKERCOUNT  10   /* 기본 사물함 수. 서버 실행 인자로 받기로 하면 server.c에서 덮어쓴다 */
#define PASSWORDLEN  16   /* 비밀번호 최대 글자 수 (NULL 문자 제외) */
#define CONTENTLEN   64   /* 내용물 최대 글자 수 (NULL 문자 제외) */
#define MSGLEN      256   /* 소켓으로 주고받는 메시지 한 개의 최대 길이 */

/* ---------- 추가 기능 상수 ---------- */
#define MAXFAIL      3    /* 비밀번호 연속 실패 허용 횟수. 이만큼 틀리면 사물함이 잠긴다 (lockout.c) */
#define LOCKOUTSEC  30    /* 비밀번호 오류로 잠기는 시간(초) */
#define TYPENORMAL   0    /* 충전 종류: 일반 충전 */
#define TYPEFAST     1    /* 충전 종류: 급속 충전 */
#define CHARGEMAX    100  /* 충전율 최대값(%). 이 값이 되면 충전을 멈춘다 (charge.c, A 추가) */
#define CHARGENORMAL 1    /* 일반 충전 칸이 1초에 오르는 충전율(%) */
#define CHARGEFAST   2    /* 급속 충전 칸이 1초에 오르는 충전율(%) */

/* ---------- 레코드 구조체 (가이드 5절) ----------
 * lockers.db 안에 이 구조체가 사물함 수만큼 연속으로 저장된다.
 * n번 사물함은 파일의 (n-1) * sizeof(struct locker) 위치에 있다.
 * 필드를 추가하면 레코드 크기가 바뀌므로 기존 lockers.db를 지우고 다시 만들어야 한다.
 */
struct locker {
    int  id;                          /* 사물함 번호, 1부터 시작 */
    int  inuse;                      /* 0: 빈 칸, 1: 사용 중. 물건 없이 닫으면 0으로 돌아간다 (반납) */
    int  type;                       /* TYPENORMAL / TYPEFAST. initdb가 앞 절반을 일반, 뒤 절반을 급속으로 정한다 */
    int  failcount;                  /* 비밀번호 연속 실패 횟수. 열기에 성공하면 0으로 돌아간다 */
    int  locksec;                    /* 남은 잠금 초. 0이면 잠기지 않음. lockout.c의 타이머 프로세스가 1초마다 줄인다 */
    int  charge;                     /* 충전율 0~CHARGEMAX(%). 내용물을 저장할 때 정하고, charge.c의 충전 프로세스가 1초마다 올린다 (A 추가) */
    char password[PASSWORDLEN + 1];  /* 비밀번호 문자열 (+1은 NULL 문자 자리) */
    char content[CONTENTLEN + 1];    /* 내용물 문자열 */
};

/* ---------- 요청 종류 (가이드 7절) ----------
 * 클라이언트가 서버로 가장 먼저 보내는 문자열.
 * server.c의 요청 분기에서 strcmp로 비교한다.
 */
#define REQLIST    "LIST"    /* 조회        (list.c)   */
#define REQASSIGN  "ASSIGN"  /* 사물함 사용 (assign.c). 메뉴 이름은 "사용", 코드 이름은 처음 정한 assign 그대로 */
#define REQOPEN    "OPEN"    /* 물건 찾기   (access.c). 메뉴 이름은 "찾기", 코드 이름은 open 그대로 */
#define REQSAVE    "SAVE"    /* 내용물 저장 (access.c) */
#define REQCLOSE   "CLOSE"   /* 닫기        (access.c) */
#define REQCHANGEPW "CHANGEPW" /* 비밀번호 변경 (password.c). 연 상태에서만 */
#define REQQUIT    "QUIT"    /* 종료        (server.c) */

/* ---------- 결과 코드 (가이드 7절) ----------
 * 서버가 요청 처리 후 가장 먼저 보내는 문자열.
 */
#define RESOK             "OK"             /* 성공 */
#define RESBADID          "BADID"          /* 사물함 번호가 범위 밖 */
#define RESASSIGNED       "ASSIGNED"       /* 사용: 이미 사용 중인 칸 (누가 쓰고 있거나, 지금 다른 사용자가 고른 칸) */
#define RESEMPTY          "EMPTY"          /* 찾기: 아무도 쓰지 않는 빈 칸 */
#define RESBUSY           "BUSY"           /* 열기: 다른 사용자가 사용 중 (잠금 실패) */
#define RESWRONGPASSWORD  "WRONGPASSWORD"  /* 열기: 비밀번호 틀림 */
#define RESNOTOPEN        "NOTOPEN"        /* 저장/닫기: 열어 둔 사물함이 없음 */
#define RESALREADYOPEN    "ALREADYOPEN"    /* 열기: 이미 다른 칸을 열어 둔 상태 (가이드 8절) */
#define RESTOOLONG        "TOOLONG"        /* 할당/변경: 비밀번호가 PASSWORDLEN보다 김 */
#define RESLOCKED         "LOCKED"         /* 열기: 비밀번호 오류로 잠긴 칸. 이어서 남은 초가 문자열로 온다 */
#define RESBADLENGTH      "BADLENGTH"      /* 사용: 비밀번호 자릿수가 서버 설정과 다름. 뒤에 자릿수를 이어서 보낸다 (A 추가) */
#define RESCANCELED       "CANCELED"       /* 사용/찾기/변경: 비밀번호 입력에서 엔터만 쳐서 취소함. 서버는 아무것도 바꾸지 않고 잠금을 푼다 (A 추가) */
#define RESRETURNED       "RETURNED"       /* 닫기: 물건이 없어서 빈 칸으로 반납됨 (A 추가) */

/* 여러 줄 응답(조회)의 마지막에 보내는 끝 표시 */
#define RESEND  "END"

/* ---------- common.c: 공통 함수 (가이드 6절) ---------- */

/* 메시지 송수신. 성공 0, 실패(상대가 끊김 등) -1 */
int sendmessage(int sock, const char *message);
int recvmessage(int sock, char *buffer, int size);

/* 레코드 읽기/쓰기. id는 1부터. 성공 0, 실패 -1 */
int readlocker(int fd, int id, struct locker *locker);
int writelocker(int fd, int id, const struct locker *locker);

/* 레코드 잠금. 성공 0, 이미 다른 프로세스가 잠갔으면 -1 */
int locklocker(int fd, int id);
int unlocklocker(int fd, int id);

/* 레코드 잠금(기다림). 다른 프로세스가 풀 때까지 기다렸다가 잠근다 (F_SETLKW). 성공 0, 실패 -1 */
int locklockerwait(int fd, int id);

/* lockers.db가 없으면 빈 레코드 count개로 만든다.
 * 이미 있으면 모든 레코드의 failcount, locksec만 0으로 되돌린다 (지난 실행의 잠금 상태 정리). 성공 0, 실패 -1 */
int initdb(const char *path, int count);

/* 파일 크기를 레코드 크기로 나눠 사물함 수를 돌려준다. 실패 -1 */
int lockercount(int fd);

/* 충전 종류 이름. TYPEFAST면 "급속충전", 아니면 "일반충전" (조회·열기 출력용) */
const char *lockertypename(int type);

/* 표준 입력에서 한 줄을 읽고 끝의 개행 문자를 지운다. 성공 0, EOF -1 (클라이언트 입력용) */
int readline(char *buffer, int size);

/* ---------- access.c: 열기 / 내용물 저장 / 닫기 (담당: B) ----------
 * opened: 현재 열어 둔 사물함 번호를 담는 변수의 주소. 0이면 열어 둔 칸이 없다.
 *            server.c(자식 프로세스)와 client.c가 각자 변수를 하나 두고 주소를 넘긴다.
 * 반환값: 0 정상, -1 통신 실패(상대가 끊김) -> 호출한 쪽이 연결을 정리한다.
 */

/* 서버 쪽 */
int serveropen(int sock, int fd, int *opened);
int serversave(int sock, int fd, int *opened);
int serverclose(int sock, int fd, int *opened);

/* 열어 둔 칸을 닫는다. 물건이 없으면 빈 칸으로 반납한다. 반납했으면 1, 아니면 0 (A 추가)
 * 메시지를 보내지 않으므로 클라이언트가 끊겼을 때 server.c도 부를 수 있다. */
int closelocker(int fd, int *opened);

/* 비밀번호 비교. 일치 1, 불일치 0 */
int checkpassword(const struct locker *record, const char *password);

/* 클라이언트 쪽 */
int clientopen(int sock, int *opened);
int clientsave(int sock);
int clientclose(int sock, int *opened);

/* 물건 꺼내기: 내용물을 비우고 이어서 닫는다. 그러면 서버가 그 칸을 반납한다 (A 추가) */
int clienttakeout(int sock, int *opened);

/* ---------- password.c: 비밀번호 변경 (담당: B) ----------
 * 사물함을 연 상태에서만 허용한다. 열기에서 건 잠금을 그대로 쓴다.
 */
int serverchangepassword(int sock, int fd, int *opened);
int clientchangepassword(int sock);

/* ---------- lockout.c: 비밀번호 오류 잠금 타이머 (담당: B) ----------
 * fork로 타이머 프로세스를 만든다. 타이머는 1초마다 id번 레코드의 locksec을 1씩 줄이고
 * 0이 되면 끝난다. 부모(서버 자식 프로세스)에서 0, fork 실패 -1.
 * sock, fd는 타이머 프로세스가 닫기 위해 받는다. 잠금을 푼 뒤에 불러야 한다.
 */
int startlockout(int sock, int fd, int id);

/* ---------- list.c, assign.c: A가 자기 함수 선언을 아래에 한 줄씩 추가 ---------- */

/* 서버 쪽. 반환값은 access.c와 같다: 0 정상, -1 통신 실패 */
int serverlist(int connfd, int dbfd, int *opened);
int serverassign(int connfd, int dbfd, int *opened);

/* 클라이언트 쪽 */
int clientlist(int clientfd);
int clientassign(int clientfd, int *opened);

/* ---------- 추가 기능 (담당: A) ---------- */

/* pwconfirm.c: len자리 비밀번호를 두 번 입력받아 같으면 pw에 담는다. 첫 입력에서 자릿수를 바로 검사한다. 성공 0, 취소(엔터만 침) 1, EOF -1 (클라이언트) */
int confirmpassword(char *pw, int size, int len);

/* pwlength.c: 서버를 열 때 비밀번호 자릿수를 입력받는다 / 돌려준다 / 검사한다(맞으면 0, 다르면 -1) */
int setpwlength();
int getpwlength();
int checkpwlength(const char *pw);

/* lockernum.c: 서버를 열 때 사물함 수를 입력받아 malloc으로 만들고 path 파일에 쓴다. 성공 0, 실패 -1 */
int setlockernum(const char *path);

/* charge.c: 충전 프로세스를 fork로 만든다. 1초마다 물건이 든 칸의 충전율을 올린다. 서버에서 성공 0, 실패 -1 */
int startcharger(int listenfd);

#endif /* LOCKERH */
