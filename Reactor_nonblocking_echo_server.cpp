#include<iostream>
#include<sys/socket.h>
#include<unistd.h>
#include<netinet/in.h>
#include<fcntl.h>
#include<cerrno>
#include<sys/epoll.h>
#include<string>
#include<unordered_map>
bool setNonBlocking(int fd){//设置文件描述符为非阻塞模式
    // 1. 获取当前文件描述符的状态标志
    int flags = fcntl(fd, F_GETFL, 0);
    if(flags == -1){
        std::cout << "F_GETFL failed\n";
        return false;
    } int result = fcntl(fd,F_SETFL,flags | O_NONBLOCK);
    if(result == -1){
        std::cout << "F_SETFL failed\n";
        return false;
    }
    // 3. 设置成功
    return true;
}
void closeClient(int epoll_fd,int client_fd,std::unordered_map<int, std::string>& send_buffers)
{
    // 1. 从 Epoll 中删除客户端
    epoll_ctl(epoll_fd,EPOLL_CTL_DEL,client_fd, nullptr);
    // 2. 关闭客户端 Socket
    close(client_fd);
    // 3. 删除客户端对应的发送缓冲区
    send_buffers.erase(client_fd);
    std::cout << "Client cleaned up: "<< client_fd << std::endl;
}// 模块二：关闭客户端并清理相关资源
void acceptClients(int server_fd,int epoll_fd,std::unordered_map<int, std::string>& send_buffers)
{
    std::cout << "New connection is ready\n";
    // 一次性接受所有已经到达的连接
    while(true){
        // 1. 接受客户端连接
        int client_fd = accept(server_fd,nullptr,nullptr);
        // 2. 判断 accept 是否失败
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
        // 3. 设置客户端 Socket 为非阻塞
        if(!setNonBlocking(client_fd)){
            close(client_fd);
            continue;
        }
        // 4. 创建客户端事件配置
        epoll_event client_ev{};
        client_ev.events = EPOLLIN;
        client_ev.data.fd = client_fd;
        // 5. 将客户端注册到 Epoll
        int client_ctl_result = epoll_ctl(epoll_fd,EPOLL_CTL_ADD,client_fd,&client_ev);
        if(client_ctl_result == -1){
            std::cout << "Client registration failed\n";
            close(client_fd);
            continue;
        }
        std::cout << "Client registered: "<< client_fd << std::endl;
        // 6. 创建客户端发送缓冲区
        send_buffers[client_fd] = "";
    }
}// 模块三：接受客户端连接并注册到 Epoll
bool handleClientRead(int client_fd,std::unordered_map<int, std::string>& send_buffers)
{
    // 1. 创建接收缓冲区
    char buffer[1024];
    // 2. 接收客户端数据
    ssize_t n = recv(client_fd,buffer, sizeof(buffer),0);
    // 3. 判断接收结果
    if(n > 0){
        std::cout << "Received from "<< client_fd << ": ";
        std::cout.write(buffer, n);
        std::cout << std::endl;
        // 4. 将接收到的数据追加到发送缓冲区
        send_buffers[client_fd].append( buffer,static_cast<size_t>(n));
        return false;
    }
    // 客户端正常关闭连接
    else if(n == 0){
        std::cout << "Client disconnected: "<< client_fd << std::endl;
        return true;
    }
    // 当前没有更多数据
    else if(errno == EAGAIN || errno == EWOULDBLOCK){
        return false;
    }
    // 系统调用被信号中断
    else if(errno == EINTR){
        return false;
    }
    // 其他错误
    else{
        std::cout << "Receive failed\n";
        return true;
    }
}// 模块四：处理客户端读取事件
bool handleClientWrite(int client_fd,std::unordered_map<int, std::string>& send_buffers)
{
    // 1. 获取当前客户端的发送缓冲区
    std::string &output = send_buffers[client_fd];
    // 2. 只要缓冲区中还有数据，就继续发送
    while(!output.empty()){
        // 3. 向客户端发送数据
        ssize_t sent = send(
            client_fd,
            output.data(),
            output.size(),
            MSG_NOSIGNAL
        );
        // 4. 处理发送成功
        if(sent > 0){
            // 删除已经成功发送的数据
            output.erase(0,static_cast<size_t>(sent));
        }
        // 5. 系统调用被信号中断
        else if(sent == -1 && errno == EINTR){

            continue;
        }
        // 6. 发送缓冲区暂时不可用
        else if(sent == -1 &&(errno == EAGAIN || errno == EWOULDBLOCK)){
            // 保留未发送的数据
            // 等待后续 EPOLLOUT 事件
            break;
        }
        // 7. 其他错误
        else{
            std::cout << "Send failed\n";
            return true;
        }
    }
    // 8. 发送正常
    return false;
}// 模块五：处理客户端写入事件
bool updateClientEvents(int epoll_fd,int client_fd,const std::unordered_map<int, std::string>& send_buffers)
{
    // 1. 创建客户端事件配置
    epoll_event client_ev{};
    // 2. 默认监视可读事件
    client_ev.events = EPOLLIN;
    // 3. 获取当前客户端的发送缓冲区
    const std::string& output = send_buffers.at(client_fd);
    // 4. 如果还有数据没有发送完，增加可写事件
    if(!output.empty()){
        client_ev.events |= EPOLLOUT;
    }
    // 5. 记录当前事件对应的客户端
    client_ev.data.fd = client_fd;
    // 6. 修改 Epoll 中已经注册的客户端事件
    int mod_result = epoll_ctl(epoll_fd,EPOLL_CTL_MOD,client_fd,&client_ev);
    // 7. 判断修改是否成功
    if(mod_result == -1){
        std::cout << "Epoll modify failed\n";
        return false;
    }
    return true;
}// 模块六：更新客户端事件
void runEventLoop(int server_fd,int epoll_fd,std::unordered_map<int, std::string>& send_buffers)
{
    epoll_event events[10]{};
    std::cout << "Epoll event loop started\n";
    while(true){

        int event_count = epoll_wait(epoll_fd,events,10,-1);
        if(event_count == -1){
            std::cout << "Epoll wait failed\n";
            break;
        }
        // 3. 遍历本次返回的所有事件
        for(int i = 0; i < event_count; i++){
            int ready_fd = events[i].data.fd;
            // 4. 判断是否为服务器监听 Socket
            if(ready_fd == server_fd){
                acceptClients(server_fd,epoll_fd,send_buffers);
            }
            // 5. 否则处理客户端事件
            else{
                int client_fd = ready_fd;
                bool close_client = false;
                // 5.1 接收客户端数据
                if(events[i].events & EPOLLIN){
                    close_client = handleClientRead( client_fd,send_buffers);
                }
                // 5.2 发送客户端数据
                if(!close_client){
                    close_client = handleClientWrite(client_fd,send_buffers);
                }
                // 5.3 判断是否需要关闭客户端
                if(close_client){
                    closeClient(epoll_fd,client_fd,send_buffers);
                    continue;
                }
                // 5.4 更新 Epoll 监听事件
                if(!updateClientEvents( epoll_fd, client_fd,send_buffers))
                {
                    closeClient(epoll_fd, client_fd,send_buffers);
                    continue;
                }
            }
        }
    }
}
void cleanup(int epoll_fd,int server_fd,std::unordered_map<int, std::string>& send_buffers)
{
    // 1. 清理所有客户端
    while(!send_buffers.empty()){

        // 获取一个客户端 FD
        int client_fd = send_buffers.begin()->first;

        // 关闭客户端并清理对应缓冲区
        closeClient(
            epoll_fd,
            client_fd,
            send_buffers
        );
    }

    // 2. 关闭 Epoll
    close(epoll_fd);

    // 3. 关闭服务器监听 Socket
    close(server_fd);

    std::cout << "Server resources cleaned up\n";
}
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
    if(!setNonBlocking(server_fd)){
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
    std::unordered_map<int, std::string> send_buffers;
    runEventLoop(server_fd, epoll_fd, send_buffers);
    cleanup(epoll_fd,server_fd,send_buffers);
    return 0;
}

