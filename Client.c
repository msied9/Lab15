/*
 * Filename:   Client.c
 * Assignment: Lab 15 - Final Project
 * Course:     CPE-2600 Systems Programming, Section 121
 * Author:     Mia Siedentopf
 */

#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

//connects, sends the account number, then sends each command and prints the reply
int main(int argc, char *argv[])
{
    const char *ip = "127.0.0.1";
    int port = 9090, opt, fd;
    struct sockaddr_in addr;
    char line[128], reply[256];
    FILE *in;

    while ((opt = getopt(argc, argv, "s:p:")) != -1) {
        if (opt == 's') {
            ip = optarg;
        } else if (opt == 'p') {
            port = atoi(optarg);
        } else {
            printf("Usage: %s [-s server_ip] [-p port]\n", argv[0]);
            return 1;
        }
    }

    fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, ip, &addr.sin_addr);
    if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0) {
        perror("connect");
        return 1;
    }
    in = fdopen(fd, "r");

    printf("Enter your account number: ");           // like Lab 14
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || write(fd, line, strlen(line)) < 0 ||
        !fgets(reply, sizeof reply, in)) {
        return 1;
    }
    printf("%s", reply);
    if (strncmp(reply, "OK", 2) != 0) {
        return 1;
    }

    printf("Commands: deposit AMT, withdraw AMT, balance, quit\n");
    for (;;) {
        printf("bank> ");
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin)) {
            strcpy(line, "quit\n");
        }
        if (write(fd, line, strlen(line)) < 0) {
            break;
        }
        if (strncmp(line, "quit", 4) == 0) {
            break;
        }
        if (!fgets(reply, sizeof reply, in)) {
            printf("Server closed the connection.\n");
            break;
        }
        printf("%s", reply);
    }
    fclose(in);
    return 0;
}