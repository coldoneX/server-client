#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <string.h>
#include <sys/wait.h>
#include <fcntl.h>

#define MAX_ARGS 8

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

//get: скидываем файл клиенту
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

    
void run_command(int client, char *line){
    char *argv[MAX_ARGS];
    tokenize(line, argv);
    if(argv[0] == NULL) {
        return;
    }
    if (strcmp(argv[0], "pwd") == 0) {
        char dir[1024];
        getcwd(dir, sizeof(dir));
        send(client, dir, strlen(dir), 0);
        send(client, "\n", 1, 0);
        return;
    }
    if(strcmp(argv[0], "cd") == 0) {
        if(argv[1] == NULL || chdir(argv[1]) == -1) {
            send(client, "cd error\n", 9, 0);
        }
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

int main() {
    int server = start_server(5005);
    printf("server started\n");

    int client = accept(server, NULL, NULL);
    printf("client connected\n");

    char buf[4096];
    int n;
    while ((n = recv(client, buf, sizeof(buf) - 1, 0)) > 0) { // пока клиент не ушел
    buf[n] = '\0';
    run_command(client,buf);
    }
close(client);
close(server);
}
