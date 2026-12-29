#include <winsock2.h>
namespace ram {
bool loopbackReady(int port){
    WSADATA data{};
    if(port<1024||port>65535||WSAStartup(MAKEWORD(2,2),&data))return false;
    SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    bool ok=false;
    if(s!=INVALID_SOCKET){
        sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(port);
        a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        u_long mode=1;
        if(ioctlsocket(s,FIONBIO,&mode)==0){
            ok=connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0;
            if(!ok&&WSAGetLastError()==WSAEWOULDBLOCK){
                fd_set w,e;FD_ZERO(&w);FD_ZERO(&e);FD_SET(s,&w);FD_SET(s,&e);
                timeval timeout{0,120000};
                ok=select(0,nullptr,&w,&e,&timeout)>0&&FD_ISSET(s,&w)&&!FD_ISSET(s,&e);
            }
        }
        closesocket(s);
    }
    WSACleanup();return ok;
}
}
