/* Stage 149: Linux SOCK_SEQPACKET and abstract AF_UNIX names on the guest socket bridge (guest_events.c). */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../guest_events.h"
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *out){(void)p;*out=1;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;(void)c;*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;(void)c;}
/* the on-disk files of an abstract name (guest_events.c: <user temp>/nvg-abstract/<sha256(name)[0:16] hex>[.lock]) */
#include <CommonCrypto/CommonDigest.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
static const char *name_path(const char *name){
    static char path[1024];char dir[900];size_t n=confstr(_CS_DARWIN_USER_TEMP_DIR,dir,sizeof dir);assert(n&&n<sizeof dir);
    unsigned char h[CC_SHA256_DIGEST_LENGTH];CC_SHA256(name,(CC_LONG)strlen(name),h);
    int k=snprintf(path,sizeof path,"%snvg-abstract/",dir);
    for(int i=0;i<16;i++)k+=snprintf(path+k,sizeof path-k,"%02x",h[i]);
    return path;
}
static int name_files(const char *name){
    char lp[1100];snprintf(lp,sizeof lp,"%s.lock",name_path(name));struct stat st;
    return !lstat(name_path(name),&st)+!lstat(lp,&st);
}
static uint32_t abstract(uint8_t a[110],const char *name){
    memset(a,0,110);a[0]=1;size_t n=strlen(name);memcpy(a+3,name,n);return (uint32_t)(3+n);
}
static int so_type(int fd){int32_t t=0;uint32_t n=4;assert(!nvg_guest_getsockopt(fd,1,3,&t,&n)&&n==4);return t;}
struct writer {int fd,id;};
static void *write_many(void *p){
    struct writer *w=p;unsigned char buf[600];
    for(int i=0;i<400;i++){
        size_t n=(size_t)(1+(i*37+w->id*11)%sizeof(buf));
        memset(buf,(unsigned char)(w->id*64+i%61),n);buf[0]=(unsigned char)w->id;
        assert(nvg_guest_send(w->fd,buf,n,0)==(ssize_t)n);
    }
    return NULL;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location();
    char name[64];snprintf(name,sizeof name,"nvg-seq-test-%d",(int)getpid());
    uint8_t addr[110];uint32_t alen=abstract(addr,name);
    /* listener on an abstract name, Linux type and a second bind refused while it lives */
    int server=nvg_guest_socket(1,5|0x80000,0);assert(server>=3&&so_type(server)==5&&nvg_guest_getfd(server)==1);
    assert(!nvg_guest_bind(server,addr,alen)&&!nvg_guest_listen(server,128));
    int other=nvg_guest_socket(1,5,0);assert(nvg_guest_bind(other,addr,alen)<0&&*e==98);assert(!nvg_guest_close(other));
    int client=nvg_guest_socket(1,5|0x80000,0);assert(!nvg_guest_connect(client,addr,alen));
    uint8_t peer[110];uint32_t peerlen=sizeof peer;
    int acc=nvg_guest_accept4(server,peer,&peerlen,0x80000);assert(acc>=3&&so_type(acc)==5&&nvg_guest_getfd(acc)==1);
    assert(nvg_guest_accept4(server,NULL,NULL,0x1)<0&&*e==22);
    /* peer credentials from the kernel */
    int32_t cred[3];uint32_t cn=12;assert(!nvg_guest_getsockopt(acc,1,17,cred,&cn)&&cn==12);
    assert(cred[0]==getpid()&&cred[1]==(int32_t)getuid());
    /* message boundaries, empty messages, read/write */
    char buf[64];
    assert(nvg_guest_send(client,"hello",5,0)==5&&nvg_guest_send(client,"",0,0)==0&&nvg_guest_send(client,"world!!",7,0)==7);
    assert(nvg_guest_recv(acc,buf,sizeof buf,0)==5&&!memcmp(buf,"hello",5));
    assert(nvg_guest_recv(acc,buf,sizeof buf,0)==0);
    assert(nvg_guest_recv(acc,buf,sizeof buf,0)==7&&!memcmp(buf,"world!!",7));
    assert(nvg_guest_write(client,"abc",3)==3&&nvg_guest_write(client,"de",2)==2);
    assert(nvg_guest_read(acc,buf,2)==2&&!memcmp(buf,"ab",2));   /* the rest of "abc" is discarded */
    assert(nvg_guest_read(acc,buf,8)==2&&!memcmp(buf,"de",2));
    /* truncation flag on recvmsg, the next message intact */
    assert(nvg_guest_send(client,"0123456789",10,0)==10&&nvg_guest_send(client,"next",4,0)==4);
    struct nvg_iovec iv={buf,4};struct nvg_msghdr m={.iov=&iv,.iovlen=1};
    assert(nvg_guest_recvmsg(acc,&m,0)==4&&(m.flags&0x20)&&!memcmp(buf,"0123",4));
    m.flags=0;iv.length=sizeof buf;assert(nvg_guest_recvmsg(acc,&m,0)==4&&!(m.flags&0x20)&&!memcmp(buf,"next",4));
    /* limits and refusals */
    size_t big=212961;char *huge=calloc(1,big);assert(nvg_guest_send(client,huge,big,0)<0&&*e==90);
    assert(nvg_guest_send(client,huge,big-1,0)==(ssize_t)(big-1));
    assert(nvg_guest_recv(acc,huge,big,0)==(ssize_t)(big-1));free(huge);
    assert(nvg_guest_recv(acc,buf,4,2)<0&&*e==95);   /* MSG_PEEK */
    /* a SEQPACKET socket passed with SCM_RIGHTS stays SEQPACKET */
    int sp[2];assert(!nvg_guest_socketpair(1,5,0,sp)&&so_type(sp[0])==5&&so_type(sp[1])==5);
    uint8_t control[24]={0},received[24]={0};struct nvg_cmsghdr ch={20,1,1};memcpy(control,&ch,16);memcpy(control+16,&sp[0],4);
    struct nvg_iovec sv={"fd",2};struct nvg_msghdr sm={.iov=&sv,.iovlen=1,.control=control,.controllen=24};
    assert(nvg_guest_sendmsg(client,&sm,0)==2);
    iv.length=sizeof buf;struct nvg_msghdr rm={.iov=&iv,.iovlen=1,.control=received,.controllen=24};
    assert(nvg_guest_recvmsg(acc,&rm,0x40000000)==2&&rm.controllen==24&&!memcmp(buf,"fd",2));
    int got;memcpy(&got,received+16,4);assert(got>=3&&so_type(got)==5&&nvg_guest_getfd(got)==1);
    assert(nvg_guest_send(sp[1],"x",1,0)==1&&nvg_guest_send(sp[1],"yz",2,0)==2);
    assert(nvg_guest_recv(got,buf,8,0)==1&&nvg_guest_recv(got,buf,8,0)==2);
    assert(!nvg_guest_close(got)&&!nvg_guest_close(sp[0]));
    /* non-blocking: EAGAIN with nothing queued */
    int nb[2];assert(!nvg_guest_socketpair(1,5|0x800,0,nb));
    assert(nvg_guest_recv(nb[0],buf,8,0)<0&&*e==11&&nvg_guest_recv(nb[0],buf,8,0x40)<0&&*e==11);
    assert(nvg_guest_send(nb[1],"q",1,0)==1&&nvg_guest_recv(nb[0],buf,8,0)==1&&buf[0]=='q');
    assert(!nvg_guest_close(nb[0])&&!nvg_guest_close(nb[1])&&!nvg_guest_close(sp[1]));
    /* concurrent writers never interleave frames */
    pthread_t t[2];struct writer w[2]={{client,1},{client,2}};
    for(int i=0;i<2;i++)assert(!pthread_create(&t[i],NULL,write_many,&w[i]));
    int seen[3]={0};unsigned char rb[700];
    for(int k=0;k<800;k++){
        ssize_t r=nvg_guest_recv(acc,rb,sizeof rb,0);assert(r>0);
        int id=rb[0];assert(id==1||id==2);int i=seen[id]++;
        assert((size_t)r==(size_t)(1+(i*37+id*11)%600));
        for(ssize_t j=1;j<r;j++)assert(rb[j]==(unsigned char)(id*64+i%61));
    }
    for(int i=0;i<2;i++)pthread_join(t[i],NULL);
    assert(seen[1]==400&&seen[2]==400);
    /* orderly shutdown reads as 0; the abstract name goes with its last descriptor */
    assert(!nvg_guest_close(client)&&nvg_guest_recv(acc,buf,8,0)==0);
    int dup=nvg_guest_dup(server,3,1);assert(dup>=3&&!nvg_guest_close(server));
    int probe=nvg_guest_socket(1,5,0);assert(!nvg_guest_connect(probe,addr,alen));assert(!nvg_guest_close(probe));
    assert(!nvg_guest_close(dup));
    probe=nvg_guest_socket(1,5,0);assert(nvg_guest_connect(probe,addr,alen)<0&&*e==111);assert(!nvg_guest_close(probe));
    /* nothing of the name stays on disk: neither the socket file nor its lock */
    assert(!name_files(name));
    assert(!nvg_guest_close(acc));
    /* a process that exits normally without closing frees its names (Linux closes its sockets at exit) */
    pid_t child=fork();
    if(!child){int s=nvg_guest_socket(1,5,0);if(nvg_guest_bind(s,addr,alen)||nvg_guest_listen(s,1))_exit(1);exit(0);}
    int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));
    assert(!name_files(name));
    /* a name left by a process that died without any cleanup (_exit) is replaced */
    child=fork();
    if(!child){int s=nvg_guest_socket(1,5,0);if(nvg_guest_bind(s,addr,alen)||nvg_guest_listen(s,1))_exit(1);_exit(0);}
    assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));
    assert(name_files(name)==2);
    server=nvg_guest_socket(1,5,0);assert(!nvg_guest_bind(server,addr,alen));assert(!nvg_guest_close(server));
    assert(!name_files(name));
    /* a lock file removed under a binder (the owner's release racing with it) is not trusted: the bind locks the new one */
    {
        char lp[1100];snprintf(lp,sizeof lp,"%s.lock",name_path(name));
        int stale=open(lp,O_RDWR|O_CREAT,0600);assert(stale>=0);assert(!unlink(lp));
        assert(!flock(stale,LOCK_EX|LOCK_NB));   /* holds the unlinked inode */
        server=nvg_guest_socket(1,5,0);assert(!nvg_guest_bind(server,addr,alen));
        int s2=nvg_guest_socket(1,5,0);assert(nvg_guest_bind(s2,addr,alen)<0&&*e==98);assert(!nvg_guest_close(s2));
        assert(!nvg_guest_close(server));close(stale);assert(!name_files(name));
    }
    /* the same name as a filesystem path is unaffected, and STREAM sockets take abstract names too */
    int st=nvg_guest_socket(1,1,0);assert(so_type(st)==1&&!nvg_guest_bind(st,addr,alen)&&!nvg_guest_close(st));
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_SEQPACKET PASS: framed SOCK_SEQPACKET (boundaries, empty, truncation, EMSGSIZE, rights, concurrency, EAGAIN, EOF), abstract names (in use, lifetime, stale), accept4, SO_TYPE, SO_PEERCRED");
}
