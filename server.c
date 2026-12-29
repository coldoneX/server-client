#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <string.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <sys/event.h>
#include <signal.h>

#define MAX_FD 256
#define MAX_EVENTS 8
#define MAX_ARGS 8

char client_dir[MAX_FD][1024]; // папка каждого клиента где индекс это его fd

int start_server(int port) {
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if(bind(server, (struct sockaddr*) &addr, sizeof(addr)) == -1) {
        perror("bind");
        exit(1);
    }
    listen(server, 10);
    return server;
}
    
// одна команда до \n
int read_line(int client, char *line, int max) {
    int i = 0;
    while (i < max - 1) {
        char c;
        if (recv(client, &c, 1, 0) <= 0) { // клиент ушел
            return 0;
        }
        if (c == '\n') {
            break;
        }
        line[i] = c;
        i++;
    }
    line[i] = '\0';
    return 1;
}

void tokenize(char *line, char **argv){
    int i = 0;
    char *word = strtok(line, " \n");
    while (word != NULL && i < MAX_ARGS - 1) {
        argv[i] = word;
        i++;
        word = strtok(NULL, " \n");
    }
    argv[i] = NULL; // конец списка
}

void run_program(int client, char **argv) {
    int pipefd[2];
    pipe(pipefd);
    pid_t pid = fork();
    if(pid == 0) {
        close(0);
        dup2(pipefd[1],1);
        dup2(pipefd[1],2);
        close(pipefd[0]);
        close(pipefd[1]);
        execvp(argv[0], argv);
        perror("execvp");
        _exit(1);
    }
    // родитель
    close(pipefd[1]);
    char buf[4096];
    int n;
    while((n = read(pipefd[0], buf, sizeof(buf))) > 0) {
        send(client, buf, n, 0);
    }
    close(pipefd[0]);
    waitpid(pid, NULL, 0);
}

//get,скидываем файл клиенту
void send_file(int client, char *path) {
    int file = open(path, O_RDONLY);
    if (file == -1) {
        send(client, "get error\n", 10, 0);
        return;
    }

    long size = lseek(file,0,SEEK_END);
    lseek(file, 0, SEEK_SET);
    char buf[4096];
    int n = snprintf(buf, sizeof(buf), "DATA %ld\n", size);
    send(client, buf, n, 0); // сначала размер

    while ((n = read(file, buf, sizeof(buf))) > 0) { // потом сам файл
        send(client, buf, n, 0);
    }
    close(file);
}

// put,файл от клиента
void receive_file(int client, char *path, long size) {
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    char buf[4096];
    while (size > 0) { // size это сколько байт еще осталось
        int max = sizeof(buf);
        if (size < max) {
            max = size;
        }
        int n = recv(client, buf, max, 0);
        if (n <= 0) { // клиент ушел
            break;
        }
        if (file != -1) {
            write(file, buf, n);
        }
        size -= n;
    }

    if (file == -1) {
        send(client, "put error\n", 10, 0);
        return;
    }
    close(file);
    send(client, "put ok\n", 7, 0);
}


void run_command(int client, char *line){
    char *argv[MAX_ARGS];
    tokenize(line, argv);
    if(argv[0] == NULL) {
        return;
    }
    chdir(client_dir[client]); // папка нужного клиента
    if (strcmp(argv[0], "pwd") == 0) {
        char dir[1024];
        getcwd(dir, sizeof(dir));
        send(client, dir, strlen(dir), 0);
        send(client, "\n", 1, 0);
        return;
    }
    if (strcmp(argv[0], "cd") == 0) {
    if (argv[1] == NULL || chdir(argv[1]) == -1) {
        send(client, "cd error\n", 9, 0);
        return;
    }
        getcwd(client_dir[client], 1024); // запомнили новую папку
        return;
    }
    
    if(strcmp(argv[0], "get") == 0) {
        if(argv[1] == NULL) {
            send(client, "get error\n", 10, 0);
            return;
        }
        send_file(client,argv[1]);
        return;
    }
    if (strcmp(argv[0], "put") == 0) {
    if (argv[1] == NULL || argv[2] == NULL) {
        send(client, "put error\n", 10, 0);
        return;
    }
    receive_file(client, argv[1], atol(argv[2]));
        return;
    }

    // внешние
    char *programs[] = {"ls", "stat", "cat", "touch", "mkdir", "rm", "rmdir", "cp", "mv", "du"};
    for(int i = 0; i < 10; i++) {
        if(strcmp(argv[0],programs[i]) == 0) {
            run_program(client, argv);
            return;
        }
    }
    send(client, "unknown command\n", 16, 0);
}

// говорим kqueue следить за fd
void watch_fd(int kq, int fd) {
    struct kevent ev;
    EV_SET(&ev, fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
    kevent(kq, &ev, 1, NULL, 0, NULL);
}

int main() {
    int server = start_server(5005);
    printf("server started\n");

    signal(SIGPIPE, SIG_IGN); // чтобы сервер не падал, если клиент ушел
    char start_dir[1024];
    getcwd(start_dir, sizeof(start_dir));
    int kq = kqueue();
    watch_fd(kq, server);

    char buf[4096];
    struct kevent events[MAX_EVENTS];
    while (1) {
        int n = kevent(kq, NULL, 0, events, MAX_EVENTS, NULL); // спим пока ничего нет
        for(int i = 0; i < n; i++) {
            int client = events[i].ident;
            if(client == server) { // новый клиент
                client = accept(server, NULL, NULL);
                if(client == -1 || client >= MAX_FD) {
                    close(client);
                    continue;
                }
                printf("client connected\n");
                strcpy(client_dir[client], start_dir);
                watch_fd(kq, client);
                continue;
            }
            if (read_line(client, buf, sizeof(buf))) {
                run_command(client, buf);
            } else { // клиент ушел
                printf("client disconnected\n");
                close(client);
            }
        }
    }
close(server);
}
