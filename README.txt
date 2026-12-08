사물함 관리 시스템

컴파일 (서버와 클라이언트를 따로 만든다)

gcc -o server server.c common.c list.c assign.c access.c password.c lockout.c
gcc -o client client.c common.c list.c assign.c access.c password.c lockout.c

실행 (같은 디렉터리에서 실행한다)

터미널 1 : ./server
터미널 2 : ./client
터미널 3 : ./client
