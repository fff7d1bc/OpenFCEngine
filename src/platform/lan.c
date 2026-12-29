/* Only an explicit host or join owns sockets. Rust selects local peers,
   validates messages and handles retransmission on the game thread. */
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "lan.h"
#include "core/app_title.h"
#include <limits.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <process.h>
typedef SOCKET Socket;
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
typedef int Socket;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif

uint64_t fc_lan_rules(void){
#ifdef FC_LAN_RULES
    return FC_LAN_RULES;
#else
    return 0; /* A standalone fixture has no desktop source manifest. */
#endif
}

typedef struct {
    Socket fd[2]; /* IPv4, IPv6-only. No IPv4-mapped aliases. */
    unsigned next;
} Lan;

typedef union {
    struct sockaddr addr;
    struct sockaddr_in v4;
    struct sockaddr_in6 v6;
} Endpoint;

static socklen_t endpoint(Endpoint *out,int family,const FcLanAddress *ip,uint16_t port){
    memset(out,0,sizeof *out);
    if(family==AF_INET){
#ifdef __APPLE__
        out->v4.sin_len=sizeof out->v4;
#endif
        out->v4.sin_family=AF_INET;
        out->v4.sin_port=htons(port);
        if(ip)memcpy(&out->v4.sin_addr,ip->bytes,4);
        return sizeof out->v4;
    }
#ifdef __APPLE__
    out->v6.sin6_len=sizeof out->v6;
#endif
    out->v6.sin6_family=AF_INET6;
    out->v6.sin6_port=htons(port);
    if(ip){
        memcpy(&out->v6.sin6_addr,ip->bytes,16);
        out->v6.sin6_scope_id=ip->scope;
    }
    return sizeof out->v6;
}

/* Return the address family for a usable unicast endpoint. Scope is
   meaningful only within this machine, and only for link-local IPv6. */
static int address(const struct sockaddr *addr,FcLanAddress *ip){
    *ip=(FcLanAddress){0};
    if(addr->sa_family==AF_INET){
        const struct sockaddr_in *v4=(const struct sockaddr_in *)addr;
        memcpy(ip->bytes,&v4->sin_addr,4);
        if(!ip->bytes[0] || ip->bytes[0]>=224)return 0;
        ip->family=4;
    }else if(addr->sa_family==AF_INET6){
        const struct sockaddr_in6 *v6=(const struct sockaddr_in6 *)addr;
        const struct in6_addr *a=&v6->sin6_addr;
        if(IN6_IS_ADDR_UNSPECIFIED(a) || IN6_IS_ADDR_MULTICAST(a) || IN6_IS_ADDR_V4MAPPED(a))
            return 0;
        memcpy(ip->bytes,a,16);
        if(IN6_IS_ADDR_LINKLOCAL(a)){
            ip->scope=v6->sin6_scope_id;
#ifdef __APPLE__
            /* Some BSD interface lists embed the zone in the second word. */
            if(!ip->scope)ip->scope=((uint32_t)ip->bytes[2]<<8)|ip->bytes[3];
            ip->bytes[2]=ip->bytes[3]=0;
#endif
        }
        ip->family=6;
    }
    return (int)ip->family;
}

void fc_lan_close(void *handle){
    Lan *lan=handle;
    if(!lan)return;
    for(int i=0;i<2;i++)if(lan->fd[i]!=INVALID_SOCKET)closesocket(lan->fd[i]);
#ifdef _WIN32
    WSACleanup();
#endif
    free(lan);
}

/* An unavailable family may be skipped. A port conflict must still
   reject a second host, even if the other family could bind. */
static int open_family(Socket *out,int family,uint16_t port){
#ifdef _WIN32
    Socket fd=WSASocketW(family,SOCK_DGRAM,IPPROTO_UDP,NULL,0,WSA_FLAG_NO_HANDLE_INHERIT);
    if(fd==INVALID_SOCKET)return 0;
    u_long nonblocking=1;
    if(ioctlsocket(fd,FIONBIO,&nonblocking))goto fail;
#else
    Socket fd=socket(family,SOCK_DGRAM,IPPROTO_UDP);
    if(fd==INVALID_SOCKET)return 0;
    if(fcntl(fd,F_SETFD,FD_CLOEXEC)<0)goto fail;
    int flags=fcntl(fd,F_GETFL);
    if(flags<0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0)goto fail;
#endif
    int only=1;
    if(family==AF_INET6 && setsockopt(fd,IPPROTO_IPV6,IPV6_V6ONLY,(const char *)&only,sizeof only)){
        closesocket(fd);
        return 0;
    }
    Endpoint local;
    socklen_t length=endpoint(&local,family,NULL,port);
    if(bind(fd,&local.addr,length)){
#ifdef _WIN32
        int error=WSAGetLastError();
        if(error!=WSAEADDRNOTAVAIL && error!=WSAEAFNOSUPPORT)goto fail;
#else
        if(errno!=EADDRNOTAVAIL && errno!=EAFNOSUPPORT)goto fail;
#endif
        closesocket(fd);
        return 0;
    }
    *out=fd;
    return 1;
fail:
    closesocket(fd);
    return -1;
}

void *fc_lan_open(uint16_t port){
    Lan *lan=malloc(sizeof *lan);
    if(!lan)return NULL;
#ifdef _WIN32
    WSADATA startup;
    if(WSAStartup(MAKEWORD(2,2),&startup)){free(lan);return NULL;}
#endif
    *lan=(Lan){{INVALID_SOCKET,INVALID_SOCKET},0};
    int v4=open_family(&lan->fd[0],AF_INET,port);
    int v6=open_family(&lan->fd[1],AF_INET6,port);
    if(v4>=0 && v6>=0 && (v4 || v6))return lan;
    fc_lan_close(lan);
    return NULL;
}

static int socket_error(int receiving){
    /* ICMP for a previous datagram can arrive during a later operation,
       including while joining another address returned for the same name. */
#ifdef _WIN32
    int error=WSAGetLastError();
    if(receiving && error==WSAEMSGSIZE)return 0;
    if(error==WSAEWOULDBLOCK || error==WSAEINTR || error==WSAENOBUFS ||
       error==WSAECONNRESET || error==WSAECONNREFUSED || error==WSAENETRESET)return 0;
    if(error==WSAEAFNOSUPPORT || error==WSAEADDRNOTAVAIL ||
       error==WSAENETUNREACH || error==WSAEHOSTUNREACH)return receiving?0:-2;
#else
    if(errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR || errno==ENOBUFS ||
       errno==ECONNREFUSED || errno==ECONNRESET || errno==ENETRESET)return 0;
    if(errno==EAFNOSUPPORT || errno==EADDRNOTAVAIL ||
       errno==ENETUNREACH || errno==EHOSTUNREACH)return receiving?0:-2;
#endif
    return -1;
}

int fc_lan_send(void *handle,const FcLanAddress *ip,uint16_t port,const uint8_t *data,uint32_t size){
    Lan *lan=handle;
    if(!lan || !ip || !data || !port || size>65507)return -1;
    if(ip->family!=4 && ip->family!=6)return -2;
    Socket fd=lan->fd[ip->family==6];
    if(fd==INVALID_SOCKET)return -2;
    Endpoint peer;
    socklen_t length=endpoint(&peer,ip->family==6?AF_INET6:AF_INET,ip,port);
    FcLanAddress check;
    if(!address(&peer.addr,&check) || check.scope!=ip->scope)return -1;
    if(ip->family==6 && IN6_IS_ADDR_LINKLOCAL(&peer.v6.sin6_addr) && !ip->scope)return -2;
    int n=(int)sendto(fd,(const char *)data,(int)size,0,&peer.addr,length);
    if(n<0)return socket_error(0);
    return n==(int)size?1:-1;
}

static int receive(Socket fd,FcLanAddress *ip,uint16_t *port,uint8_t *data,uint32_t capacity){
    Endpoint peer={0};
#ifdef _WIN32
    int length=sizeof peer;
    int n=recvfrom(fd,(char *)data,(int)capacity,0,&peer.addr,&length);
    if(n<0)return socket_error(1);
#else
    struct iovec buffer={data,capacity};
    struct msghdr msg={0};
    msg.msg_name=&peer;
    msg.msg_namelen=sizeof peer;
    msg.msg_iov=&buffer;
    msg.msg_iovlen=1;
    int n=(int)recvmsg(fd,&msg,0);
    if(n<0)return socket_error(1);
    if(msg.msg_flags&MSG_TRUNC)return 0;
#endif
    FcLanAddress sender;
    if(!n || !address(&peer.addr,&sender))return 0;
    uint16_t source=sender.family==4?peer.v4.sin_port:peer.v6.sin6_port;
    if(!source)return 0;
    *ip=sender;
    *port=ntohs(source);
    return n;
}

int fc_lan_recv(void *handle,FcLanAddress *ip,uint16_t *port,uint8_t *data,uint32_t capacity){
    Lan *lan=handle;
    if(!lan || !ip || !port || !data || !capacity || capacity>INT_MAX)return -1;
    /* At most one read per socket. Alternate after each packet so a busy
       family cannot starve the other. */
    for(unsigned i=0;i<2;i++){
        unsigned index=lan->next^i;
        if(lan->fd[index]==INVALID_SOCKET)continue;
        int n=receive(lan->fd[index],ip,port,data,capacity);
        if(n){
            lan->next=index^1;
            return n;
        }
    }
    return 0;
}

static void add_unique(FcLanAddress ip,FcLanAddress *ips,uint32_t *count){
    for(uint32_t i=0;i<*count;i++)
        if(ips[i].family==ip.family && ips[i].scope==ip.scope &&
           !memcmp(ips[i].bytes,ip.bytes,sizeof ip.bytes))return;
    ips[(*count)++]=ip;
}

static void add_interface(const Lan *lan,const struct sockaddr *addr,uint32_t index,
                          FcLanAddress *ips,uint32_t *count){
    FcLanAddress ip;
    if(!address(addr,&ip) || lan->fd[ip.family==6]==INVALID_SOCKET)return;
    if(ip.family==4){
        if(ip.bytes[0]==127)return;
    }else{
        const struct in6_addr *v6=&((const struct sockaddr_in6 *)addr)->sin6_addr;
        if(IN6_IS_ADDR_LOOPBACK(v6))return;
        if(IN6_IS_ADDR_LINKLOCAL(v6) && !ip.scope){
            if(!index)return;
            ip.scope=index;
        }
    }
    add_unique(ip,ips,count);
}

int fc_lan_addresses(void *handle,FcLanAddress *ips,uint32_t capacity){
    if(!handle || (!ips && capacity) || capacity>INT_MAX)return -1;
    if(!capacity)return 0;
    uint32_t count=0;
#ifdef _WIN32
    ULONG bytes=16384;
    ULONG flags=GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER;
    for(int attempt=0;attempt<3 && bytes<=1024*1024;attempt++){
        IP_ADAPTER_ADDRESSES *list=malloc(bytes);
        if(!list)return -1;
        ULONG result=GetAdaptersAddresses(AF_UNSPEC,flags,NULL,list,&bytes);
        if(result==NO_ERROR){
            for(IP_ADAPTER_ADDRESSES *p=list;p && count<capacity;p=p->Next){
                if(p->OperStatus!=IfOperStatusUp || p->IfType==IF_TYPE_SOFTWARE_LOOPBACK)continue;
                for(IP_ADAPTER_UNICAST_ADDRESS *a=p->FirstUnicastAddress;a && count<capacity;a=a->Next)
                    if(a->Address.lpSockaddr)
                        add_interface(handle,a->Address.lpSockaddr,p->Ipv6IfIndex,ips,&count);
            }
        }
        free(list);
        if(result==NO_ERROR || result==ERROR_NO_DATA)return (int)count;
        if(result!=ERROR_BUFFER_OVERFLOW)break;
    }
    return -1;
#else
    struct ifaddrs *list;
    if(getifaddrs(&list))return -1;
    for(struct ifaddrs *p=list;p && count<capacity;p=p->ifa_next){
        if(!p->ifa_addr || (p->ifa_flags&(IFF_UP|IFF_LOOPBACK))!=IFF_UP)continue;
        unsigned index=p->ifa_addr->sa_family==AF_INET6?if_nametoindex(p->ifa_name):0;
        add_interface(handle,p->ifa_addr,index,ips,&count);
    }
    freeifaddrs(list);
    return (int)count;
#endif
}

/* getaddrinfo may block in a system name service even after leaving the
   lobby. Bound the number of such workers, and give each its own copy of
   all inputs and outputs, independent of the sockets and game state. */
enum { MAX_WORKERS=4, MAX_ANSWERS=64 };
static atomic_uint workers;
typedef struct {
    atomic_uint owners;
    char name[255];
    FcLanAddress ips[MAX_ANSWERS];
    uint32_t count;
} Query;

void fc_lan_cancel(void *query){
    Query *q=query;
    if(q && atomic_fetch_sub(&q->owners,1)==1)free(q);
}

static void lookup(Query *q){
    struct addrinfo hints={0},*list=NULL;
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_DGRAM;
    hints.ai_protocol=IPPROTO_UDP;
    if(getaddrinfo(q->name,NULL,&hints,&list))return;
    for(struct addrinfo *p=list;p && q->count<MAX_ANSWERS;p=p->ai_next){
        FcLanAddress ip;
        if(p->ai_addr && address(p->ai_addr,&ip))add_unique(ip,q->ips,&q->count);
    }
    freeaddrinfo(list);
}

#ifdef _WIN32
static unsigned __stdcall resolve_worker(void *arg){
    WSADATA startup;
    if(!WSAStartup(MAKEWORD(2,2),&startup)){
        lookup(arg);
        WSACleanup();
    }
#else
static void *resolve_worker(void *arg){
    lookup(arg);
#endif
    atomic_fetch_sub(&workers,1);
    fc_lan_cancel(arg);
    return 0;
}

void *fc_lan_resolve(const char *name){
    if(!name || !*name || strlen(name)>=sizeof(((Query *)0)->name))return NULL;
    Query *q=calloc(1,sizeof *q);
    if(!q)return NULL;
    strcpy(q->name,name);
    atomic_init(&q->owners,2);
    if(atomic_fetch_add(&workers,1)<MAX_WORKERS){
#ifdef _WIN32
        uintptr_t thread=_beginthreadex(NULL,0,resolve_worker,q,0,NULL);
        if(thread){
            CloseHandle((HANDLE)thread);
            return q;
        }
#else
        pthread_t thread;
        if(!pthread_create(&thread,NULL,resolve_worker,q)){
            pthread_detach(thread);
            return q;
        }
#endif
    }
    atomic_fetch_sub(&workers,1);
    free(q);
    return NULL;
}

int fc_lan_poll(void *query,FcLanAddress *ips,uint32_t capacity){
    Query *q=query;
    if(!q || !ips || !capacity)return -1;
    /* With the caller still holding a reference, a count of one means
       the worker has published its final result and dropped its own. */
    if(atomic_load(&q->owners)!=1)return 0;
    if(!q->count)return -1;
    uint32_t n=q->count<capacity?q->count:capacity;
    memcpy(ips,q->ips,n*sizeof *ips);
    return (int)n;
}
