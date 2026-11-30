#include <cctype>
#include <iostream>

#include "thread_pool.h"
#include "resp.h"
#include "mini_redis.h"

#include <sys/socket.h>    // socket/bind/listen/accept
#include <sys/epoll.h>
#include <netinet/in.h>    // sockaddr_in
#include <arpa/inet.h>     // htons/htonl
#include <unistd.h>        // read/write/close
#include <cstdio>          // perror
#include <cstring>         // str
#include <fcntl.h>         // fcntl
#include <csignal>          // signal
#include <algorithm>       // algorithm

#include <vector>          // vector
#include <string>          // string
#include <map>             // map

// 最大事件数
constexpr int MAX_EVENTS = 1024; 

// 将fd设为非阻塞
int set_nonblocking(int fd){
    // 标志位读取
    int flags = fcntl(fd, F_GETFL, 0);
    if(flags == -1) {perror("fcntl F_GETFL error"); return -1;}

    // 仅将O_NONBLOCK标志位置1
    flags |= O_NONBLOCK;

    // 回写标志位
    if(fcntl(fd, F_SETFL, flags) == -1) {perror("fcntl F_SETFL error"); return -1;}
    return 0;
}

int main(){
    // 初始化
    // 申请通信端点
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);

    if(listen_fd == -1) {perror("socket error"); return 1;}

    // 设置socket
    int yes = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if(set_nonblocking(listen_fd) == -1){perror("listen_socket set_nonblocking error"); return 1;}

    std::cout << "socket OK!" << std::endl;

    // sockaddr
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);   // 监听本机所有网卡
    addr.sin_port = htons(9999);                // 端口9999
    int bind_check = bind(listen_fd, (sockaddr*)&addr, sizeof(addr));
    if(bind_check == -1) {perror("bind error"); return 1;}
    // hton host->network字节序

    std::cout << "bind OK!" << std::endl;

    // 监听
    int listen_check = listen(listen_fd, 128);     // 128是握手后未accept的排队上限
    if(listen_check == -1) {perror("listen error"); return 1;}

    //
    signal(SIGPIPE, SIG_IGN);   // SIG_IGN->忽略这个信号

    // 创建epoll
    int epfd = epoll_create1(0);
    if(epfd == -1) {perror("epoll error"); return 1;}

    // epoll注册监听fd
    epoll_event ev{};
    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = listen_fd;
    if(epoll_ctl(epfd, EPOLL_CTL_ADD, listen_fd, &ev) == -1) {perror("epoll_ctl ADD listen_fd error"); return -1;}
    // epoll_ctl(epoll, op, fd, event);

    // events收件箱，读取内核里epoll的fd
    epoll_event events[MAX_EVENTS];

    std::cout << "listen OK! epfd=" << epfd << std::endl;
    std::cout << "server ready on :9999" << std::endl; 

    // 线程池！
    ThreadPool pool(4);
    std::cout << "thread pool: 4 workers" << std::endl;

    // 缓存池！
    std::map<int,std::string> buffers;

    // 数据库！
    MiniRedis mini_redis;
    
    std::cout << "====Initialize Over====" << std::endl;

    // 事件循环
    // 轮流处理已握手数据
    while(true){
        // 本轮就绪的事件个数
        int ready_events_num = epoll_wait(epfd, events, MAX_EVENTS, -1); // epoll_wait(epoll_fd, event, max_event, timeout)->ready_events_num // to get ready fd;
        if(ready_events_num == -1) {perror("epoll_wait error"); return 1;}

        // 遍历本轮就绪的事件
        // ET模式下，数据只在进入到缓冲区时通知
        for(int i = 0; i < ready_events_num; i++){
            // 事件A：listen_fd被读取，查看listen_fd是否有握手后连接需要accept
            if(events[i].data.fd == listen_fd){
                // 一次读完listen_fd需要accept的连接，并全部注册到epoll
                while(true){
                    int conn_fd = accept(listen_fd, nullptr, nullptr);
                    if(conn_fd == -1){
                        if(errno == EAGAIN || errno == EWOULDBLOCK) break;  // listen_fd中已握手连接已经全部accept
                        perror("accept error");
                        break;
                    }
                    // 将建立的连接设非阻塞
                    if(set_nonblocking(conn_fd) == -1){
                        perror("accepted connfd set_nonblocking error");
                        close(conn_fd);
                        break;
                    }

                    // 创建event，并给epoll内核注册已经accept的fd
                    epoll_event ev{};
                    ev.events = EPOLLIN | EPOLLET;
                    ev.data.fd = conn_fd;
                    if(epoll_ctl(epfd, EPOLL_CTL_ADD, conn_fd, &ev) == -1) {
                        perror("epoll_ctl ADD conn_fd error");
                        close(conn_fd);
                        break;
                    }
                }
            }
            // 事件B：accepted_fd就绪，接收字节流并响应
            else{
                char buf[1024];
                int fd = events[i].data.fd;
                // 一次读完一个fd的数据
                while(true){
                    ssize_t received_bytes = read(fd, buf, sizeof(buf)); // read(accepted_fd, rd_to, buf_size);
                    if(received_bytes > 0){
                        // 输出read结果
                        std::cout << "received " << received_bytes << " bytes" << std::endl;
                        // 数据缓存进缓存池
                        buffers[fd].append(buf, received_bytes);
                        std::string& buf_ref = buffers[fd];

                        // 处理数据
                        std::string reply;                      // 回复
                        AgreementResult prev;                   // 上个循环的解析状态
                        std::vector<std::string> data_paras;    // 解析后的数据段，仅用于接收解析后的数据

                        // 循环解析传入的数据
                        while( (prev = Agreement(buf_ref, data_paras)) == AgreementResult::OK){
                            // 跳过空行
                            if(data_paras.empty()) continue;
                            std::transform(data_paras[0].begin(), data_paras[0].end(), data_paras[0].begin(), ::tolower);
                            // 如果第一段为set，则传回OK
                            if(data_paras[0] == "set"){
                                if(data_paras.size() == 3){
                                    mini_redis.set(data_paras[1],data_paras[2]);
                                    reply = "+OK\r\n";
                                }
                                else
                                    reply = "-ERR wrong number of arguments for 'set' commend\r\n";  
                            }
                            else if(data_paras[0] == "get"){
                                if(data_paras.size() == 2)
                                    mini_redis.get(data_paras[1], reply);
                                else
                                    reply = "-ERR wrong number of arguments for 'get' commend\r\n";
                            }
                            // 如果不在指令表中，则ERROR
                            else{
                                reply = "-ERR unknown command\r\n";
                            }
                            fprintf(stderr, "[reply %zu bytes] %s\n", reply.size(), reply.c_str());
                            // 将任务发送给线程池
                            pool.enqueue(
                                // 把write写成lambda，传进pool里
                                [fd, reply = std::move(reply)]{
                                    ssize_t w = write(fd, reply.data(), reply.size());   // write(accepted_fd, wr_from, wr_len);
                                    if(w == -1) perror("write in worker error");
                                }
                            );
                        }
                        // 如果异常，则清空该连接的缓冲
                        if(prev == AgreementResult::Error){
                            reply = "-ERR unknown command\r\n";
                            // 发送回复
                            pool.enqueue(
                                [fd, reply = std::move(reply)]{
                                    ssize_t w = write(fd, reply.data(), reply.size());
                                    if(w == -1) perror("write in worker error");
                                }
                            );
                            buffers[fd].clear();
                        }
                        // 如果传输中断，则下一次传输续上缓冲
                        continue;
                    }
                    if(received_bytes == 0){
                        epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
                        close(fd);
                        break;
                    }
                    // received_bytes < 0

                    // 读干了，正常退出，回epoll_wait
                    if(errno == EAGAIN || errno == EWOULDBLOCK){
                        break;
                    }
                    // 信号被打断，重新读取
                    if(errno == EINTR){
                        continue;
                    }

                    // 异常情况
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
                    close(fd);
                    break;
                }
            }
        }
    }
}