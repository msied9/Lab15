# Lab 15 - Bank Server (Producer/Consumer)

Mia Siedentopf, CPE-2600 Section 121

A bank server and a client. Run the client in several terminals; the server terminal prints what happens to each account.

## Build
    make

## Run
Terminal 1 (server):

    ./bank

Terminals 2, 3, ... (clients):

    ./client

Enter an account number (1-5), then type commands:

    deposit 100
    withdraw 50
    balance
    quit

## Options
Server (`./bank`):
- `-p` port (default 9090)
- `-c` number of consumer threads (default 2)
- `-b` buffer size (default 8)
- `-i` seconds between status lines (default 10)
- `-h` help

Client (`./client`):
- `-s` server IP (default 127.0.0.1)
- `-p` port (default 9090)

## How it works
- Each client gets a thread (producer) that puts requests in a buffer.
- Consumer threads take requests out, update the account, and print it.
- Semaphores and a mutex protect the buffer; a mutex protects the balances.
- A timer (`setitimer`) prints all balances every few seconds.
- Ctrl-C on the server closes the bank and prints final balances.
- Every transaction is saved in `transactions.log`.