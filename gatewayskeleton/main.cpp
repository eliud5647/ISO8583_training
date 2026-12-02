#include "logger.hpp"
#include <iostream>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <poll.h>
#include <cerrno>
#include <thread>

bool getval(const std::string& value, std::string& ip, int& port);
void handle_session(int client_ss, sockaddr_in addr_authorizer);
bool send_all(int fd, const char* data, size_t len);

bool getval(const std::string& value, std::string& ip, int& port){
    size_t pos=0; //semicolon posicion 
    pos=value.find(':');
    if(pos == std::string::npos){
        perror("Endpoint invalid");
        return false;
    }

    ip=value.substr(0,pos);

    try {
        port=std::stoi(value.substr(pos+1));
        if (port<1 && port> 65535){
            return false;
        }
    } catch (...){
        perror("Port sintaxis error");
        return false;
    }
    
    return true;
}

void handle_session(int client_ss, sockaddr_in addr_authorizer){
    //Authorization socket
    int upstream = socket(AF_INET, SOCK_STREAM, 0);
    if (upstream == -1) {
        perror("Authorizator Socket Error");
        close(client_ss);
        return;
    }

    //Socket connection
    if (connect(upstream, reinterpret_cast<sockaddr*>(&addr_authorizer), sizeof addr_authorizer) == -1) {
        close(client_ss);
        close(upstream);
        return;
    }
    Logger::log("info","new conection to the authorizer");
    /*Sockets poll*/
    pollfd fds[2] = {
        { client_ss, POLLIN, 0 }, // fds[0] = Client
        { upstream,  POLLIN, 0 }, // fds[1] = Authorizator
    };

    char buffer[4096];
    while (true) {
        int ready = poll(fds, 2, -1);
        if (ready == -1) {
            perror("Poll error");
            break;
        }

        /*Client send data*/
        if (fds[0].revents & POLLIN) { /* & POLLIN compare every bit and accept data eventhough the connection has been already closed*/
            Logger::log("info","Client send info");
            ssize_t n = recv(client_ss, buffer, sizeof(buffer), 0);
            if (n <= 0 || !send_all(upstream, buffer, static_cast<size_t>(n))) {
                break; // Cliente cerró o falló el envío
            }
        }

        // Si el autorizador mandó datos -> leer y reenviar al cliente
        if (fds[1].revents & POLLIN) {
            Logger::log("info","authorizer answer");
            ssize_t n = recv(upstream, buffer, sizeof(buffer), 0);
            if (n <= 0 || !send_all(client_ss, buffer, static_cast<size_t>(n))) {
                break; // Autorizador cerró o falló el envío
            }
        }

        // Si cualquiera de los dos colgó o dio error -> cerrar sesión
        if ((fds[0].revents & (POLLHUP | POLLERR)) || (fds[1].revents & (POLLHUP | POLLERR))) {
            
            break;
        }
    }

    Logger::log("info","client close");
    Logger::log("info","authorizer close");
    close(client_ss);
    close(upstream);
}

bool send_all(int fd, const char* data, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, data, len, MSG_NOSIGNAL);
        if (n == -1) {
            if (errno == EINTR) continue;  // interrupted: try again
            return false;                  // broken connection
        }
        data += n;
        len  -= static_cast<size_t>(n);
    }
    return true;
}

int main(int argc, char* argv[]){
    if (argc != 3) {
    perror("Invalid arguments");
    return 1;
}

    std::string listen_ip, authorizer_ip; //ips
    int listen_port, authorizer_port; //ports
    int client;
    sockaddr_in addr_listener{};
    sockaddr_in addr_authorizer{};
    

    /*Ip and port extraction*/
    if(!getval(argv[1], listen_ip, listen_port) || !getval(argv[2], authorizer_ip, authorizer_port)){
        return 1;
    }
    
    

    /*Sockets creation*/

    client = socket(AF_INET, SOCK_STREAM, 0);
    if (client == -1) {
        perror("Client Socket Error");
        return 1;
    }

    /*client Socket config*/
    
    addr_listener.sin_family = AF_INET;
    addr_listener.sin_port = htons(listen_port);
    if(inet_pton(AF_INET,listen_ip.c_str(), &addr_listener.sin_addr) != 1){
        perror("Adress not valid");
        close(client);
    } 

    /*Upstream Socket config*/
    addr_authorizer.sin_family = AF_INET;
    addr_authorizer.sin_port = htons(authorizer_port);
    if(inet_pton(AF_INET,authorizer_ip.c_str(), &addr_authorizer.sin_addr) != 1){
        perror("Adress not valid");
        return 1;
    } 

    /*Listener setting*/
    int yes = 1;
    setsockopt(client, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if(bind(client, reinterpret_cast<sockaddr*>(&addr_listener), sizeof addr_listener) == -1){
        perror("Port in use");
        close(client);
        return 1;
    }
    listen(client, 64);

    /*Accpet loop*/
    while (true) {
        int client_num = accept(client, nullptr, nullptr);
        if (client_num == -1) {
            if (errno == EINTR) continue;
            Logger::log("error","Accept error");
            continue;
        }
        Logger::log("info","New Client conected");
        std::thread(handle_session, client_num,addr_authorizer).detach();
    }

    close(client);

    return 0;
}