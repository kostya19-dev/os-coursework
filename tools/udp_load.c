#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <sys/socket.h>
#include <poll.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <signal.h>

static volatile sig_atomic_t stop_requested;
static void on_stop(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static uint64_t now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) {
        perror("Часы");
        exit(1);
    }
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}
static unsigned long number(const char *s, unsigned long low, unsigned long high)
{
    char *end;
    unsigned long n;
    errno = 0;
    n = strtoul(s, &end, 10);
    if (errno || *end || !*s || *s == '-' || n < low || n > high) {
        fprintf(stderr, "Недопустимое число: %s\n", s);
        exit(2);
    }
    return n;
}
int main(int argc, char **argv)
{
    int fd, receive;
    struct sockaddr_in addr = { .sin_family = AF_INET };
    unsigned long count = 0, size = 0, pause_us = 0, seconds = 0;
    unsigned char buffer[65536] = {0};
    uint64_t start, completed = 0, bytes = 0;
    if (argc == 4 && strcmp(argv[1], "receive") == 0) {
        receive = 1;
        addr.sin_port = htons((uint16_t)number(argv[2], 1024, 65535));
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        seconds = number(argv[3], 1, 3600);
    } else if (argc == 7 && strcmp(argv[1], "send") == 0) {
        receive = 0;
        if (inet_pton(AF_INET, argv[2], &addr.sin_addr) != 1) {
            fprintf(stderr, "Некорректный адрес IPv4.\n");
            return 2;
        }
        addr.sin_port = htons((uint16_t)number(argv[3], 1024, 65535));
        count = number(argv[4], 1, 100000000);
        size = number(argv[5], 1, 1400);
        pause_us = number(argv[6], 0, 1000000);
    } else {
        fprintf(stderr, "Приём: %s receive порт секунды\n"
                        "Передача: %s send IPv4 порт число размер пауза_мкс\n", argv[0], argv[0]);
        return 2;
    }
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("Создание сокета"); return 1; }
    if (receive ? bind(fd, (struct sockaddr *)&addr, sizeof(addr)) :
                  connect(fd, (struct sockaddr *)&addr, sizeof(addr))) {
        perror("Настройка сокета"); close(fd); return 1;
    }
    if (receive) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_stop;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);
    }
    start = now_ns();
    if (receive) {
        const uint64_t deadline = start + (uint64_t)seconds * 1000000000;
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        printf("Приёмник готов, порт %u.\n", ntohs(addr.sin_port));
        fflush(stdout);
        for (;;) {
            uint64_t now = now_ns();
            int result, wait_ms;
            ssize_t got;
            if (now >= deadline || stop_requested) break;
            wait_ms = (int)((deadline - now + 999999) / 1000000);
            result = poll(&pfd, 1, wait_ms);
            if (result < 0 && errno == EINTR) continue;
            if (result < 0) { perror("Ожидание пакета"); close(fd); return 1; }
            if (!result) continue;
            if (!(pfd.revents & POLLIN)) {
                fprintf(stderr, "Ошибка приёмного сокета.\n"); close(fd); return 1;
            }
            got = recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (got < 0) { perror("Приём"); close(fd); return 1; }
            ++completed;
            bytes += (uint64_t)got;
        }
    } else {
        for (unsigned long i = 0; i < count; ++i) {
            ssize_t sent;
            do { sent = send(fd, buffer, size, 0); } while (sent < 0 && errno == EINTR);
            if (sent < 0) { perror("Передача"); close(fd); return 1; }
            ++completed;
            bytes += (uint64_t)sent;
            if (pause_us && i + 1 < count) {
                uint64_t target = start + (uint64_t)(i + 1) * pause_us * 1000;
                struct timespec t = { .tv_sec = (time_t)(target / 1000000000),
                                     .tv_nsec = (long)(target % 1000000000) };
                int error;
                do { error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL); }
                while (error == EINTR);
                if (error) { fprintf(stderr, "Ожидание: %s\n", strerror(error)); close(fd); return 1; }
            }
        }
    }
    printf("%s: %" PRIu64 "; байт: %" PRIu64 "; время: %.6f с.\n",
           receive ? "Принято" : "Передано", completed, bytes,
           (double)(now_ns() - start) / 1e9);
    close(fd);
    return 0;
}
