#include<iostream>
#include<sys/socket.h>//socket网络接口
#include<unistd.h>//Unix系统接口
#include<netinet/in.h>//IPv4地址结构
#include <fcntl.h>//文件描述符控制
#include <cerrno>//错误码
#include <sys/epoll.h>//Epoll事件接口
#include <string>
#include <unordered_map>//哈希映射容器
int main(){
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);//AF_INET 宏定义常量IPv4地址族 SOCK_STREAM流式socket -默认TCP协议
    if(server_fd == -1){
        std::cout << "Socket creation failed\n";
        return 1;
    }
    std::cout << "Socket created: " << server_fd << std::endl;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8082);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);//INADDR_LOOPBACK回环地址
    int result = bind( server_fd,(sockaddr*)&addr,sizeof(addr));
    if(result == -1){
        std::cout << "Bind failed\n";
        close(server_fd);
        return 1;
    }
    std::cout << "Bind successful\n";
    int listen_result = listen(server_fd, 5);
    if(listen_result == -1){
        std::cout << "Listen failed\n";
        close(server_fd);
        return 1;
    }
    std::cout << "Server is listening\n";
    // 设置监听 Socket 为非阻塞
    int server_flags = fcntl(server_fd, F_GETFL, 0);
    if(server_flags == -1){
        std::cout << "Get server flags failed\n";
        close(server_fd);
        return 1;
    }
    int server_set = fcntl(server_fd,F_SETFL,server_flags | O_NONBLOCK);
    if(server_set == -1){
        std::cout << "Set server non-blocking failed\n";
        close(server_fd);
        return 1;
    }
    int epoll_fd = epoll_create1(0);
    if(epoll_fd==-1){
        std::cout << "Epoll create failed\n";
        close(server_fd);
        return 1;
    }
    std::cout << "Epoll created: " << epoll_fd << std::endl;
    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = server_fd;
    int ctl_result = epoll_ctl(epoll_fd,EPOLL_CTL_ADD,server_fd,&ev);
    if(ctl_result == -1){
        std::cout << "Epoll registration failed\n";
        close(epoll_fd);
        close(server_fd);
        return 1;
    }
    std::cout << "Server socket registered\n";
    // 创建事件数组
    epoll_event events[10]{};
    // 创建客户端发送缓冲区管理表
    std::unordered_map<int, std::string> send_buffers;
    std::cout << "Epoll event loop started\n";
    // 持续等待和处理事件
    while(true){
        int event_count = epoll_wait(epoll_fd,events,10,-1);//返回事件数目
        if(event_count == -1){
            std::cout << "Epoll wait failed\n";
            break;
        }
        // 遍历本次返回的所有事件
        for(int i = 0; i < event_count; i++){
            int ready_fd = events[i].data.fd;
            // 判断是否为服务器监听 Socket
            if(ready_fd == server_fd){//判断（监听）服务器
                std::cout << "New connection is ready\n";
                // 一次性接受所有已经到达的连接
                while(true){
                    int client_fd = accept(server_fd,nullptr,nullptr);
                    // 没有更多连接了
                    if(client_fd == -1){
                        if(errno == EAGAIN || errno == EWOULDBLOCK){
                            break;
                        }
                        if(errno == EINTR){
                            continue;
                        }
                        std::cout << "Accept failed\n";
                        break;
                    }
                    std::cout << "Client connected: "<< client_fd << std::endl;
                    // 设置客户端 Socket 为非阻塞
                    int client_flags = fcntl( client_fd,F_GETFL,0);
                    if(client_flags == -1){
                        close(client_fd);
                        continue;
                    }
                    int client_set = fcntl( client_fd,F_SETFL,client_flags | O_NONBLOCK);
                    if(client_set == -1){
                        close(client_fd);
                        continue;
                    }
                    // 创建客户端事件配置
                    epoll_event client_ev{};
                    client_ev.events = EPOLLIN;
                    client_ev.data.fd = client_fd;
                    // 注册客户端 Socket
                    int client_ctl_result = epoll_ctl(epoll_fd,EPOLL_CTL_ADD,client_fd, &client_ev);
                    if(client_ctl_result == -1){
                        std::cout << "Client registration failed\n";
                        close(client_fd);
                        continue;
                    }
                    std::cout << "Client registered: "<< client_fd << std::endl;
                    send_buffers[client_fd] = "";
                }   
        }

            else{
                int client_fd = ready_fd;
                bool close_client = false;
                // 1. 接收客户端数据
                if(events[i].events & EPOLLIN){
                    char buffer[1024];
                    ssize_t n = recv(client_fd,buffer,sizeof(buffer),0);
                    if(n > 0){
                        std::cout << "Received from "<< client_fd << ": ";
                        std::cout.write(buffer, n);
                        std::cout << std::endl;
                        // 保存需要回传的数据
                        send_buffers[client_fd].append(buffer,(size_t)n);
                    }
                    else if(n == 0){//表示读取到EOF，客户端关闭了连接
                        std::cout << "Client disconnected: "<< client_fd << std::endl;
                        close_client = true;
                    }
                    else{
                        if(errno == EAGAIN ||errno == EWOULDBLOCK){
                            break;
                            // 当前没有更多数据
                        }
                        else if(errno == EINTR){// 系统调用被中断
                            continue;
                        }
                        else{
                            std::cout << "Receive failed\n";
                            close_client = true;
                            break;
                        }
                    }
                }
                // 2. 将数据回传给客户端
                if(!close_client){
                    std::string &output = send_buffers[client_fd];
                    while(!output.empty()){
                        ssize_t sent = send( client_fd,output.data(), output.size(), MSG_NOSIGNAL);// MSG_NOSIGNAL作为安全保护符
                        if(sent > 0){
                            // 删除已经发送的数据
                            output.erase(0,(size_t)sent);
                        }
                        else if(sent == -1 && errno == EINTR){//EINTR 中断
                            continue;
                        }
                        else if(sent == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)){//
                            // 发送缓冲区暂时不可用
                            // 保留剩余数据，等待 EPOLLOUT
                            break;
                        }
                        else{
                            std::cout << "Send failed\n";
                            close_client = true;
                            break;
                        }
                    }
                }
                //未发送完全修改 Epoll 监视的事件加上 EPOLLOUT，正常则不变
                epoll_event client_ev{};
                client_ev.events = EPOLLIN;
                // 如果还有数据没发送完，就监视可写事件
                if(!send_buffers[client_fd].empty()){
                    client_ev.events |= EPOLLOUT;//加入可写事件
                }
                client_ev.data.fd = client_fd;
                int mod_result = epoll_ctl(epoll_fd,EPOLL_CTL_MOD,client_fd,&client_ev);//加入可写
                if(mod_result == -1){
                    std::cout << "Epoll modify failed\n";
                    epoll_ctl(epoll_fd,EPOLL_CTL_DEL,client_fd, nullptr);
                    close(client_fd);
                    send_buffers.erase(client_fd);
                }
                //关闭客户端
                if(close_client){
                    epoll_ctl( epoll_fd, EPOLL_CTL_DEL,client_fd,nullptr);
                    close(client_fd);
                    send_buffers.erase(client_fd);
                    continue;
                }
            }
    }
}
    close(epoll_fd);
    close(server_fd);
    return 0;
}