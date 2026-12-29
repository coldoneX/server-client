#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <string.h>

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

void run_command(int client, char *line){
    printf("command:%s", line);
    send(client, "ok\n",3, 0);
}

int main() {
    int server = start_server(5005);
    printf("server started\n");

    int client = accept(server, NULL, NULL);
    printf("client connected\n");

    char buf[4096];
    int n = recv(client, buf, sizeof(buf) - 1, 0); // ждем команду
    if(n > 0){
        buf[n] = '\0';
        run_command(client,buf);
    }
close(client);
close(server);
}
