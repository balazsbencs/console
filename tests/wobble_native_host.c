#include <clap/clap.h>
#include "audio_activity.h"
#include "wobble.h"
#include "wobble_flux_v2.h"
#include "wobble_focus.h"
#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <string.h>
#include <stdio.h>

enum { N = 12288, PARAMS = 32 };
static float input[2][N], expected[2][N], output[2][N], first_pass[2][N];
static const float values[PARAMS] = {.5f,.5f,.2f,.294f,0,.65f,0,0,1,0,2,.7f,.5f,1,.6f,1,0,1,1,1,2,.5f,.5f,.5f,0,0,0,1,.03125f,0,200,5000};
static void CLAP_ABI request(const clap_host_t *h) { (void)h; }
static const void *CLAP_ABI extension(const clap_host_t *h, const char *id) { (void)h; (void)id; return NULL; }
static const clap_host_t host = {.clap_version=CLAP_VERSION_INIT,.name="Native batch host",.vendor="Local",.url="",.version="1",
    .get_extension=extension,.request_restart=request,.request_process=request,.request_callback=request};
typedef struct { clap_event_param_value_t events[PARAMS]; uint32_t count; } event_list;
static uint32_t CLAP_ABI event_count(const clap_input_events_t *e) { return ((event_list *)e->ctx)->count; }
static const clap_event_header_t *CLAP_ABI event_get(const clap_input_events_t *e, uint32_t i) {
    return i < PARAMS ? &((event_list *)e->ctx)->events[i].header : NULL;
}
static void set_values(const clap_plugin_t *p, int bypass) {
    event_list list={.count=PARAMS};
    for (unsigned i=0;i<PARAMS;++i) list.events[i]=(clap_event_param_value_t){
        .header={.size=sizeof(clap_event_param_value_t),.space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_PARAM_VALUE},
        .param_id=2000+i,.note_id=-1,.port_index=-1,.channel=-1,.key=-1,.value=i==9?bypass:values[i]};
    clap_input_events_t e={.ctx=&list,.size=event_count,.get=event_get};
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS); params->flush(p,&e,NULL);
}
typedef struct { unsigned char data[12 + PARAMS * 8]; size_t size, cursor; } saved;
static int64_t CLAP_ABI state_write(const clap_ostream_t *stream, const void *data, uint64_t size) {
    saved *s=stream->ctx; if(size>sizeof(s->data)-s->size)return -1;
    memcpy(s->data+s->size,data,(size_t)size);s->size+=(size_t)size;return (int64_t)size;
}
static int64_t CLAP_ABI state_read(const clap_istream_t *stream, void *data, uint64_t size) {
    saved *s=stream->ctx; if(size>s->size-s->cursor)size=s->size-s->cursor;
    memcpy(data,s->data+s->cursor,(size_t)size);s->cursor+=(size_t)size;return (int64_t)size;
}
static void check_state(const clap_plugin_t *p) {
    const clap_plugin_state_t *state=p->get_extension(p,CLAP_EXT_STATE);assert(state);
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);
    saved s={0};clap_ostream_t out={.ctx=&s,.write=state_write};clap_istream_t in={.ctx=&s,.read=state_read};
    set_values(p,0);assert(state->save(p,&out));assert(s.data[4]==6&&s.data[8]==32&&s.size==sizeof(s.data));
    assert(state->load(p,&in));double value;assert(params->get_value(p,2030,&value)&&value==200);
    /* Existing v5 sessions restore the original 30 controls and open Focus. */
    s.data[4]=5;s.data[8]=30;s.size=12+30*8;s.cursor=0;
    assert(state->load(p,&in));assert(params->get_value(p,2030,&value)&&value==20);
    assert(params->get_value(p,2031,&value)&&value==20000);
    s.data[4]=6;s.cursor=0;assert(!state->load(p,&in));
    assert(params->get_value(p,2031,&value)&&value==20000);
}
static void reference(float rate) {
    memset(expected,0,sizeof(expected));
    retro_wobble *core=retro_wobble_create(); assert(core);
    assert(retro_wobble_set_v2_controls(core,1) && retro_wobble_prepare(core,rate));
    rs_wobble_flux_v2 bank; assert(rs_wobble_flux_v2_reset(&bank,0));
    retro_wobble_focus focus; assert(retro_wobble_focus_prepare(&focus,rate));
    assert(retro_wobble_focus_set(&focus,200,5000)); retro_wobble_focus_reset(&focus);
    rs_wobble_flux_v2_controls controls={.magnitude=1,.flux=.6f,.amount=.7f,.balance=.5f,.warp=.5f,.morph=.5f,
        .module_enabled=1,.stereo=1,.feedback_gate=1};
    for (unsigned at=0;at+64<N;at+=64) {
        float band[2][64], remainder[2][64], gains[6];
        for (unsigned c=0;c<2;++c) memcpy(band[c],input[c]+at,sizeof(band[c]));
        assert(retro_wobble_focus_set(&focus,200,5000));
        int activity=retro_wobble_focus_process(&focus,band[0],band[1],remainder[0],remainder[1],
            rs_audio_activity64(band[0],band[1])!=0);
        assert(activity>=0 && retro_wobble_set_input_activity(core,activity));
        assert(rs_wobble_flux_v2_gains(&controls,gains) && rs_wobble_flux_v2_tick(&bank,rate,gains));
        rs_wobble_flux_v2_targets target; assert(rs_wobble_flux_v2_apply(&bank,&controls,&target));
        retro_wobble_params p={target.depth_normalized[0],target.depth_normalized[1],.2f,.294f,
            target.stereo_phase,.65f,target.lfo_noise,target.noise_scale,(float)target.dsp_enabled};
        assert(retro_wobble_set(core,&p));
        retro_wobble_wave_params wave={.shape={1,2}};
        for(unsigned c=0;c<2;++c) for(unsigned l=0;l<2;++l) {
            wave.warp[c][l]=target.warp[c]; wave.morph[c][l]=target.morph[c];
        }
        assert(retro_wobble_set_waveform(core,&wave));
        retro_wobble_process(core,band[0],band[1],expected[0]+at+64,expected[1]+at+64,64);
        for(unsigned c=0;c<2;++c) for(unsigned i=0;i<64;++i) expected[c][at+64+i]+=remainder[c][i];
    }
    retro_wobble_destroy(core);
}
static void render(const clap_plugin_t *p, unsigned partition, int inplace, int automate) {
    static const unsigned sizes[]={1,7,63,64,65,127,512,2053};
    memcpy(output,input,sizeof(output));
    for(unsigned at=0;at<N;) {
        unsigned n=partition<8?sizes[partition]:sizes[(at/7)%8]; if(n>N-at)n=N-at;
        float *in[2]={inplace?output[0]+at:input[0]+at,inplace?output[1]+at:input[1]+at};
        float *out[2]={output[0]+at,output[1]+at};
        clap_audio_buffer_t a={.data32=in,.channel_count=2},b={.data32=out,.channel_count=2};
        event_list changes={0};
        const unsigned times[]={177,3501,5000,8193,9999};
        const unsigned indices[]={30,8,8,9,9};
        const float settings[]={500,0,1,1,0};
        for(unsigned j=0;j<5;++j) if(automate&&times[j]>=at&&times[j]<at+n) {
            changes.events[changes.count++]=(clap_event_param_value_t){
                .header={.size=sizeof(clap_event_param_value_t),.time=times[j]-at,
                    .space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_PARAM_VALUE},
                .param_id=2000+indices[j],.note_id=-1,.port_index=-1,.channel=-1,.key=-1,
                .value=settings[j]};
        }
        clap_input_events_t events={.ctx=&changes,.size=event_count,.get=event_get};
        clap_process_t process={.frames_count=n,.in_events=&events,.audio_inputs=&a,.audio_outputs=&b,.audio_inputs_count=1,.audio_outputs_count=1};
        assert(p->process(p,&process)==CLAP_PROCESS_CONTINUE); at+=n;
    }
}
int main(int argc,char **argv) {
    assert(argc==2);void *handle=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(handle);
    const clap_plugin_entry_t *entry=dlsym(handle,"clap_entry");assert(entry&&entry->init(argv[1]));
    const clap_plugin_factory_t *f=entry->get_factory(CLAP_PLUGIN_FACTORY_ID);assert(f);
    const clap_plugin_t *p=f->create_plugin(f,&host,"local.retro-study.wobble-native");assert(p&&p->init(p));
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);assert(params&&params->count(p)==PARAMS);
    const clap_plugin_latency_t *latency=p->get_extension(p,CLAP_EXT_LATENCY);assert(latency&&latency->get(p)==64);
    check_state(p);
    const float rates[]={32000,44100,48000,88200,96000,176400,192000};
    for(unsigned r=0;r<sizeof(rates)/sizeof(*rates);++r) {
        for(unsigned i=0;i<N;++i) {
            input[0][i]=i>=2048&&i<10240?0:sinf((float)i*.071f)*.5f;
            input[1][i]=i>=2048&&i<10240?0:cosf((float)i*.053f)*.4f;
        }
        reference(rates[r]);set_values(p,0);
        assert(p->activate(p,rates[r],1,2053)&&p->start_processing(p));
        for(unsigned pass=0;pass<9;++pass) {
            p->reset(p);render(p,pass,pass%2,0);
            for(unsigned c=0;c<2;++c) for(unsigned i=0;i<N;++i) if(memcmp(&expected[c][i],&output[c][i],sizeof(float))) {
                fprintf(stderr,"rate %.0f pass %u channel %u sample %u expected %.9g actual %.9g\n",rates[r],pass,c,i,expected[c][i],output[c][i]);
                assert(0);
            }
            if(!pass)memcpy(first_pass,output,sizeof(output));
            else assert(memcmp(first_pass,output,sizeof(output))==0);
        }
        p->stop_processing(p);p->deactivate(p);
        /* Mid-batch cutoff, enable and bypass events quantize consistently
         * across host partitions, including in-place processing. */
        for(unsigned pass=0;pass<9;++pass) {
            set_values(p,0);assert(p->activate(p,rates[r],1,2053)&&p->start_processing(p));
            render(p,pass,pass%2,1);
            if(!pass)memcpy(first_pass,output,sizeof(output));
            else assert(memcmp(first_pass,output,sizeof(output))==0);
            p->stop_processing(p);p->deactivate(p);
        }
        set_values(p,1);assert(p->activate(p,rates[r],1,2053)&&p->start_processing(p));
        render(p,8,1,0);
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)
            assert(output[c][i]==(i<64?0:input[c][i-64]));
        p->stop_processing(p);p->deactivate(p);
    }
    p->destroy(p);entry->deinit();dlclose(handle);return 0;
}
