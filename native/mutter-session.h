// Dedicated GNOME Docker sessions use the compositor's native screencast API.
#include <sys/socket.h>
#include <sys/un.h>
#define MUTTER_RD "org.gnome.Mutter.RemoteDesktop"
#define MUTTER_SC "org.gnome.Mutter.ScreenCast"
static int mutter_node(sd_bus_message *m,void *userdata,sd_bus_error *error){
 (void)error;
 return sd_bus_message_read(m,"u",(uint32_t*)userdata)<0?-1:0;
}
static tr_portal_session_t *mutter_open(bool show_cursor){
 sd_bus *bus=NULL;sd_bus_message *reply=NULL;sd_bus_slot *slot=NULL;
 char rd[256]={0},sc[256]={0},stream[256]={0},*id=NULL;
 const char *path=NULL;
 uint32_t node=0;
 int fd=-1;
 tr_portal_session_t *ps=NULL;
 if(sd_bus_open_user(&bus)<0)goto fail;
 if(sd_bus_call_method(bus,MUTTER_RD,"/org/gnome/Mutter/RemoteDesktop",MUTTER_RD,"CreateSession",NULL,&reply,"")<0||
    sd_bus_message_read(reply,"o",&path)<0)goto fail;
 snprintf(rd,sizeof rd,"%s",path);reply=sd_bus_message_unref(reply);
 if(sd_bus_get_property_string(bus,MUTTER_RD,rd,MUTTER_RD ".Session","SessionId",NULL,&id)<0)goto fail;
 if(sd_bus_call_method(bus,MUTTER_SC,"/org/gnome/Mutter/ScreenCast",MUTTER_SC,"CreateSession",NULL,&reply,
    "a{sv}",1,"remote-desktop-session-id","s",id)<0||sd_bus_message_read(reply,"o",&path)<0)goto fail;
 snprintf(sc,sizeof sc,"%s",path);reply=sd_bus_message_unref(reply);
 int record;
 if(getenv("RGB_GNOME_VIRTUAL"))
  record=sd_bus_call_method(bus,MUTTER_SC,sc,MUTTER_SC ".Session","RecordVirtual",NULL,&reply,
      "a{sv}",1,"cursor-mode","u",show_cursor?1u:0u);
 else record=sd_bus_call_method(bus,MUTTER_SC,sc,MUTTER_SC ".Session","RecordMonitor",NULL,&reply,
      "sa{sv}","Meta-0",1,"cursor-mode","u",show_cursor?1u:0u);
 if(record<0||sd_bus_message_read(reply,"o",&path)<0)goto fail;
 snprintf(stream,sizeof stream,"%s",path);reply=sd_bus_message_unref(reply);
 if(sd_bus_match_signal(bus,&slot,MUTTER_SC,stream,MUTTER_SC ".Stream","PipeWireStreamAdded",mutter_node,&node)<0)goto fail;
 if(sd_bus_call_method(bus,MUTTER_RD,rd,MUTTER_RD ".Session","Start",NULL,NULL,"")<0)goto fail;
 for(int i=0;i<100&&!node;i++){
  while(sd_bus_process(bus,NULL)>0){}
  if(!node)sd_bus_wait(bus,100000);
 }
 if(!node)goto fail;
 struct sockaddr_un addr={.sun_family=AF_UNIX};
 const char *runtime=getenv("XDG_RUNTIME_DIR");
 if(!runtime||snprintf(addr.sun_path,sizeof addr.sun_path,"%s/pipewire-0",runtime)>=(int)sizeof addr.sun_path)goto fail;
 fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
 if(fd<0||connect(fd,(void*)&addr,sizeof addr)<0)goto fail;
 ps=calloc(1,sizeof *ps);
 if(!ps)goto fail;
 ps->base.ops=&tr_portal_sdbus_input_ops;
 atomic_init(&ps->refcount,1);
 pthread_mutex_init(&ps->mu,NULL);
 pthread_mutex_init(&ps->cb_mu,NULL);
 pthread_mutex_init(&ps->monitor_join_mu,NULL);
 atomic_init(&ps->open,true);atomic_init(&ps->monitor_stop,false);
 ps->monitor_wake_fd=-1;
 ps->bus=bus;ps->pw_fd=fd;ps->stream_node_id=node;ps->mutter=true;
 snprintf(ps->session_handle,sizeof ps->session_handle,"%s",rd);
 snprintf(ps->mutter_stream,sizeof ps->mutter_stream,"%s",stream);
 unsigned w=1920,h=1080;
 if(getenv("RGB_GNOME_VIRTUAL")){
  w=atoi(getenv("RGB_CAPTURE_WIDTH")?getenv("RGB_CAPTURE_WIDTH"):"1920");
  h=atoi(getenv("RGB_CAPTURE_HEIGHT")?getenv("RGB_CAPTURE_HEIGHT"):"1080");
 }
 atomic_init(&ps->stream_size_packed,pack_stream_size(w,h));
 sd_bus_slot_unref(slot);free(id);
 tr_portal_monitor_start(ps);
 fprintf(stderr,"[mutter] native stream node=%u\n",node);
 return ps;
fail:
 if(rd[0]&&bus)sd_bus_call_method(bus,MUTTER_RD,rd,MUTTER_RD ".Session","Stop",NULL,NULL,"");
 sd_bus_message_unref(reply);sd_bus_slot_unref(slot);sd_bus_unref(bus);free(id);
 if(fd>=0)close(fd);
 fprintf(stderr,"[mutter] unable to start native capture\n");
 return NULL;
}
