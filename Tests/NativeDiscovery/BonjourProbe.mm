#import <Foundation/Foundation.h>
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

extern "C" void CaseRoomPublish(int, const char *);
extern "C" void CaseRoomScan(void);
extern "C" int CaseRoomRead(void *, int);
extern "C" void CaseRoomReset(void);

static void Tick(void) {
    @autoreleasepool {
        [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.03]];
    }
}

static int Publish(const char *initial, const char *updated) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in endpoint = {};
    endpoint.sin_family = AF_INET;
    endpoint.sin_len = sizeof(endpoint);
    endpoint.sin_addr.s_addr = htonl(INADDR_ANY);
    socklen_t size = sizeof(endpoint);
    if (fd < 0 || bind(fd, (sockaddr *)&endpoint, size) || listen(fd, 8) ||
        getsockname(fd, (sockaddr *)&endpoint, &size)) { perror("TCP listener"); return 2; }
    int port = ntohs(endpoint.sin_port);
    CaseRoomPublish(port, initial);
    printf("%d\n", port);
    fflush(stdout);
    if (fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK) < 0) { perror("stdin"); return 2; }
    for (;;) {
        Tick();
        char command;
        ssize_t n = read(STDIN_FILENO, &command, 1);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EWOULDBLOCK || errno == EINTR) continue;
            perror("stdin"); return 2;
        }
        if (command == 'u') CaseRoomPublish(port, updated);
        if (command == 's') break;
    }
    CaseRoomReset();
    // Allow NSNetService to deregister and deliver its mDNS goodbye before process exit.
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:1.25];
    while ([deadline timeIntervalSinceNow] > 0) Tick();
    close(fd);
    return 0;
}

static int Browse(int port, const char *expected, double seconds) {
    CaseRoomScan();
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while ([deadline timeIntervalSinceNow] > 0) {
        Tick();
        char bytes[1025];
        int n;
        while ((n = CaseRoomRead(bytes, sizeof(bytes) - 1)) > 0) {
            bytes[n] = 0;
            char *first = strchr(bytes, '|');
            if (!first) continue;
            *first++ = 0;
            char *second = strchr(first, '|');
            if (!second) continue;
            *second++ = 0;
            in_addr ip;
            char *end;
            long foundPort = strtol(first, &end, 10);
            if (inet_pton(AF_INET, bytes, &ip) == 1 && !*end && foundPort == port && strcmp(second, expected) == 0) {
                puts(bytes);
                CaseRoomReset(); Tick();
                return 0;
            }
        }
    }
    CaseRoomReset(); Tick();
    return 3;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc == 4 && strcmp(argv[1], "publish") == 0) return Publish(argv[2], argv[3]);
        if (argc == 5 && strcmp(argv[1], "browse") == 0) return Browse(atoi(argv[2]), argv[3], atof(argv[4]));
        return 2;
    }
}
