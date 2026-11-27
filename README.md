# Практическая работа №9 — TCP клиент-сервер «Угадай число»

- `server.c` — многопроцессный TCP-сервер с логом в формате `<адрес клиента>:<сообщение>`
- `client.c` — TCP-клиент (интерактивный и автоматический режимы)

## Сборка и запуск
```bash
gcc -Wall -Wextra -std=c99 server.c -o server
gcc -Wall -Wextra -std=c99 client.c -o client
./server 8080
./client 127.0.0.1 8080
./client 127.0.0.1 8080 auto


