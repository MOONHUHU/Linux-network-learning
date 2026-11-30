#include<iostream>
#include<sys/socket.h>
#include<unistd.h>
#include<netinet/in.h>
int main(){
    int server_fd = socket(AF_INET,SOCK_STREAM,0);
    if(server_fd == -1){
        std::cout<<"socket creation failed\n";
        return 1;
    }
    std::cout<<"File descriptor of the socket: "<<server_fd<<std::endl;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8080);
    addr.sin_addr.s_addr =htonl(INADDR_LOOPBACK);

    int result = bind(server_fd,(sockaddr*)&addr,sizeof(addr));
    if(result == -1){
        std::cout<<"Bind failed\n";
        close(server_fd);
        return 1;
    }
    std::cout<<"Bind successful\n";
    int listen_result = listen(server_fd,5);
    if(listen_result == -1){
        std::cout<<"Listen failed\n";
        close(server_fd);
        return 1;
    }
    std::cout<<"Server is listening\n";
    while(true){
    int client_fd = accept(server_fd,nullptr,nullptr);
    if(client_fd == -1){
        std::cout<<"Accept failed\n";
        close(server_fd);
        return 1;
    }
    std::cout<<"Client connected\n";
    while(true){
    char buffer[1024];
    ssize_t n=recv(client_fd,buffer,sizeof(buffer),0);
    if(n>0){
        std::cout<<"Received bytes:"<<n<<std::endl;
        std::cout<<"Received data: ";
        std::cout.write(buffer, n);
        ssize_t total_sent=0;
        bool send_ok = true;
        while(total_sent<n){
            ssize_t sent=send(client_fd,buffer+total_sent,n-total_sent,0);
            if(sent<=0){
                std::cout<<"Send failed\n";
                send_ok = false;
                break ;
            }
            total_sent+=sent;
        }
        if(!send_ok){
        std::cout<<"Send failed\n";
        break ;
        }
        else{
        std::cout<<"Sent bytes:"<< total_sent<<std::endl;
        }
    }
    else if(n==0){
        std::cout<<"Client disconnected\n";
        break;
    }
    else{
        std::cout<<"Receive failed\n";
        break;
    }
    }
    close(client_fd);
}
    close(server_fd);
    return 0;
}
