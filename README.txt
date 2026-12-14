사물함 관리 시스템

컴파일 (서버와 클라이언트를 따로 만든다)

gcc -o server server.c common.c list.c assign.c access.c password.c lockout.c pwconfirm.c pwlength.c lockernum.c charge.c
gcc -o client client.c common.c list.c assign.c access.c password.c lockout.c pwconfirm.c pwlength.c lockernum.c charge.c

실행 (같은 디렉터리에서 실행한다)

터미널 1 : ./server
터미널 2 : ./client
터미널 3 : ./client

서버를 켜면 두 가지를 묻는다.

사물함 수       : 숫자를 입력하면 그 수만큼 새로 만든다. (전에 있던 내용은 지워진다)
                  그냥 엔터를 치면 전에 쓰던 사물함을 그대로 쓴다.
비밀번호 자릿수 : 1~16. 그냥 엔터를 치면 4자리.
