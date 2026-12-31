/* Headless candidate host for paired renders; input/output are stereo f32 LE.
 * Controls: ordered TSV `sample id physical_value`; sample -1 is pre-activate.
 * Optional transport events take effect at exact callback boundaries. */
#include <clap/clap.h>
#include "render_transport_v2.h"
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {int64_t sample;clap_event_param_value_t event;} control;
typedef struct {clap_event_param_value_t *events;uint32_t count;} event_list;
static int restart_requested, callback_requested;
static const void *CLAP_ABI extension(const clap_host_t *h,const char *id){(void)h;(void)id;return NULL;}
static void CLAP_ABI request(const clap_host_t *h){(void)h;}
static void CLAP_ABI restart(const clap_host_t *h){(void)h;restart_requested=1;}
static void CLAP_ABI callback(const clap_host_t *h){(void)h;callback_requested=1;}
static const clap_host_t host={.clap_version=CLAP_VERSION_INIT,.name="RC20 paired candidate renderer",
 .vendor="Local",.url="",.version="1",.get_extension=extension,.request_restart=restart,
 .request_process=request,.request_callback=callback};
static uint32_t CLAP_ABI event_count(const clap_input_events_t *e){return ((event_list*)e->ctx)->count;}
static const clap_event_header_t *CLAP_ABI event_get(const clap_input_events_t *e,uint32_t i){event_list *l=e->ctx;return i<l->count?&l->events[i].header:NULL;}
static void fail(const char *text){fprintf(stderr,"%s\n",text);exit(1);}

int main(int argc,char **argv){
 FILE *transport_script=NULL;
 if (argc>=12&&!strcmp(argv[argc-2],"--transport-events")) {
  transport_script=fopen(argv[argc-1],"r");
  if(!transport_script)fail("Cannot open transport events");
  argc-=2;
 }
 if(argc!=10&&argc!=11)fail("Usage: render_clap_v2 plugin input.f32 output.f32 controls.tsv rate block tempo start_beats playing [bundle_path] [--transport-events FILE]");
 unsigned endian=1;if(*(unsigned char*)&endian!=1)fail("Little-endian host required");
 double rate=strtod(argv[5],NULL),tempo=strtod(argv[7],NULL),beat=strtod(argv[8],NULL);
 unsigned block=(unsigned)strtoul(argv[6],NULL,10);int playing=atoi(argv[9])!=0;
 if(!isfinite(rate)||rate<1000||rate>1536000||!isfinite(tempo)||tempo<=0||!isfinite(beat)||fabs(beat)>1000000||!block||block>8192)fail("Invalid render context");
 FILE *input=fopen(argv[2],"rb");if(!input)fail("Cannot open input");
 if(fseek(input,0,SEEK_END))fail("Cannot seek input");
 long bytes=ftell(input);
 if(bytes<=0||bytes%8||bytes>134217728||fseek(input,0,SEEK_SET))fail("Invalid/oversized input");
 size_t frames=(size_t)bytes/8;float *pcm=malloc((size_t)bytes),*output=malloc((size_t)bytes);
 rs_render_transport transport={0,tempo,beat,beat*60/tempo,playing}, next={0};
 int have_next=rs_render_transport_read(transport_script,&next,0,frames,rate);
 if(have_next<0||!rs_render_transport_valid(transport,have_next?next.frame:(int64_t)frames,rate))
  fail("Invalid transport events or position");
 float *scratch=calloc((size_t)block*4,sizeof(float));
 control *controls=calloc(65536,sizeof(*controls));clap_event_param_value_t *events=calloc(65536,sizeof(*events));
 if(!pcm||!output||!scratch||!controls||!events)fail("Allocation failed");
 if(fread(pcm,1,(size_t)bytes,input)!=(size_t)bytes)fail("Input read failed");
 fclose(input);
 for(size_t i=0;i<frames*2;++i)if(!isfinite(pcm[i]))fail("Nonfinite input");
 FILE *settings=fopen(argv[4],"r");if(!settings)fail("Cannot open controls");
 unsigned count=0;long long sample;unsigned id;double value;
 int fields;
 while((fields=fscanf(settings,"%lld %u %lf",&sample,&id,&value))==3){
  if(count==65536||sample< -1||(sample>=0&&(uint64_t)sample>=frames)||!isfinite(value)||
   (count&&sample<controls[count-1].sample))fail("Invalid controls/order");
  controls[count]=(control){.sample=sample,.event={.header={.size=sizeof(clap_event_param_value_t),
   .space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_PARAM_VALUE},.param_id=id,
   .note_id=-1,.port_index=-1,.channel=-1,.key=-1,.value=value}};++count;
 }
 if(fields!=EOF)fail("Malformed control file");
 fclose(settings);
 void *handle=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!handle)fail(dlerror());
 const clap_plugin_entry_t *entry=dlsym(handle,"clap_entry");if(!entry||!entry->init(argc==11?argv[10]:argv[1]))fail("CLAP entry init failed");
 const clap_plugin_factory_t *factory=entry->get_factory(CLAP_PLUGIN_FACTORY_ID);if(!factory)fail("No CLAP factory");
 const clap_plugin_t *p=factory->create_plugin(factory,&host,"local.retro-study.color-rack-native");
 if(!p||!p->init(p))fail("Plugin init failed");
 const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);if(!params)fail("Missing params");
 /* Reject ignored IDs/ranges before rendering, rather than silently compare
  * different scenarios. The plugin's parameter text parser checks enum holes. */
 for(unsigned i=0;i<count;++i){char text[64];double parsed;
  int found=0;
  for(uint32_t j=0;j<params->count(p);++j){clap_param_info_t info;
   if(params->get_info(p,j,&info)&&info.id==controls[i].event.param_id){
    double v=controls[i].event.value;
    if(v<info.min_value||v>info.max_value||((info.flags&CLAP_PARAM_IS_STEPPED)&&v!=floor(v)))fail("Invalid stepped/ranged value");
    found=1;break;
   }
  }
  if(!found)fail("Unknown control ID");
  snprintf(text,sizeof(text),"%.17g",controls[i].event.value);
  if(!params->text_to_value(p,controls[i].event.param_id,text,&parsed)||parsed!=controls[i].event.value)fail("Unsupported control value");
 }
 event_list list={.events=events};clap_input_events_t in={.ctx=&list,.size=event_count,.get=event_get};
 unsigned cursor=0;while(cursor<count&&controls[cursor].sample<0){events[list.count++]=controls[cursor++].event;}
 params->flush(p,&in,NULL);
 const clap_plugin_render_t *mode=p->get_extension(p,CLAP_EXT_RENDER);if(mode&&!mode->set(p,CLAP_RENDER_OFFLINE))fail("Offline mode rejected");
 if(!p->activate(p,rate,1,block)||!p->start_processing(p))fail("Activation failed");
 const clap_plugin_latency_t *latency=p->get_extension(p,CLAP_EXT_LATENCY);unsigned delay=latency?latency->get(p):0;
 unsigned transport_updates=0;
 for(size_t at=0;at<frames;){
  if(have_next&&at==(size_t)next.frame){
   transport=next;
   have_next=rs_render_transport_read(transport_script,&next,transport.frame,frames,rate);
   if(have_next<0||!rs_render_transport_valid(transport,have_next?next.frame:(int64_t)frames,rate))
    fail("Invalid transport events or position");
   ++transport_updates;
  }
  unsigned n=frames-at<block?(unsigned)(frames-at):block;list.count=0;
  if(have_next&&(size_t)next.frame-at<n)n=(unsigned)((size_t)next.frame-at);
  while(cursor<count&&(uint64_t)controls[cursor].sample<at+n){
   events[list.count]=controls[cursor].event;events[list.count++].header.time=(uint32_t)((uint64_t)controls[cursor].sample-at);++cursor;
  }
  for(unsigned i=0;i<n;++i){scratch[i]=pcm[2*(at+i)];scratch[block+i]=pcm[2*(at+i)+1];}
  float *a[2]={scratch,scratch+block},*b[2]={scratch+2*block,scratch+3*block};
  clap_audio_buffer_t ai={.data32=a,.channel_count=2},ao={.data32=b,.channel_count=2};
  double elapsed=transport.playing?(double)(at-(size_t)transport.frame):0;
  double position=transport.beats+elapsed*transport.tempo/(60*rate);
  clap_event_transport_t t={.header={.size=sizeof(t),.space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_TRANSPORT},
   .flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_HAS_BEATS_TIMELINE|CLAP_TRANSPORT_HAS_SECONDS_TIMELINE|CLAP_TRANSPORT_HAS_TIME_SIGNATURE|(transport.playing?CLAP_TRANSPORT_IS_PLAYING:0),
   .song_pos_beats=(clap_beattime)llround(position*CLAP_BEATTIME_FACTOR),
   .song_pos_seconds=(clap_sectime)llround((transport.seconds+elapsed/rate)*CLAP_SECTIME_FACTOR),
   .tempo=transport.tempo,.tsig_num=4,.tsig_denom=4};
  clap_process_t process={.steady_time=(int64_t)at,.frames_count=n,.transport=&t,.audio_inputs=&ai,.audio_outputs=&ao,
   .audio_inputs_count=1,.audio_outputs_count=1,.in_events=&in};
  if(p->process(p,&process)==CLAP_PROCESS_ERROR||restart_requested)fail("Process failed or requires unsupported lifecycle restart");
  if(callback_requested){callback_requested=0;p->on_main_thread(p);}
  for(unsigned i=0;i<n;++i)for(unsigned c=0;c<2;++c){float v=b[c][i];if(!isfinite(v))fail("Nonfinite output");output[2*(at+i)+c]=v;}
  at+=n;
 }
 if(transport_script)fclose(transport_script);
 p->stop_processing(p);p->deactivate(p);p->destroy(p);entry->deinit();dlclose(handle);
 FILE *target=fopen(argv[3],"wb");if(!target||fwrite(output,1,(size_t)bytes,target)!=(size_t)bytes)fail("Output write failed");
 if(fclose(target))fail("Output close failed");
 printf("{\"frames\":%zu,\"latency_samples\":%u,\"transport_updates\":%u}\n",frames,delay,transport_updates);
 free(pcm);free(output);free(scratch);free(controls);free(events);return 0;
}
