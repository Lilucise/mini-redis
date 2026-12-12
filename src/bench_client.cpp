#include <atomic>           // 计数器
#include <thread>
#include <vector>
#include <chrono>
#include <csignal>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstdio>

#include <iostream>

std::atomic<uint64_t> total_ops{0}; // 原子uint
std::atomic<bool> stop_flag{false}; // 原子bool

int worker(){
    int conn_fd = socket(AF_INET, SOCK_STREAM, 0);
    if(conn_fd == -1){perror("client_socket error"); return 1;}

    int yes = 1;
    setsockopt(conn_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    std::cout << "client_socket OK!" << std::endl;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    addr.sin_port = htons(9999);
    connect(conn_fd, (sockaddr*)&addr, sizeof(addr));

    std::cout << "client_connect OK!" << std::endl;
    
    char req[64];   // 请求
    char rbuf[128]; // 缓存

    // ping
    //const char req[] = "PING\r\n";
    //const size_t req_len = 6;
    //const reply_len = 7;
    // set
    const size_t reply_len = 5;
    long long seq = 0;

    while(!stop_flag){
        size_t req_len = snprintf(req, sizeof(req), "set k%d v%d\r\n", rand() % 1000, static_cast<int>(seq));        

        // 向server发送ping
        if(send(conn_fd, req, req_len, 0) == -1){
            perror("send error");
            break;
        }   

        size_t got = 0;
        while(got < reply_len){
            ssize_t recv_B = recv(conn_fd, rbuf + got, reply_len - got, 0); // 接收回复

            if(recv_B == 0){
                break;
            }

            if(recv_B < 0){
                perror("recv error");
                break;
            }
            got += recv_B;
        }
        total_ops++;
        seq++;
    }

    close(conn_fd);
    return 0;
}

int main(int argc, char* argv[]){
    int arg_check = (argc >= 2 ? std::atoi(argv[1]) : 4);

    signal(SIGINT, [](int){ stop_flag = true; });

    std::vector<std::thread> threads;
    for(int i = 0; i < arg_check; i++)  threads.emplace_back(worker);

    uint64_t last = 0;
    while(!stop_flag){
        std::this_thread::sleep_for(std::chrono::seconds(1));
        uint64_t now = total_ops.load();
        std::cout << "QPS: " << (now - last) << "  total: " << now << std::endl;
        last = now;
    }

    for(auto& t : threads) t.join();
    std::cout << "done, total ops: " << total_ops << std::endl;
}