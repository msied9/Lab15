/*
 * Filename:   Bank.c
 * Assignment: Lab 15 - Final Project
 * Course:     CPE-2600 Systems Programming, Section 121
 * Author:     Mia Siedentopf
 */

#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define START_BALANCE 1000.00
#define NUM_ACCOUNTS 5
#define MAX_CONSUMERS 8

// one request from a client (lives on the client thread's stack)
typedef struct {
    int account;          // 0 to NUM_ACCOUNTS-1
    char type;            // ex: 'd' deposit
    double amount;
    int client;           // client number
    char reply[128];      // answer filled in by the consumer
    sem_t done;           // consumer posts this when the reply is ready
} request_t;

static int port = 9090;
static int num_consumers = 2;
static int buf_size = 8;
static int status_secs = 10;

//shared data
static request_t **buffer;                 //circular buffer of requests
static int in_idx = 0, out_idx = 0;
static sem_t empty_slots, full_slots;      //free slots / filled slots
static pthread_mutex_t buf_lock = PTHREAD_MUTEX_INITIALIZER;

static double balance[NUM_ACCOUNTS];
static pthread_mutex_t bank_lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *logf;
static int next_client = 0;
static volatile sig_atomic_t tick = 0, quit = 0;

//producer adds a request (waits if the buffer is full)
static void put_request(request_t *r)
{
    sem_wait(&empty_slots);
    pthread_mutex_lock(&buf_lock);
    buffer[in_idx] = r;
    in_idx = (in_idx + 1) % buf_size;
    pthread_mutex_unlock(&buf_lock);
    sem_post(&full_slots);
}

//consumer takes a request (waits if the buffer is empty)
static request_t *get_request(void)
{
    request_t *r;

    sem_wait(&full_slots);
    pthread_mutex_lock(&buf_lock);
    r = buffer[out_idx];
    out_idx = (out_idx + 1) % buf_size;
    pthread_mutex_unlock(&buf_lock);
    sem_post(&empty_slots);
    return r;
}

//processes requests, prints what happened to the account
static void *consumer(void *arg)
{
    request_t *r;
    char line[128];

    (void)arg;
    while ((r = get_request()) != NULL) {
        pthread_mutex_lock(&bank_lock);
        if (r->type == 'd') {
            balance[r->account] += r->amount;
            snprintf(line, sizeof line, "Account %d: DEPOSIT $%.2f by client %d, balance $%.2f",
                     r->account + 1, r->amount, r->client, balance[r->account]);
        } else if (r->type == 'w' && r->amount > balance[r->account]) {
            snprintf(line, sizeof line, "Account %d: WITHDRAW $%.2f by client %d REJECTED, balance $%.2f",
                     r->account + 1, r->amount, r->client, balance[r->account]);
        } else if (r->type == 'w') {
            balance[r->account] -= r->amount;
            snprintf(line, sizeof line, "Account %d: WITHDRAW $%.2f by client %d, balance $%.2f",
                     r->account + 1, r->amount, r->client, balance[r->account]);
        } else {
            snprintf(line, sizeof line, "Account %d: BALANCE check by client %d, balance $%.2f",
                     r->account + 1, r->client, balance[r->account]);
        }
        pthread_mutex_unlock(&bank_lock);
        printf("%s\n", line);
        fprintf(logf, "%s\n", line);
        fflush(stdout);
        fflush(logf);
        snprintf(r->reply, sizeof r->reply, "%s", line);
        sem_post(&r->done);                 //wake the client thread
    }
    return NULL;
}

//producer for one client (asks for account, then commands)
static void *client_thread(void *arg)
{
    int fd = (int)(long)arg;
    int client, account;
    FILE *in = fdopen(fd, "r");
    char line[128], cmd[16], msg[160];
    sigset_t set;
    request_t r;
    double amt;

    sigemptyset(&set);                      //signals are handled by main only
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGINT);
    pthread_sigmask(SIG_BLOCK, &set, NULL);

    pthread_mutex_lock(&bank_lock);         //lock so two clients never get the same number
    client = ++next_client;
    pthread_mutex_unlock(&bank_lock);
    if (!in || !fgets(line, sizeof line, in) || (account = atoi(line)) < 1 ||
        account > NUM_ACCOUNTS) {
        snprintf(msg, sizeof msg, "ERROR account must be 1 to %d\n", NUM_ACCOUNTS);
        write(fd, msg, strlen(msg));
        if (in) fclose(in); else close(fd);
        return NULL;
    }
    printf("Client %d logged in to account %d\n", client, account);
    snprintf(msg, sizeof msg, "OK logged in to account %d\n", account);
    write(fd, msg, strlen(msg));

    sem_init(&r.done, 0, 0);
    while (fgets(line, sizeof line, in)) {
        amt = 0.0;
        if (sscanf(line, "%15s %lf", cmd, &amt) < 1) {
            continue;
        }
        if (strcmp(cmd, "quit") == 0) {
            break;
        }
        if ((strcmp(cmd, "deposit") == 0 || strcmp(cmd, "withdraw") == 0) && amt > 0) {
            r.type = cmd[0] == 'd' ? 'd' : 'w';
        } else if (strcmp(cmd, "balance") == 0) {
            r.type = 'b';
        } else {
            snprintf(msg, sizeof msg, "ERROR use: deposit AMT, withdraw AMT, balance, quit\n");
            write(fd, msg, strlen(msg));
            continue;
        }
        r.account = account - 1;
        r.amount = amt;
        r.client = client;
        put_request(&r);                    //add to buffer
        sem_wait(&r.done);                  //wait until a consumer finishes it
        snprintf(msg, sizeof msg, "%s\n", r.reply);
        write(fd, msg, strlen(msg));
    }
    printf("Client %d disconnected\n", client);
    sem_destroy(&r.done);
    fclose(in);
    return NULL;
}

//the timer (SIGALRM) asks for a status line, Ctrl-C asks to quit
static void on_signal(int sig)
{
    if (sig == SIGALRM) {
        tick = 1;
    } else {
        quit = 1;
    }
}

//prints every account balance
static void print_status(void)
{
    int i;

    pthread_mutex_lock(&bank_lock);
    printf("STATUS:");
    for (i = 0; i < NUM_ACCOUNTS; i++) {
        printf(" #%d $%.2f", i + 1, balance[i]);
    }
    printf("\n");
    pthread_mutex_unlock(&bank_lock);
    fflush(stdout);
}

//creates the TCP socket and starts listening
static int open_listener(void)
{
    struct sockaddr_in addr;
    int fd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;

    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);
    if (fd < 0 || bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0 ||
        listen(fd, 8) < 0) {
        perror("bind/listen");
        exit(1);
    }
    return fd;
}

//reads options, starts consumers and the timer, accepts clients
int main(int argc, char *argv[])
{
    int opt, i, listen_fd;
    pthread_t cons[MAX_CONSUMERS];
    struct sigaction sa;
    struct itimerval timer;
    sigset_t set, old;

    while ((opt = getopt(argc, argv, "p:c:b:i:h")) != -1) {
        switch (opt) {
        case 'p': port = atoi(optarg); break;
        case 'c': num_consumers = atoi(optarg); break;
        case 'b': buf_size = atoi(optarg); break;
        case 'i': status_secs = atoi(optarg); break;
        default:
            printf("Usage: %s [-p port] [-c consumers] [-b buffer] [-i status secs]\n", argv[0]);
            return opt == 'h' ? 0 : 1;
        }
    }
    if (num_consumers < 1 || num_consumers > MAX_CONSUMERS || buf_size < 1) {
        fprintf(stderr, "bad option value\n");
        return 1;
    }

    buffer = calloc((size_t)buf_size, sizeof(request_t *));
    logf = fopen("transactions.log", "w");
    if (!buffer || !logf) {
        perror("setup");
        return 1;
    }
    for (i = 0; i < NUM_ACCOUNTS; i++) {
        balance[i] = START_BALANCE;
    }
    sem_init(&empty_slots, 0, (unsigned)buf_size);
    sem_init(&full_slots, 0, 0);

    // signal handlers (no SA_RESTART so accept() is interrupted)
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGALRM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    // consumers are created with signals blocked so only main gets them
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGINT);
    pthread_sigmask(SIG_BLOCK, &set, &old);
    for (i = 0; i < num_consumers; i++) {
        pthread_create(&cons[i], NULL, consumer, NULL);
    }
    pthread_sigmask(SIG_SETMASK, &old, NULL);

    // timer: SIGALRM every status_secs seconds
    if (status_secs > 0) {
        timer.it_value.tv_sec = status_secs;
        timer.it_value.tv_usec = 0;
        timer.it_interval = timer.it_value;
        setitimer(ITIMER_REAL, &timer, NULL);
    }

    listen_fd = open_listener();
    printf("Bank open on port %d with %d accounts of $%.2f. Ctrl-C to close.\n",
           port, NUM_ACCOUNTS, START_BALANCE);

    while (!quit) {
        int fd = accept(listen_fd, NULL, NULL);
        pthread_t tid;

        if (tick) {
            tick = 0;
            print_status();
        }
        if (fd >= 0) {
            pthread_create(&tid, NULL, client_thread, (void *)(long)fd);
            pthread_detach(tid);
        }
    }

    //stop the consumers and show the final balances
    for (i = 0; i < num_consumers; i++) {
        put_request(NULL);
    }
    for (i = 0; i < num_consumers; i++) {
        pthread_join(cons[i], NULL);
    }
    printf("\nBank closed. Final balances:\n");
    print_status();
    close(listen_fd);
    fclose(logf);
    sem_destroy(&empty_slots);
    sem_destroy(&full_slots);
    free(buffer);
    return 0;
}