#define _POSIX_C_SOURCE 200809L
#include <clap/clap.h>
#include "distort_editor.h"
#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

enum { N=4096, MAX_BLOCK=1024 };
enum { AUTOMATE_WITH_TEMPO_RAMP=2, AUTOMATE_BYPASS_RAMP=3 };
static float source[2][N], output[2][N], reference[2][N], first_order[2][N];
static float defaults[PARAM_COUNT], settings[PARAM_COUNT];
static unsigned restarts, renders, noise_types, full_space_types, full_tone_types;
static unsigned callbacks, process_requests;
static int suspend_once;
static unsigned long long rendered_samples;
static unsigned errors_logged, warnings_logged;
static void CLAP_ABI log_message(const clap_host_t *h, clap_log_severity severity, const char *message) {
    (void)h;
    assert(message && *message);
    if (severity == CLAP_LOG_ERROR) ++errors_logged;
    if (severity == CLAP_LOG_WARNING) ++warnings_logged;
}
static const void *CLAP_ABI ext(const clap_host_t *h,const char *id) {
    static const clap_host_log_t log = {.log=log_message};
    (void)h;
    return strcmp(id,CLAP_EXT_LOG)==0 ? &log : NULL;
}
static void CLAP_ABI request(const clap_host_t *h) { (void)h; ++process_requests; }
static void CLAP_ABI restart(const clap_host_t *h) { (void)h;++restarts; }
static void CLAP_ABI callback(const clap_host_t *h) { (void)h;++callbacks; }
static const clap_host_t host={.clap_version=CLAP_VERSION_INIT,.name="Color Rack integration",.vendor="Local",.url="",.version="1",
    .get_extension=ext,.request_restart=restart,.request_process=request,.request_callback=callback};
typedef struct { clap_event_param_value_t e[PARAM_COUNT];unsigned count; } events;
static uint32_t CLAP_ABI size(const clap_input_events_t *e) { return ((events*)e->ctx)->count; }
static const clap_event_header_t *CLAP_ABI get(const clap_input_events_t *e,uint32_t i) {
    events *v=e->ctx;return i<v->count?&v->e[i].header:NULL;
}
static clap_event_param_value_t event(unsigned index,float value,unsigned time) {
    return (clap_event_param_value_t){.header={.size=sizeof(clap_event_param_value_t),.time=time,
        .space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_PARAM_VALUE},.param_id=7000+index,
        .note_id=-1,.port_index=-1,.channel=-1,.key=-1,.value=value};
}
static void set(const clap_plugin_t *p,const float *v) {
    events changes={.count=PARAM_COUNT};for(unsigned i=0;i<PARAM_COUNT;++i)changes.e[i]=event(i,v[i],0);
    clap_input_events_t in={.ctx=&changes,.size=size,.get=get};
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);params->flush(p,&in,NULL);
}
static void one(const clap_plugin_t *p,unsigned index,float value) {
    events changes={.count=1};changes.e[0]=event(index,value,0);
    clap_input_events_t in={.ctx=&changes,.size=size,.get=get};
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);params->flush(p,&in,NULL);
}
static void render_frames(const clap_plugin_t *p,float rate,unsigned part,int automate,int inplace,unsigned frames) {
    ++renders; rendered_samples += 2ull*frames;
    static const unsigned blocks[]={64,1,7,63,127,1024};
    memcpy(output,source,sizeof(output));
    for(unsigned at=0,block=0;at<frames;++block) {
        unsigned n=part<6?blocks[part]:blocks[block%6];if(n>frames-at)n=frames-at;
        if (suspend_once && at < 1537 && at+n > 1537) n=1537-at;
        if (suspend_once && at == 1537) {
            p->stop_processing(p);
            assert(p->start_processing(p));
            suspend_once=0;
        }
        float *in[2]={inplace?output[0]+at:source[0]+at,inplace?output[1]+at:source[1]+at};
        float *out[2]={output[0]+at,output[1]+at};
        clap_audio_buffer_t a={.data32=in,.channel_count=2},b={.data32=out,.channel_count=2};
        events changes={0};
        const unsigned times[]={177,527,901,983,1537,2053,2579,3071};
        const unsigned indices[]={RACK_ORDER,NOISE_TYPE,WOBBLE_AMOUNT,NOISE_TONE,ECHO_CLEAR,ECHO_CLEAR,NOISE_PRE_POST,RACK_ORDER};
        const float values[]={54321,32,.83f,.8f,1,0,1,31524};
        if (automate == AUTOMATE_BYPASS_RAMP) {
            const unsigned btimes[]={256,1024};
            const float bvals[]={1,0};
            for(unsigned j=0;j<2;++j)if(btimes[j]>=at&&btimes[j]<at+n)
                changes.e[changes.count++]=event(BYPASS,bvals[j],btimes[j]-at);
        } else {
            for(unsigned j=0;j<8;++j)if(automate&&times[j]>=at&&times[j]<at+n)
                changes.e[changes.count++]=event(indices[j],values[j],times[j]-at);
        }
        clap_input_events_t input_events={.ctx=&changes,.size=size,.get=get};
        double increment = automate == AUTOMATE_WITH_TEMPO_RAMP ? .003 : 0;
        double beat = at * (120 + (at - 1.0) * .5 * increment) / (60 * (double)rate);
        clap_event_transport_t t={.header={.size=sizeof(t),.space_id=CLAP_CORE_EVENT_SPACE_ID,.type=CLAP_EVENT_TRANSPORT},
            .flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_HAS_BEATS_TIMELINE|CLAP_TRANSPORT_IS_PLAYING,
            .song_pos_beats=(clap_beattime)llround(beat*CLAP_BEATTIME_FACTOR),
            .tempo=120 + at * increment,.tempo_inc=increment};
        clap_process_t process={.frames_count=n,.transport=&t,.audio_inputs=&a,.audio_outputs=&b,
            .audio_inputs_count=1,.audio_outputs_count=1,.in_events=&input_events};
        assert(p->process(p,&process)==CLAP_PROCESS_CONTINUE);at+=n;
    }
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<frames;++i)assert(isfinite(output[c][i]));
}
static void render(const clap_plugin_t *p,float rate,unsigned part,int automate,int inplace) {
    render_frames(p,rate,part,automate,inplace,N);
}
static void equal(unsigned context) {
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)if(memcmp(&reference[c][i],&output[c][i],4)) {
        fprintf(stderr,"case %u c%u sample%u reference %.9g output %.9g\n",context,c,i,reference[c][i],output[c][i]);assert(0);
    }
}
static unsigned permutation(unsigned n,unsigned digits[5]) {
    unsigned available[5]={1,2,3,4,5},remaining=5,code=0;
    const unsigned factorial[]={24,6,2,1,1};
    for(unsigned i=0;i<5;++i) {
        unsigned j=n/factorial[i];n%=factorial[i];digits[i]=available[j];code=code*10+digits[i];
        for(unsigned k=j;k+1<remaining;++k)available[k]=available[k+1];
        --remaining;
    }
    return code;
}
typedef struct { unsigned char data[12+PARAM_COUNT*8];size_t size,at; } memory;
static int64_t CLAP_ABI write_state(const clap_ostream_t *s,const void *data,uint64_t n) {
    memory*m=s->ctx;if(n>sizeof(m->data)-m->size)return -1;memcpy(m->data+m->size,data,n);m->size+=n;return (int64_t)n;
}
static int64_t CLAP_ABI read_state(const clap_istream_t *s,void *data,uint64_t n) {
    memory*m=s->ctx;if(n>m->size-m->at)n=m->size-m->at;memcpy(data,m->data+m->at,n);m->at+=n;return (int64_t)n;
}
static void states(const clap_plugin_t *p) {
    const clap_plugin_state_t *state=p->get_extension(p,CLAP_EXT_STATE);
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);double value;
    set(p,settings);one(p,RACK_ORDER,54321);
    memory m={0};clap_ostream_t out={.ctx=&m,.write=write_state};clap_istream_t in={.ctx=&m,.read=read_state};
    assert(state&&state->save(p,&out));assert(m.data[4]==20);
    set(p,defaults);assert(state->load(p,&in));assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==54321);
    one(p,ECHO_PERIOD_L,.5f);one(p,ECHO_PERIOD_R,1.5f);
    m.size=m.at=0;assert(state->save(p,&out));
    set(p,defaults);assert(state->load(p,&in));
    assert(params->get_value(p,7000+ECHO_PERIOD_L,&value)&&value==.5);
    assert(params->get_value(p,7000+ECHO_PERIOD_R,&value)&&value==1.5);
    one(p,ECHO_CLEAR,1);
    assert(params->get_value(p,7000+ECHO_CLEAR,&value)&&value==0);
    one(p,TONE_FILTER_1_IR,17);one(p,TONE_FILTER_2_IR,0);
    m.size=m.at=0;assert(state->save(p,&out));
    set(p,defaults);assert(state->load(p,&in));
    assert(params->get_value(p,7000+TONE_FILTER_1_IR,&value)&&value==17);
    assert(params->get_value(p,7000+TONE_FILTER_2_IR,&value)&&value==0);
    char order_text[64];
    assert(params->value_to_text(p,7000+RACK_ORDER,13744.2,order_text,sizeof(order_text)));
    assert(params->text_to_value(p,7000+RACK_ORDER,order_text,&value));
    one(p,RACK_ORDER,12344);assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==54321);
    assert(!params->text_to_value(p,7000+RACK_ORDER,"12344",&value));
    m.data[4]=19;m.data[8]=TONE_FILTER_1_IR-3;m.size=12+(TONE_FILTER_1_IR-3)*8;m.at=0;
    one(p,TONE_FILTER_1_IR,0);one(p,TONE_FILTER_2_IR,0);
    assert(state->load(p,&in));
    assert(params->get_value(p,7000+TONE_FILTER_1_IR,&value)&&value==16);
    assert(params->get_value(p,7000+TONE_FILTER_2_IR,&value)&&value==7);
    m.data[4]=18;m.data[8]=LOSS_MODE-3;m.size=12+(LOSS_MODE-3)*8;m.at=0;
    assert(state->load(p,&in));assert(params->get_value(p,7000+LOSS_MODE,&value)&&value==0);
    m.data[4]=17;m.data[8]=ECHO_PERIOD_L-3;m.size=12+(ECHO_PERIOD_L-3)*8;m.at=0;
    assert(state->load(p,&in));
    assert(params->get_value(p,7000+ECHO_PERIOD_L,&value)&&value==.03125);
    assert(params->get_value(p,7000+ECHO_PERIOD_R,&value)&&value==.03125);
    m.data[4]=16;m.data[8]=LOSS_SHAPE-3;m.size=12+(LOSS_SHAPE-3)*8;m.at=0;
    assert(state->load(p,&in));assert(params->get_value(p,7000+LOSS_SYNC,&value)&&value==0);
    assert(params->get_value(p,7000+LOSS_LOW,&value)&&value==20);
    m.data[4]=15;m.data[8]=NOISE_ENABLE-3;m.size=12+(NOISE_ENABLE-3)*8;m.at=0;
    assert(state->load(p,&in));assert(params->get_value(p,7000+NOISE_ENABLE,&value)&&value==0);
    assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==54321);
    m.data[4]=14;m.data[8]=RACK_ORDER-3;m.size=12+(RACK_ORDER-3)*8;m.at=0;
    assert(state->load(p,&in));assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==12345);
    assert(params->get_value(p,7000+WOBBLE_ENABLE,&value)&&value==0);
    m.data[4]=15;m.at=0;assert(!state->load(p,&in));
    assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==12345);
    m.size=m.at=0;assert(state->save(p,&out));
    --m.size;assert(!state->load(p,&in));
    assert(params->get_value(p,7000+RACK_ORDER,&value)&&value==12345);
}
static void check_unavailable_live_captures(const clap_plugin_t *p) {
    memcpy(settings,defaults,sizeof(settings));
    settings[SPACE_ENABLE]=1;
    settings[SPACE_AMOUNT]=.7f;
    settings[SPACE_TYPE]=2;
    settings[MASTER_TONE_MODE]=2;
    settings[MASTER_TONE]=.6f;
    for (unsigned i=0;i<N;++i) {
        source[0][i]=sinf((float)i*.113f)*.7f;
        source[1][i]=cosf((float)i*.071f)*.4f;
    }
    set(p,settings);
    assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    render(p,48000,0,0,0);
    memcpy(reference,output,sizeof(reference));
    unsigned prior_callbacks=callbacks;
    one(p,SPACE_TYPE,3);
    one(p,TONE_FILTER_1_IR,1);
    p->reset(p);
    render(p,48000,6,0,1);equal(2010);
    assert(callbacks==prior_callbacks+2);
    p->on_main_thread(p);
    assert(warnings_logged==2 && errors_logged==0);
    p->reset(p);
    render(p,48000,6,0,1);equal(2011);
    assert(callbacks==prior_callbacks+2 && restarts==0);
    p->stop_processing(p);
    p->deactivate(p);
}

int main(int argc,char **argv) {
    assert(argc>=2 && argc<=4);void *handle=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(handle);
    const clap_plugin_entry_t *entry=dlsym(handle,"clap_entry");assert(entry&&entry->init(argv[1]));
    const clap_plugin_factory_t *f=entry->get_factory(CLAP_PLUGIN_FACTORY_ID);assert(f);
    const clap_plugin_t *p=f->create_plugin(f,&host,"local.retro-study.color-rack-native");assert(p&&p->init(p));
    const clap_plugin_params_t *params=p->get_extension(p,CLAP_EXT_PARAMS);assert(params&&params->count(p)==PARAM_COUNT);
    for(unsigned i=0;i<PARAM_COUNT;++i){clap_param_info_t info;assert(params->get_info(p,i,&info));defaults[i]=(float)info.default_value;}
    if (argc==4) {
        assert(strcmp(argv[2],"--noise-bank-lifetime")==0);
        assert(setenv("RETRO_STUDY_NOISE_V2_DIR",argv[3],1)==0);
        const clap_plugin_t *loaded=f->create_plugin(f,&host,"local.retro-study.color-rack-native");
        assert(loaded&&loaded->init(loaded));
        memcpy(settings,defaults,sizeof(settings));
        settings[NOISE_ENABLE]=1;
        settings[NOISE_AMOUNT]=1;
        set(p,settings);
        set(loaded,settings);
        assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        assert(loaded->activate(loaded,48000,1,MAX_BLOCK)&&loaded->start_processing(loaded));
        render(p,48000,0,0,0);
        memcpy(reference,output,sizeof(reference));
        render(loaded,48000,0,0,0);
        assert(memcmp(reference,output,sizeof(output))!=0);
        memcpy(reference,output,sizeof(reference));
        p->stop_processing(p);p->deactivate(p);p->destroy(p);
        loaded->reset(loaded);render(loaded,48000,0,0,0);equal(2012);
        loaded->stop_processing(loaded);loaded->deactivate(loaded);loaded->destroy(loaded);
        entry->deinit();dlclose(handle);
        return 0;
    }
    if (argc==3) {
        if (strcmp(argv[2],"--invalid-capture-bank")==0) {
            assert(!p->activate(p,48000,1,MAX_BLOCK));
            assert(errors_logged==1);
        } else {
            assert(strcmp(argv[2],"--unavailable-live-captures")==0);
            check_unavailable_live_captures(p);
        }
        p->destroy(p);entry->deinit();dlclose(handle);
        return 0;
    }
    memcpy(settings,defaults,sizeof(settings));
    settings[ENABLE]=1;settings[AMOUNT]=.6f;settings[OVERSAMPLING]=1;settings[MASTER_CLIP]=0;
    settings[VARISPEED_RATE]=2;settings[VARISPEED_RESYNC]=0;settings[VARISPEED_MIX]=.65f;
    settings[DIGITAL_ENABLE]=1;settings[DIGITAL_AMOUNT]=.4f;settings[DIGITAL_BALANCE]=.7f;
    settings[SPACE_ENABLE]=1;settings[SPACE_AMOUNT]=.2f;settings[SPACE_DECAY]=.4f;
    settings[WOBBLE_ENABLE]=1;settings[WOBBLE_AMOUNT]=.7f;settings[WOBBLE_FLUX]=.6f;
    settings[WOBBLE_WOW_SYNC]=settings[WOBBLE_FLUTTER_SYNC]=1;
    settings[WOBBLE_LOW]=80;settings[WOBBLE_HIGH]=9000;
    settings[LOSS_MODE]=settings[ECHO_LOSS_MODE]=0;settings[LOSS_ENABLE]=1;settings[LOSS_AMOUNT]=.3f;settings[LOSS_FLUX]=.4f;
    settings[LOSS_SYNC]=1;settings[LOSS_MORPH]=.2f;settings[LOSS_WARP]=.6f;
    settings[LOSS_FILTER]=.5f;settings[LOSS_LOW]=100;settings[LOSS_HIGH]=9000;
    settings[ECHO_ENABLE]=1;settings[ECHO_AMOUNT]=.25f;settings[ECHO_FEEDBACK]=.45f;
    settings[ECHO_SYNC]=0;settings[ECHO_TIME_L]=settings[ECHO_TIME_R]=.004f;
    settings[ECHO_GRAINS]=.6f;settings[ECHO_PITCH]=.35f;
    settings[ECHO_REVERSE]=1;settings[ECHO_INVERT]=1;
    settings[ECHO_WOBBLE]=.6f;settings[ECHO_DISTORT]=.5f;settings[ECHO_DIGITAL]=.3f;settings[ECHO_SPACE]=.1f;settings[ECHO_LOSS]=.2f;
    for(unsigned i=0;i<N;++i){source[0][i]=sinf((float)i*.113f)*.7f;source[1][i]=cosf((float)i*.071f)*.4f;}
    states(p);
    const float rates[]={32000,44100,48000,88200,96000,176400,192000};
    const clap_plugin_latency_t *latency=p->get_extension(p,CLAP_EXT_LATENCY);assert(latency);
    for(unsigned r=0;r<7;++r) {
        set(p,settings);assert(p->activate(p,rates[r],1,MAX_BLOCK)&&p->start_processing(p));
        unsigned delay=latency->get(p);assert(delay>=64);
        for(unsigned pass=0;pass<7;++pass) {
            set(p,settings);p->reset(p);render(p,rates[r],pass,AUTOMATE_WITH_TEMPO_RAMP,pass%2);
            if(!pass)memcpy(reference,output,sizeof(reference));else equal(r*10+pass);
            assert(latency->get(p)==delay);
        }
        p->stop_processing(p);p->deactivate(p);
    }
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    for(unsigned n=0;n<120;++n) {
        unsigned digits[5],code=permutation(n,digits);one(p,RACK_ORDER,(float)code);p->reset(p);
        render(p,48000,0,0,0);memcpy(reference,output,sizeof(reference));
        if(!n)memcpy(first_order,output,sizeof(first_order));
        if(n==119)assert(memcmp(first_order,output,sizeof(output))!=0);
        p->reset(p);render(p,48000,6,0,1);equal(1000+n);
    }
    p->stop_processing(p);p->deactivate(p);
    /* Stop/start without deactivation must preserve a partially filled batch
     * and all histories. Normal activation still performs full preparation. */
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    p->reset(p);render(p,48000,6,0,0);memcpy(reference,output,sizeof(reference));
    p->reset(p);suspend_once=1;render(p,48000,6,0,1);equal(3000);
    p->stop_processing(p);p->deactivate(p);
    /* Default FreeRunningMode is off: an unchanged normal activation must
     * perform full preparation, rather than resume the previous stream. */
    assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    render(p,48000,6,0,0);equal(3002);
    p->stop_processing(p);p->deactivate(p);
    const clap_plugin_render_t *render_mode=p->get_extension(p,CLAP_EXT_RENDER);
    assert(render_mode && !render_mode->has_hard_realtime_requirement(p));
    assert(!render_mode->set(p,99) && render_mode->set(p,CLAP_RENDER_OFFLINE));
    assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    render(p,48000,6,0,0);memcpy(reference,output,sizeof(reference));
    p->stop_processing(p);p->deactivate(p);
    assert(render_mode->set(p,CLAP_RENDER_REALTIME));
    assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    render(p,48000,6,0,0);equal(3001);
    p->stop_processing(p);p->deactivate(p);
    /* Synced values are independent of stored free-time seconds. */
    memcpy(settings,defaults,sizeof(settings));
    settings[ECHO_ENABLE]=1;settings[ECHO_AMOUNT]=1;settings[ECHO_FEEDBACK]=.4f;
    settings[ECHO_LINK]=0;settings[ECHO_SYNC]=settings[ECHO_SYNC_R]=1;
    settings[ECHO_PERIOD_L]=settings[ECHO_PERIOD_R]=.03125f;
    settings[ECHO_TIME_L]=settings[ECHO_TIME_R]=.004f;
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    p->reset(p);render(p,48000,0,0,0);memcpy(reference,output,sizeof(reference));
    one(p,ECHO_TIME_L,.5f);one(p,ECHO_TIME_R,.75f);
    p->reset(p);render(p,48000,6,0,1);equal(3003);
    one(p,ECHO_PERIOD_R,.0625f);p->reset(p);render(p,48000,0,0,0);
    assert(memcmp(reference[1],output[1],sizeof(output[1]))!=0);
    p->stop_processing(p);p->deactivate(p);
    /* The feedback copy follows order even when main effects are off;
     * Space stays on the post-delay return, outside every feedback permutation. */
    memcpy(settings,defaults,sizeof(settings));
    settings[ECHO_ENABLE]=1;settings[ECHO_AMOUNT]=1;settings[ECHO_FEEDBACK]=.6f;
    settings[ECHO_SYNC]=0;settings[ECHO_TIME_L]=settings[ECHO_TIME_R]=.004f;
    settings[LOSS_MODE]=settings[ECHO_LOSS_MODE]=0;
    settings[ECHO_DISTORT]=.8f;settings[ECHO_DIGITAL]=.7f;settings[ECHO_WOBBLE]=.6f;settings[ECHO_LOSS]=.4f;
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    p->reset(p);render(p,48000,0,0,0);memcpy(first_order,output,sizeof(first_order));
    one(p,RACK_ORDER,54321);p->reset(p);render(p,48000,6,0,1);
    assert(memcmp(first_order,output,sizeof(output))!=0);
    p->stop_processing(p);p->deactivate(p);
    /* Exercise compiled convolution payloads in the assembled main/return path. */
    memcpy(settings,defaults,sizeof(settings));
    settings[SPACE_ENABLE]=1;settings[SPACE_AMOUNT]=.4f;settings[SPACE_TYPE]=2;
    settings[ECHO_ENABLE]=1;settings[ECHO_AMOUNT]=.3f;settings[ECHO_SPACE]=.3f;
    settings[ECHO_SYNC]=0;settings[ECHO_TIME_L]=settings[ECHO_TIME_R]=.004f;
    settings[MASTER_TONE_MODE]=2;settings[MASTER_TONE]=.3f;
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    p->reset(p);render(p,48000,0,0,0);memcpy(reference,output,sizeof(reference));
    p->reset(p);render(p,48000,6,0,1);equal(2000);
    if(getenv("RETRO_STUDY_SPACE_V2_DIR")){
        unsigned prior_restarts=restarts;
        unsigned prior_callbacks=callbacks;
        p->stop_processing(p);
        const clap_plugin_state_t *state=p->get_extension(p,CLAP_EXT_STATE);
        memory preset={0};
        clap_ostream_t saved={.ctx=&preset,.write=write_state};
        clap_istream_t restored={.ctx=&preset,.read=read_state};
        one(p,SPACE_STRETCH,1.5f);
        assert(state->save(p,&saved));
        one(p,SPACE_STRETCH,settings[SPACE_STRETCH]);
        unsigned prior_requests=process_requests;
        size_t preset_size=preset.size;
        --preset.size;
        assert(!state->load(p,&restored));
        assert(process_requests==prior_requests && callbacks==prior_callbacks);
        double stretch;
        assert(params->get_value(p,7000+SPACE_STRETCH,&stretch) && stretch==settings[SPACE_STRETCH]);
        preset.size=preset_size;
        preset.at=0;
        assert(state->load(p,&restored));
        assert(process_requests==prior_requests+1);
        assert(p->start_processing(p));
        p->reset(p);render(p,48000,6,0,1);equal(2001);
        assert(restarts==prior_restarts && callbacks==prior_callbacks+1);
        p->on_main_thread(p);
        render(p,48000,6,0,1);
        assert(callbacks==prior_callbacks+2);
        p->on_main_thread(p);
        render(p,48000,6,0,1);
        p->reset(p);render(p,48000,6,0,1);
        assert(memcmp(reference,output,sizeof(output))!=0);
        memcpy(reference,output,sizeof(reference));
        p->stop_processing(p);p->deactivate(p);
        assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,48000,0,0,0);equal(2002);

        /* Cancel a staged replacement after its fade has started. */
        prior_callbacks = callbacks;
        one(p,SPACE_STRETCH,1);
        render_frames(p,48000,0,0,0,128);
        p->on_main_thread(p);
        render_frames(p,48000,0,0,0,128);
        one(p,SPACE_STRETCH,1.5f);
        render(p,48000,0,0,0);
        p->on_main_thread(p);
        p->reset(p);render(p,48000,0,0,0);equal(2005);
        assert(callbacks == prior_callbacks + 2 && restarts == prior_restarts);

        prior_callbacks = callbacks;
        one(p,SPACE_STRETCH,1);
        render_frames(p,48000,0,0,0,128);
        p->on_main_thread(p);
        render_frames(p,48000,0,0,0,128);
        one(p,SPACE_STRETCH,1.5f);
        p->reset(p);render(p,48000,0,0,0);equal(2007);
        p->on_main_thread(p);
        assert(callbacks == prior_callbacks + 2 && restarts == prior_restarts);

        /* Leave a prepared Space swap and an unserved Tone request at shutdown. */
        prior_callbacks = callbacks;
        one(p,SPACE_STRETCH,1);
        render_frames(p,48000,0,0,0,128);
        p->on_main_thread(p);
        one(p,TONE_FILTER_1_IR,0);
        render_frames(p,48000,0,0,0,128);
        assert(callbacks == prior_callbacks + 2);
        p->stop_processing(p);p->deactivate(p);
        p->on_main_thread(p);
        one(p,SPACE_STRETCH,1.5f);
        one(p,TONE_FILTER_1_IR,defaults[TONE_FILTER_1_IR]);
        assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,48000,0,0,0);equal(2009);
        assert(callbacks == prior_callbacks + 2 && restarts == prior_restarts);
    }
    p->stop_processing(p);p->deactivate(p);
    if(getenv("RETRO_STUDY_SPACE_V2_DIR")){
        clap_param_info_t info;assert(params->get_info(p,SPACE_TYPE,&info));
        for(unsigned type=1;type<=(unsigned)info.max_value;++type){
            settings[SPACE_TYPE]=(float)type;
            settings[SPACE_STRETCH]=(type%2)? .5f : 2.f;
            settings[SPACE_DECAY]=(type%2)? .3f : 1.f;
            set(p,settings);
            assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
            render(p,48000,6,0,1);++full_space_types;
            p->stop_processing(p);p->deactivate(p);
        }
        assert(full_space_types==32);
        memcpy(settings,defaults,sizeof(settings));
        settings[MASTER_TONE]=.6f;
        settings[MASTER_TONE_MODE]=2;
        set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,48000,0,0,0);memcpy(reference,output,sizeof(reference));
        one(p,MASTER_TONE_MODE,3);p->reset(p);render(p,48000,6,0,1);
        assert(memcmp(reference,output,sizeof(output))!=0);
        unsigned prior_restarts = restarts;
        unsigned prior_callbacks = callbacks;
        one(p,MASTER_TONE_MODE,2);
        p->reset(p);render(p,48000,6,0,1);render(p,48000,6,0,1);
        memcpy(reference,output,sizeof(reference));
        one(p,TONE_FILTER_2_IR,0);
        p->reset(p);render(p,48000,6,0,1);
        assert(restarts == prior_restarts && callbacks == prior_callbacks + 1);
        p->on_main_thread(p);
        render(p,48000,6,0,1);equal(2003);
        assert(callbacks == prior_callbacks + 2);
        p->on_main_thread(p);
        render(p,48000,6,0,1);
        one(p,MASTER_TONE_MODE,3);
        p->reset(p);render(p,48000,6,0,1);
        memcpy(reference,output,sizeof(reference));
        p->stop_processing(p);p->deactivate(p);
        assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,48000,0,0,0);equal(2004);

        prior_callbacks = callbacks;
        one(p,TONE_FILTER_2_IR,defaults[TONE_FILTER_2_IR]);
        render_frames(p,48000,0,0,0,128);
        p->on_main_thread(p);
        render_frames(p,48000,0,0,0,128);
        one(p,TONE_FILTER_2_IR,0);
        render(p,48000,0,0,0);
        p->on_main_thread(p);
        p->reset(p);render(p,48000,0,0,0);equal(2006);
        assert(callbacks == prior_callbacks + 2 && restarts == prior_restarts);

        prior_callbacks = callbacks;
        one(p,TONE_FILTER_2_IR,defaults[TONE_FILTER_2_IR]);
        render_frames(p,48000,0,0,0,128);
        p->on_main_thread(p);
        render_frames(p,48000,0,0,0,128);
        one(p,TONE_FILTER_2_IR,0);
        p->reset(p);render(p,48000,0,0,0);equal(2008);
        p->on_main_thread(p);
        assert(callbacks == prior_callbacks + 2 && restarts == prior_restarts);

        prior_callbacks = callbacks;
        one(p,TONE_FILTER_2_IR,defaults[TONE_FILTER_2_IR]);
        render_frames(p,48000,0,0,0,128);
        assert(callbacks == prior_callbacks + 1);
        p->stop_processing(p);p->deactivate(p);
        p->on_main_thread(p);
        char path[4096];
        int length = snprintf(path, sizeof(path), "%s/tone-ir-01.rsir", getenv("RETRO_STUDY_SPACE_V2_DIR"));
        assert(length >= 0 && (size_t)length < sizeof(path));
        FILE *full_tone_bank = fopen(path, "rb");
        if (full_tone_bank) {
            fclose(full_tone_bank);
            assert(params->get_info(p, TONE_FILTER_1_IR, &info));
            for (unsigned type = 0; type <= (unsigned)info.max_value; ++type) {
                unsigned slot = type % 2;
                unsigned parameter = slot ? TONE_FILTER_2_IR : TONE_FILTER_1_IR;
                settings[MASTER_TONE_MODE] = 2 + slot;
                settings[TONE_FILTER_1_IR] = defaults[TONE_FILTER_1_IR];
                settings[TONE_FILTER_2_IR] = defaults[TONE_FILTER_2_IR];
                settings[parameter] = (float)type;
                char label[128]; double parsed;
                assert(params->value_to_text(p, 7000 + parameter, type, label, sizeof(label)));
                assert(params->text_to_value(p, 7000 + parameter, label, &parsed) && parsed == type);
                set(p, settings);
                assert(p->activate(p, 48000, 1, MAX_BLOCK) && p->start_processing(p));
                render(p, 48000, 6, 0, 1);
                if (!type) memcpy(reference, output, sizeof(reference));
                else assert(memcmp(reference, output, sizeof(output)) != 0);
                ++full_tone_types;
                p->stop_processing(p);p->deactivate(p);
            }
            assert(full_tone_types == 18);
        }
    }
    /* Fixed pre/post Noise copies: actual local v2 assets are optional in
     * the portable test and required when the explicit directory is supplied. */
    memcpy(settings,defaults,sizeof(settings));
    settings[NOISE_ENABLE]=1;settings[NOISE_AMOUNT]=.7f;settings[NOISE_FLUX]=.6f;
    settings[NOISE_TONE]=.3f;settings[NOISE_FOLLOW]=.15f;settings[NOISE_DUCK]=.4f;
    settings[NOISE_LOW]=100;settings[NOISE_HIGH]=7500;settings[MASTER_CLIP]=0;
    set(p,settings);assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    float asset_difference=0;
    for (unsigned type=0;type<33;++type) {
        char label[128];double parsed;
        assert(params->value_to_text(p,7000+NOISE_TYPE,type,label,sizeof(label)));
        assert(params->text_to_value(p,7000+NOISE_TYPE,label,&parsed)&&parsed==type);
        one(p,NOISE_TYPE,(float)type);p->reset(p);render(p,48000,0,0,0);
        memcpy(reference,output,sizeof(reference));
        p->reset(p);render(p,48000,6,0,1);equal(4000+type);++noise_types;
        one(p,NOISE_ENABLE,0);p->reset(p);render(p,48000,0,0,0);
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)asset_difference+=fabsf(output[c][i]-reference[c][i]);
        one(p,NOISE_ENABLE,1);
    }
    if(getenv("RETRO_STUDY_NOISE_V2_DIR") || getenv("RETRO_TEST_EXPECT_NOISE_BANK"))assert(asset_difference>0);
    for(unsigned mix=0;mix<3;++mix) {
        settings[NOISE_PRE_POST]=(float)mix*.5f;settings[NOISE_TYPE]=0;
        set(p,settings);p->reset(p);render(p,48000,0,mix==1,0);
        memcpy(reference,output,sizeof(reference));
        set(p,settings);p->reset(p);render(p,48000,6,mix==1,1);equal(4100+mix);
    }
    if (getenv("RETRO_STUDY_NOISE_V2_DIR")) {
        float saved_source[2][N];
        memcpy(saved_source, source, sizeof(source));
        memset(source, 0, sizeof(source));
        memcpy(settings, defaults, sizeof(settings));
        settings[NOISE_AMOUNT] = .7f;
        settings[NOISE_FLUX] = 0;
        settings[NOISE_PRE_POST] = 0;
        settings[MASTER_CLIP] = 0;
        set(p, settings);
        p->reset(p);
        render(p, 48000, 0, 0, 0);
        one(p, NOISE_ENABLE, 1);
        render(p, 48000, 0, 0, 0);
        memcpy(reference, output, sizeof(reference));
        one(p, NOISE_ENABLE, 0);
        p->reset(p);
        render(p, 48000, 6, 0, 1);
        render(p, 48000, 6, 0, 1);
        one(p, NOISE_ENABLE, 1);
        render(p, 48000, 6, 0, 1);
        equal(4200);
        memcpy(source, saved_source, sizeof(source));
    }
    p->stop_processing(p);p->deactivate(p);
    /* Codec in both Loss positions with different partition sizes. Mode
     * changes take effect after reactivation, when the host can update PDC. */
    for(unsigned mode=0;mode<2;++mode){
        memcpy(settings,defaults,sizeof(settings));
        settings[LOSS_ENABLE]=1;settings[LOSS_MODE]=1;settings[LOSS_AMOUNT]=.62f;
        settings[LOSS_DROPOUTS]=.7f;settings[CODEC_DROPOUT_MODE]=(float)mode;
        settings[CODEC_BLUR]=.46f;settings[CODEC_STRETCH]=.7f;settings[CODEC_MIX]=.65f;
        settings[ECHO_ENABLE]=1;settings[ECHO_AMOUNT]=.5f;settings[ECHO_LOSS]=.35f;
        settings[ECHO_SYNC]=0;settings[ECHO_TIME_L]=settings[ECHO_TIME_R]=.04f;
        set(p,settings);assert(p->activate(p,96000,1,MAX_BLOCK)&&p->start_processing(p));
        unsigned delay=latency->get(p);assert(delay==64+2048);
        render(p,96000,0,0,0);memcpy(reference,output,sizeof(reference));
        p->stop_processing(p);p->deactivate(p);
        assert(p->activate(p,96000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,96000,6,0,1);equal(5000+mode);
        /* Disabling via bypass retains the exact same host delay. */
        one(p,BYPASS,1);p->reset(p);render(p,96000,6,0,1);
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)
            assert(output[c][i]==(i<delay?0:source[c][i-delay]));
        assert(memcmp(reference,output,sizeof(output))!=0);
        unsigned prior_restarts=restarts;one(p,LOSS_MODE,0);
        assert(restarts==prior_restarts+1&&latency->get(p)==delay);
        p->stop_processing(p);p->deactivate(p);
        assert(p->activate(p,96000,1,MAX_BLOCK)&&latency->get(p)==64);
        prior_restarts=restarts;one(p,ECHO_LOSS_MODE,0);
        assert(restarts==prior_restarts+1&&latency->get(p)==64);
        p->deactivate(p);
    }
    /* Global bypass remains latency-matched at every partition. */
    set(p,defaults);one(p,BYPASS,1);one(p,OVERSAMPLING,1);
    assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
    unsigned delay=latency->get(p);render(p,48000,6,0,1);
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)assert(output[c][i]==(i<delay?0:source[c][i-delay]));
    unsigned before=restarts;one(p,OVERSAMPLING,0);assert(restarts==before+1&&latency->get(p)==delay);
    p->stop_processing(p);p->deactivate(p);assert(p->activate(p,48000,1,MAX_BLOCK));assert(latency->get(p)==64);
    p->deactivate(p);

    /* Integrated v2 master dynamics (in/loop/out), EQ modes, SoftClip,
     * Wobble Focus/activity, Magnetic Focus/Flux, Space Classic + Echo return,
     * and mid-stream global bypass ramp across irregular host partitions. */
    {
        float full[PARAM_COUNT]; memcpy(full,defaults,sizeof(full));
        full[MASTER_COMPRESS]=.75f; full[MASTER_EQ]=1;
        full[MASTER_LOW]=120; full[MASTER_HIGH]=9000;
        full[MASTER_LOW_HARD]=1; full[MASTER_HIGH_HARD]=1;
        full[MASTER_TONE_MODE]=1; full[MASTER_TONE]=.55f;
        full[MASTER_CLIP]=1; full[OVERSAMPLING]=1;
        full[WOBBLE_ENABLE]=1; full[WOBBLE_AMOUNT]=.6f; full[WOBBLE_LOW]=250; full[WOBBLE_HIGH]=6000;
        full[LOSS_ENABLE]=1; full[LOSS_MODE]=0; full[LOSS_AMOUNT]=.5f; full[LOSS_FLUX]=.8f;
        full[SPACE_ENABLE]=1; full[SPACE_AMOUNT]=.45f; full[SPACE_TYPE]=0;
        full[SPACE_PREDELAY]=15; full[SPACE_DUCK]=.4f; full[SPACE_FLUX]=.5f;
        full[ECHO_ENABLE]=1; full[ECHO_AMOUNT]=.4f; full[ECHO_FEEDBACK]=.5f;
        full[ECHO_SPACE]=.35f; full[ECHO_SYNC]=0; full[ECHO_TIME_L]=full[ECHO_TIME_R]=.03f;
        set(p,full);
        assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
        render(p,48000,0,0,0); memcpy(reference,output,sizeof(reference));
        p->reset(p); render(p,48000,6,0,1); equal(6001);
        /* Mid-stream bypass toggle produces finite, partition-independent ramp. */
        p->reset(p);
        render(p,48000,0,AUTOMATE_BYPASS_RAMP,0); memcpy(reference,output,sizeof(reference));
        p->reset(p);
        render(p,48000,6,AUTOMATE_BYPASS_RAMP,1); equal(6002);
        p->stop_processing(p); p->deactivate(p);

        /* H03/H04: All 9 Distort characters + Digital v2 full controls in rack. */
        for (unsigned ch = 0; ch < 9; ++ch) {
            float dh[PARAM_COUNT]; memcpy(dh, defaults, sizeof(dh));
            dh[ENABLE]=1; dh[AMOUNT]=.65f; dh[CHARACTER]=(float)ch;
            dh[FLUX]=.4f; dh[LOW_HZ]=150; dh[HIGH_HZ]=12000; dh[CUT]=(float)(ch&1);
            dh[DIGITAL_ENABLE]=1; dh[DIGITAL_AMOUNT]=.55f; dh[DIGITAL_BALANCE]=.4f;
            dh[DIGITAL_DRIVE]=.5f; dh[DIGITAL_SMOOTH]=.3f; dh[DIGITAL_SPUTTER]=.25f;
            dh[DIGITAL_FLUX]=.6f; dh[DIGITAL_LOW]=200; dh[DIGITAL_HIGH]=10000;
            dh[DIGITAL_CUT]=(float)((ch+1)&1); dh[DIGITAL_MIX]=.8f;
            dh[ECHO_ENABLE]=1; dh[ECHO_AMOUNT]=.35f; dh[ECHO_DISTORT]=.4f; dh[ECHO_DIGITAL]=.35f;
            dh[ECHO_SYNC]=0; dh[ECHO_TIME_L]=dh[ECHO_TIME_R]=.025f;
            set(p, dh);
            assert(p->activate(p,48000,1,MAX_BLOCK)&&p->start_processing(p));
            render(p,48000,0,0,0); memcpy(reference,output,sizeof(reference));
            p->reset(p); render(p,48000,6,0,1); equal(6100+ch);
            p->stop_processing(p); p->deactivate(p);
        }
    }
    p->destroy(p);entry->deinit();dlclose(handle);
    assert(noise_types==33);
    printf("{\n  \"sample_rates\": 7,\n  \"permutations\": 120,\n  \"partition_schedules\": 7,\n  \"renders\": %u,\n  \"rendered_stereo_channel_samples\": %llu,\n  \"full_space_types\": %u,\n  \"full_tone_types\": %u,\n  \"passed\": true,\n  \"original_plugin_host_executed\": false\n}\n", renders, rendered_samples, full_space_types, full_tone_types);
    return 0;
}
