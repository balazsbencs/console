#include "magnetic_v2.h"
#include "wobble_wave.h"
#include "wobble_smooth.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct rs_magnetic_v2 {
    rs_magnetic_v2_params p;
    rs_magnetic_v2_transport transport;
    float rate, inverse_rate, phase[2], increment, max_log_hz;
    retro_wobble_smooth smoother[7];
    float old[8], target[8], delta[8], history[2][2];
    float morph, warp, depth_gate, makeup, prior_xfade, xfade, cutoff_span, inverse_q;
    float cutoff_weight[2], volume_weight[2];
    unsigned remaining;
    int started, skip, filter_active;
};
enum { DEPTH, DROP_MIN, DROP_MAX, MORPH, FILTER_XFADE, LOG_MIN_HZ, INVERSE_Q };
static float clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static int unit(float x) { return isfinite(x) && x >= 0 && x <= 1; }
static float shape_steer(float value) {
    float x = fabsf(value);
    if (x > 1.1f) return 1;
    x = (x + .1f) / 1.2f;
    return ((3 - (x + x)) * x) * x;
}
rs_magnetic_v2_params rs_magnetic_v2_defaults(void) {
    return (rs_magnetic_v2_params){.depth=1,.depth_steer=.5f,.rate_hz=20,.wear_depth=1,
        .dropout_min=.1f,.dropout_max=.25f,.enabled=1,.shape=1,.warp=.5f,.min_hz=300,.q=.707f};
}
rs_magnetic_v2 *rs_magnetic_v2_create(void) {
    rs_magnetic_v2 *s=calloc(1,sizeof(*s)); if (s) s->p=rs_magnetic_v2_defaults(); return s;
}
void rs_magnetic_v2_destroy(rs_magnetic_v2 *s) { free(s); }
int rs_magnetic_v2_set(rs_magnetic_v2 *s,const rs_magnetic_v2_params *p) {
    if (!s || !p) return 0;
    const float units[]={p->depth,p->stereo_phase,p->wear_depth,p->dropout_steer,p->dropout_amount,
        p->dropout_min,p->dropout_max,p->morph,p->filter_xfade};
    for (unsigned i=0;i<sizeof(units)/sizeof(*units);++i) if (!unit(units[i])) return 0;
    const float bipolar[]={p->depth_steer,p->wear_gain,p->wear_pan};
    for (unsigned i=0;i<3;++i) if (!isfinite(bipolar[i]) || fabsf(bipolar[i])>1) return 0;
    if (!isfinite(p->rate_hz) || p->rate_hz<.1f || p->rate_hz>1000 ||
        !isfinite(p->warp) || p->warp<.01f || p->warp>.99f || p->shape>11 ||
        !isfinite(p->min_hz) || p->min_hz<20 || p->min_hz>20000 ||
        !isfinite(p->q) || p->q<.1f || p->q>100 ||
        (p->enabled!=0 && p->enabled!=1) || (p->wear_stereo!=0 && p->wear_stereo!=1) ||
        p->dropout_max - p->dropout_min < 1e-6f) return 0;
    s->p=*p; return 1;
}
int rs_magnetic_v2_set_transport(rs_magnetic_v2 *s,const rs_magnetic_v2_transport *t) {
    if (!s || !t || (t->sync!=0 && t->sync!=1) || !isfinite(t->note_period) || t->note_period<=0 ||
        !isfinite(t->latency_samples) || t->latency_samples<0 || t->latency_samples>1e7f ||
        !isfinite(t->position) || !isfinite(t->rate_numerator) || t->rate_numerator<=0 || t->rate_numerator>100)
        return 0;
    s->transport=*t; return 1;
}
void rs_magnetic_v2_reset_smoothing(rs_magnetic_v2 *s) {
    if (s && s->started) for (unsigned i=0;i<7;++i) retro_wobble_smooth_reset(&s->smoother[i]);
}
void rs_magnetic_v2_reset(rs_magnetic_v2 *s) {
    if (!s) return;
    for (unsigned i=0;i<7;++i) retro_wobble_smooth_reset(&s->smoother[i]);
    memset(s->old,0,sizeof(s->old)); memset(s->target,0,sizeof(s->target));
    memset(s->delta,0,sizeof(s->delta)); memset(s->history,0,sizeof(s->history));
    s->old[4]=.25f; s->old[5]=.1f; s->old[6]=1/(.25f-.1f);
    s->phase[0]=s->phase[1]=.25f;
    s->remaining=0; s->started=0; s->filter_active=0; s->prior_xfade=s->p.filter_xfade;
}
int rs_magnetic_v2_prepare(rs_magnetic_v2 *s,float rate) {
    static const float speed[7]={4.999999873689376e-05f,4.999999873689376e-05f,
        4.999999873689376e-05f,4.999999873689376e-06f,.00019999999494757503f,.001f,.00019999999494757503f};
    if (!s || !isfinite(rate) || rate<1000 || rate>1536000) return 0;
    s->rate=rate; s->inverse_rate=1/rate;
    for (unsigned i=0;i<7;++i) {
        retro_wobble_smooth *p=&s->smoother[i];
        p->max_step=((speed[i]*rate)*.015625f)*16384;
        p->feed=1-expf((p->max_step*-3.1415927410125732f)/.001f);
        p->threshold=.016383999958634377f;
    }
    s->max_log_hz=log2f(fminf(rate*.44999998807907104f,20000));
    rs_magnetic_v2_reset(s); return 1;
}
static float sync_offset(unsigned shape,float warp,float morph) {
    float phase;
    switch (shape) {
    case 1: phase=(1-clamp(morph,0,1))*.25f; break;
    case 4: case 5: return 0;
    case 6: phase=.8333333134651184f; break;
    case 7: phase=.1666666716337204f; break;
    case 8: phase=.875f; break;
    case 9: phase=.125f; break;
    case 10: phase=.9166666865348816f; break;
    case 11: phase=.0833333358168602f; break;
    default: phase=.25f; break;
    }
    /* Inverse of the phase bend: the native sync branch uses the opposite
       curvature to the sample-side phase warp. */
    if (phase==0 || phase==1 || warp==.5f) return phase;
    float k=fabsf(warp+-.5f)+.5f;
    if (phase<=warp) {
        float x=phase/warp;
        k=1-k;
        return ((x*k)/(((k+k+-1)*x+1)-k))*warp;
    }
    float width=1-warp, x=(phase-warp)/width;
    return ((x*k)/(((k+k+-1)*x+1)-k))*width+warp;
}
static void controls(rs_magnetic_v2 *s,int activity) {
    const rs_magnetic_v2_params *p=&s->p;
    s->remaining=64; s->skip=p->enabled<.5f || (p->depth==0 && p->wear_depth==0) || !activity;
    if (s->skip) { if (p->enabled<.5f || (p->depth==0 && p->wear_depth==0)) s->started=0;
        else s->started=1;
        s->filter_active=0; return; }
    s->started=1;
    float depth=retro_wobble_smooth_tick(&s->smoother[DEPTH],p->depth-shape_steer(p->depth_steer)*p->depth);
    float wear=p->wear_depth*shape_steer(p->wear_gain);
    float gl=clamp(1-wear,.031f,1), gr=s->target[2];
    if (p->wear_stereo==1) {
        gl=clamp(1-(1-clamp(p->wear_pan,0,1))*wear,.031f,1);
        gr=clamp(1-(clamp(p->wear_pan,-1,0)+1)*wear,.031f,1);
    }
    s->morph=retro_wobble_smooth_tick(&s->smoother[MORPH],p->morph);
    s->warp=1-p->warp;
    s->increment=s->inverse_rate*p->rate_hz;
    if (s->transport.sync) {
        float period=clamp(s->transport.note_period,.0078125f,.125f);
        double position=(s->transport.position-(double)s->inverse_rate*(double)s->transport.latency_samples*
            s->transport.rate_numerator)/(double)period;
        if (isfinite(position)) {
            float phase=sync_offset(p->shape,s->warp,s->morph)+(float)(position-floor(position));
            while (phase>=1) phase-=1;
            while (phase<0) phase+=1;
            s->phase[0]=s->phase[1]=phase;
        }
        s->increment=(float)(s->transport.rate_numerator/(double)period)*s->inverse_rate;
    }
    float hi=retro_wobble_smooth_tick(&s->smoother[DROP_MAX],p->dropout_max);
    float lo=retro_wobble_smooth_tick(&s->smoother[DROP_MIN],p->dropout_min);
    s->target[0]=depth; s->target[1]=clamp(gl,0,1); s->target[2]=clamp(gr,0,1);
    s->target[3]=clamp(p->dropout_steer,0,1); s->target[4]=hi; s->target[5]=lo;
    float drop_span = hi - lo;
    s->target[6] = drop_span > 1e-6f ? (1.0f / drop_span) : 0.0f;
    s->target[7]=clamp(p->wear_pan*.5f,-1,1);
    for (unsigned i=0;i<8;++i) s->delta[i]=(s->old[i]-s->target[i])*.015625f;
    s->depth_gate=depth+s->delta[0];
    s->makeup=s->depth_gate>0 ? .412537544965744f*depth+1 : 1;
    s->xfade=retro_wobble_smooth_tick(&s->smoother[FILTER_XFADE],p->filter_xfade);
    float clamped_min_hz = fminf(p->min_hz, s->rate * .44999998807907104f);
    s->cutoff_span=fmaxf(0.0f, s->max_log_hz-retro_wobble_smooth_tick(&s->smoother[LOG_MIN_HZ],log2f(clamped_min_hz)));
    s->inverse_q=retro_wobble_smooth_tick(&s->smoother[INVERSE_Q],1/p->q);
    s->filter_active=s->prior_xfade>0 || s->xfade>0;
}
int rs_magnetic_v2_process(rs_magnetic_v2 *s,float *left,float *right,size_t frames,int activity) {
    if (!s || !left || !right || !s->rate || (activity!=0 && activity!=1)) return 0;
    for (size_t i=0;i<frames;++i) {
        if (!s->remaining) {
            int prior=s->filter_active; controls(s,activity);
            if (s->filter_active && !prior) {
                s->history[0][0]=s->history[1][0]=0;
                s->history[0][1]=isfinite(left[i])?left[i]:0;
                s->history[1][1]=isfinite(right[i])?right[i]:0;
            }
        }
        unsigned n=--s->remaining;
        if (s->skip) continue;
        float v[8];
        for (unsigned k=0;k<8;++k) v[k]=(float)n*s->delta[k]+s->target[k];
        v[5]=((float)n*.015625f)*(s->old[5]-s->target[5])+s->target[5];
        v[6]=((float)n*.015625f)*(s->old[6]-s->target[6])+s->target[6];
        float dropout=(clamp(v[3],v[5],v[4])-v[5])*v[6];
        float dg[2]={clamp(1-(fminf(0,v[7])+1)*(1-dropout),0,1),
            clamp(1-(v[7]<0?1:1-fminf(1,v[7]))*(1-dropout),0,1)};
        float xfade=(float)n*(s->prior_xfade-s->xfade)*.015625f+s->xfade;
        float cutoff_weight=fminf(1,xfade+xfade),volume_weight=fminf(1,2-(xfade+xfade));
        for (unsigned c=0;c<2;++c) {
            float gain=1;
            if (s->depth_gate>0) {
                float phase=retro_wobble_wave_warp(s->phase[c],s->warp);
                phase+=c?s->p.stereo_phase*.5f:0;
                while (phase>=1) phase-=1;
                float wave=retro_wobble_wave_sample(s->p.shape,phase,s->morph);
                s->phase[c]+=s->increment; while (s->phase[c]>=1) s->phase[c]-=1;
                gain=((wave+-1)*.5f)*v[0]+1;
            }
            if (s->p.wear_depth!=0) gain*=clamp(v[s->p.wear_stereo==1?1+c:1],0,1);
            if (s->p.dropout_amount!=0) gain*=s->p.wear_stereo==1?dg[c]:dropout;
            float output_gain=s->makeup*gain;
            float raw_in = c ? right[i] : left[i];
            float input = isfinite(raw_in) ? raw_in : 0.0f;
            float output = input;
            if (s->filter_active) {
                float attenuation=clamp(1-gain,0,1);
                float hz=exp2f(s->max_log_hz-attenuation*cutoff_weight*s->cutoff_span);
                float g=tanf(hz*(s->inverse_rate*3.1415927410125732f));
                float h=1/((s->inverse_q+g)*g+1), g1=g*h;
                float a=s->history[c][0],b=s->history[c][1];
                float band=(input-b)*g1+h*a;
                output=(input-b)*(g*g1)+(g1*a+b);
                s->history[c][0]=((band+band)-a)+.0001f; s->history[c][0]+=-.0001f;
                s->history[c][1]=((output+output)-b)+.0001f; s->history[c][1]+=-.0001f;
                output_gain=(output_gain+-1)*volume_weight+1;
            }
            output*=output_gain; if (c) right[i]=output; else left[i]=output;
        }
        if (!s->remaining) { memcpy(s->old,s->target,sizeof(s->old)); s->prior_xfade=s->xfade; }
    }
    return 1;
}
