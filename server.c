#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MIN_NUM 1
#define MAX_NUM 100

static volatile sig_atomic_t g_running = 1;
static void on_sigint(int sig) { (void)sig; g_running = 0; }
static void on_sigchld(int sig) {
    (void)sig;
    int saved = errno;
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
    errno = saved;
}

static int send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n <= 0) { if (n == -1 && errno == EINTR) continue; return -1; }
        sent += (size_t)n;
    }
    return 0;
}

static ssize_t recv_line(int fd, char *buf, size_t max_len) {
    size_t pos = 0;
    while (pos + 1 < max_len) {
        char c;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n == 0) return (pos > 0) ? (ssize_t)pos : 0;
        if (n == -1) { if (errno == EINTR) continue; return -1; }
        if (c == '\r') continue;
        if (c == '\n') break;
        buf[pos++] = c;
    }
    buf[pos] = '\0';
    return (ssize_t)pos;
}

static void handle_client(int cfd, struct sockaddr_in caddr) {
    char ip[64];
    snprintf(ip, sizeof(ip), "%s", inet_ntoa(caddr.sin_addr));
    unsigned short cport = ntohs(caddr.sin_port);
    srand((unsigned)(time(NULL) ^ (getpid() * 2654435761U)));
    int secret = (rand() % (MAX_NUM - MIN_NUM + 1)) + MIN_NUM;

    printf("%s:Клиент подключился (порт %u)\n", ip, cport);
    printf("%s:Начата игра (загадано число в диапазоне %d..%d)\n", ip, MIN_NUM, MAX_NUM);
    fflush(stdout);

    char out[128], in[128];
    snprintf(out, sizeof(out), "RANGE %d %d\n", MIN_NUM, MAX_NUM);
    if (send_all(cfd, out, strlen(out)) == -1) goto done;

    int attempts = 0;
    while (1) {
        ssize_t r = recv_line(cfd, in, sizeof(in));
        if (r <= 0) break;
        if (strcmp(in, "QUIT") == 0) break;

        char *endp = NULL;
        long guess = strtol(in, &endp, 10);
        if (endp == in || *endp != '\0' || guess < MIN_NUM || guess > MAX_NUM) {
            printf("%s:Некорректный ввод \"%s\"\n", ip, in); fflush(stdout);
            if (send_all(cfd, "INVALID\n", 8) == -1) break;
            continue;
        }
        attempts++;
        if (guess < secret) {
            printf("%s:Попытка #%d -> %ld (ответ: больше)\n", ip, attempts, guess);
            fflush(stdout);
            if (send_all(cfd, "HIGHER\n", 7) == -1) break;
        } else if (guess > secret) {
            printf("%s:Попытка #%d -> %ld (ответ: меньше)\n", ip, attempts, guess);
            fflush(stdout);
            if (send_all(cfd, "LOWER\n", 6) == -1) break;
        } else {
            printf("%s:Попытка #%d -> %ld (ответ: угадал!)\n", ip, attempts, guess);
            fflush(stdout);
            snprintf(out, sizeof(out), "CORRECT %d\n", attempts);
            send_all(cfd, out, strlen(out));
            break;
        }
    }
done:
    printf("%s:Клиент отключился\n", ip); fflush(stdout);
    shutdown(cfd, SHUT_RDWR); close(cfd);
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Использование: %s <порт>\n", argv[0]);
        return 1;
    }
    int port = atoi(argv[1]);
    if (port <= IPPORT_RESERVED || port > 65535) {
        fprintf(stderr, "Ошибка: порт должен быть в диапазоне %d..65535\n", IPPORT_RESERVED + 1);
        return 1;
    }

    struct sigaction sa_int = {0}, sa_chld = {0}, sa_ign = {0};
    sa_int.sa_handler = on_sigint;   sigaction(SIGINT, &sa_int, NULL);
    sigaction(SIGTERM, &sa_int, NULL);
    sa_chld.sa_handler = on_sigchld; sa_chld.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sa_chld, NULL);
    sa_ign.sa_handler = SIG_IGN;     sigaction(SIGPIPE, &sa_ign, NULL);

    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd == -1) { perror("socket"); return 1; }
    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);
    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) == -1) { perror("bind"); close(sfd); return 1; }
    if (listen(sfd, 10) == -1) { perror("listen"); close(sfd); return 1; }

    printf("TCP-сервер запущен на порту %d (Ctrl+C для остановки)...\n", port);
    fflush(stdout);

    while (g_running) {
        struct sockaddr_in caddr;
        socklen_t clen = sizeof(caddr);
        int cfd = accept(sfd, (struct sockaddr *)&caddr, &clen);
        if (cfd == -1) {
            if (errno == EINTR) continue;
            perror("accept"); break;
        }
        pid_t pid = fork();
        if (pid == 0) { close(sfd); handle_client(cfd, caddr); _exit(0); }
        else if (pid > 0) { close(cfd); }
        else { perror("fork"); close(cfd); }
    }
    close(sfd);
    printf("\nСервер остановлен.\n");
    return 0;
}
