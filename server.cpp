#include "user_manager.h"
#include "chat_room.h"
#include "message_manager.h"
#include "utils.h"
#include <iostream>
#include <thread>
#include <vector>
#include <mutex>
#include <arpa/inet.h>
#include <unistd.h>
#include <algorithm>

#define PORT 8080

std::vector<int> clients;
std::mutex clients_mutex;

UserManager userManager;
ChatRoomManager roomManager;
MessageManager messageManager;

void broadcastMessage(const std::string &msg, int sender_fd, const std::string &room = "") {
    std::lock_guard<std::mutex> lock(clients_mutex);
    std::vector<int> targets = room.empty() ? clients : roomManager.getRoomClients(room);
    for (int client_fd : targets) {
        if (client_fd != sender_fd) {
            send(client_fd, msg.c_str(), msg.size(), 0);
        }
    }
}

void handleClient(int client_fd) {
    char buffer[1024];
    std::string username, currentRoom = "Lobby";

    // Send welcome message
    send(client_fd, "Welcome! Please login or register.\n", 34, 0);

    // Authentication loop
    while (true) {
        send(client_fd, "Enter command (/register or /login): ", 36, 0);
        int bytes = recv(client_fd, buffer, sizeof(buffer), 0);
        if (bytes <= 0) { close(client_fd); return; }
        std::string cmd(buffer, bytes-1);

        if(cmd.substr(0,9) == "/register") {
            std::string uname, pwd;
            parseRegisterCommand(cmd, uname, pwd);
            if(userManager.registerUser(uname, pwd)) {
                send(client_fd, "Registration successful!\n", 25,0);
            } else send(client_fd, "Registration failed. User exists.\n", 35,0);
        } else if(cmd.substr(0,6) == "/login") {
            std::string uname, pwd;
            parseLoginCommand(cmd, uname, pwd);
            if(userManager.loginUser(uname, pwd)) {
                username = uname;
                send(client_fd, "Login successful!\n", 18,0);
                break;
            } else send(client_fd, "Login failed. Try again.\n", 27,0);
        }
    }

    roomManager.addClientToRoom(currentRoom, client_fd);

    // Send last messages
    std::string history = messageManager.getHistory(currentRoom);
    send(client_fd, history.c_str(), history.size(),0);

    // Client message loop
    while(true) {
        int bytes_received = recv(client_fd, buffer, sizeof(buffer), 0);
        if(bytes_received <= 0) {
            std::cout << username << " disconnected.\n";
            close(client_fd);
            roomManager.removeClientFromRoom(currentRoom, client_fd);
            clients_mutex.lock();
            clients.erase(std::remove(clients.begin(), clients.end(), client_fd), clients.end());
            clients_mutex.unlock();
            break;
        }
        std::string msg(buffer, bytes_received-1);

        if(msg.substr(0,4)=="/msg") {
            std::string target, message;
            parsePrivateMessage(msg, target, message);
            int target_fd = userManager.getClientSocket(target);
            if(target_fd>0) {
                std::string fullMsg = "[Private] "+username+": "+message;
                send(target_fd, fullMsg.c_str(), fullMsg.size(),0);
            }
        } else if(msg.substr(0,5)=="/join") {
            std::string room;
            parseJoinRoom(msg, room);
            roomManager.removeClientFromRoom(currentRoom, client_fd);
            currentRoom = room;
            roomManager.addClientToRoom(currentRoom, client_fd);
            std::string hist = messageManager.getHistory(currentRoom);
            send(client_fd, hist.c_str(), hist.size(),0);
        } else {
            std::string fullMsg = username+": "+msg;
            messageManager.addMessage(currentRoom, fullMsg);
            broadcastMessage(fullMsg, client_fd, currentRoom);
        }
    }
}

int main() {
    int server_fd;
    sockaddr_in address{};
    int opt = 1;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt));

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(PORT);

    bind(server_fd, (struct sockaddr*)&address, sizeof(address));
    listen(server_fd, 10);

    std::cout << "Server running on port " << PORT << "\n";

    while(true) {
        int client_fd = accept(server_fd, nullptr, nullptr);
        std::cout << "New client connected\n";
        clients_mutex.lock();
        clients.push_back(client_fd);
        clients_mutex.unlock();
        std::thread(handleClient, client_fd).detach();
    }
    return 0;
}
