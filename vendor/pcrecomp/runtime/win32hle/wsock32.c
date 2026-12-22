#include "win32hle.h"
void hle_ws_poll(void) {}
static void w_EnumProtocolsA(void) { hle_fatal("Windows prototype: Winsock EnumProtocolsA is unsupported"); }
static void w_bind(void) { hle_fatal("Windows prototype: Winsock bind is unsupported"); }
static void w_closesocket(void) { hle_fatal("Windows prototype: Winsock closesocket is unsupported"); }
static void w_connect(void) { hle_fatal("Windows prototype: Winsock connect is unsupported"); }
static void w_getsockname(void) { hle_fatal("Windows prototype: Winsock getsockname is unsupported"); }
static void w_getsockopt(void) { hle_fatal("Windows prototype: Winsock getsockopt is unsupported"); }
static void w_htonl(void) { hle_fatal("Windows prototype: Winsock htonl is unsupported"); }
static void w_htons(void) { hle_fatal("Windows prototype: Winsock htons is unsupported"); }
static void w_inet_addr(void) { hle_fatal("Windows prototype: Winsock inet_addr is unsupported"); }
static void w_inet_ntoa(void) { hle_fatal("Windows prototype: Winsock inet_ntoa is unsupported"); }
static void w_ioctlsocket(void) { hle_fatal("Windows prototype: Winsock ioctlsocket is unsupported"); }
static void w_listen(void) { hle_fatal("Windows prototype: Winsock listen is unsupported"); }
static void w_ntohl(void) { hle_fatal("Windows prototype: Winsock ntohl is unsupported"); }
static void w_ntohs(void) { hle_fatal("Windows prototype: Winsock ntohs is unsupported"); }
static void w_recv(void) { hle_fatal("Windows prototype: Winsock recv is unsupported"); }
static void w_recvfrom(void) { hle_fatal("Windows prototype: Winsock recvfrom is unsupported"); }
static void w_select(void) { hle_fatal("Windows prototype: Winsock select is unsupported"); }
static void w_send(void) { hle_fatal("Windows prototype: Winsock send is unsupported"); }
static void w_sendto(void) { hle_fatal("Windows prototype: Winsock sendto is unsupported"); }
static void w_setsockopt(void) { hle_fatal("Windows prototype: Winsock setsockopt is unsupported"); }
static void w_socket(void) { hle_fatal("Windows prototype: Winsock socket is unsupported"); }
static void w_gethostbyname(void) { hle_fatal("Windows prototype: Winsock gethostbyname is unsupported"); }
static void w_gethostname(void) { hle_fatal("Windows prototype: Winsock gethostname is unsupported"); }
static void w_WSAAsyncSelect(void) { hle_fatal("Windows prototype: Winsock WSAAsyncSelect is unsupported"); }
static void w_WSACancelAsyncRequest(void) { hle_fatal("Windows prototype: Winsock WSACancelAsyncRequest is unsupported"); }
static void w_WSAGetLastError(void) { hle_fatal("Windows prototype: Winsock WSAGetLastError is unsupported"); }
static void w_WSASetLastError(void) { hle_fatal("Windows prototype: Winsock WSASetLastError is unsupported"); }
static void w_WSAStartup(void) { hle_fatal("Windows prototype: Winsock WSAStartup is unsupported"); }
static void w_WSACleanup(void) { hle_fatal("Windows prototype: Winsock WSACleanup is unsupported"); }
const win32hle_shim win32hle_wsock32[] = {
{ "wsock32.dll#1111", w_EnumProtocolsA }, { "EnumProtocolsA", w_EnumProtocolsA },
{ "wsock32.dll#2", w_bind }, { "bind", w_bind },
{ "wsock32.dll#3", w_closesocket }, { "closesocket", w_closesocket },
{ "wsock32.dll#4", w_connect }, { "connect", w_connect },
{ "wsock32.dll#6", w_getsockname }, { "getsockname", w_getsockname },
{ "wsock32.dll#7", w_getsockopt }, { "getsockopt", w_getsockopt },
{ "wsock32.dll#8", w_htonl }, { "htonl", w_htonl },
{ "wsock32.dll#9", w_htons }, { "htons", w_htons },
{ "wsock32.dll#10", w_inet_addr }, { "inet_addr", w_inet_addr },
{ "wsock32.dll#11", w_inet_ntoa }, { "inet_ntoa", w_inet_ntoa },
{ "wsock32.dll#12", w_ioctlsocket }, { "ioctlsocket", w_ioctlsocket },
{ "wsock32.dll#13", w_listen }, { "listen", w_listen },
{ "wsock32.dll#14", w_ntohl }, { "ntohl", w_ntohl },
{ "wsock32.dll#15", w_ntohs }, { "ntohs", w_ntohs },
{ "wsock32.dll#16", w_recv }, { "recv", w_recv },
{ "wsock32.dll#17", w_recvfrom }, { "recvfrom", w_recvfrom },
{ "wsock32.dll#18", w_select }, { "select", w_select },
{ "wsock32.dll#19", w_send }, { "send", w_send },
{ "wsock32.dll#20", w_sendto }, { "sendto", w_sendto },
{ "wsock32.dll#21", w_setsockopt }, { "setsockopt", w_setsockopt },
{ "wsock32.dll#23", w_socket }, { "socket", w_socket },
{ "wsock32.dll#52", w_gethostbyname }, { "gethostbyname", w_gethostbyname },
{ "wsock32.dll#57", w_gethostname }, { "gethostname", w_gethostname },
{ "wsock32.dll#101", w_WSAAsyncSelect }, { "WSAAsyncSelect", w_WSAAsyncSelect },
{ "wsock32.dll#108", w_WSACancelAsyncRequest }, { "WSACancelAsyncRequest", w_WSACancelAsyncRequest },
{ "wsock32.dll#111", w_WSAGetLastError }, { "WSAGetLastError", w_WSAGetLastError },
{ "wsock32.dll#112", w_WSASetLastError }, { "WSASetLastError", w_WSASetLastError },
{ "wsock32.dll#115", w_WSAStartup }, { "WSAStartup", w_WSAStartup },
{ "wsock32.dll#116", w_WSACleanup }, { "WSACleanup", w_WSACleanup },
{0,0}};
