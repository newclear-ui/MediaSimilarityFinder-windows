#include "video_decoder.h"
#include "path_utils.h"
#include "proc_capture.h"
#include <fstream>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <cmath>
#include <sstream>
#include <chrono>   // E-3B: the exact-sparse-seek executor is timed per stage
#ifdef MSF_HAS_FFMPEG
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
#include <libavutil/error.h>
#include <libavutil/pixdesc.h>
}
#endif
#ifdef MSF_HAS_FFMPEG
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
#include <libavutil/error.h>
#include <libavutil/hwcontext.h>
}
#include <mutex>
#endif
namespace msf {
#ifdef MSF_HAS_FFMPEG
// 0.9.4.170 (F-2 re-review): process-wide D3D11VA device. 0.9.4.176:
// opt-in D3D12VA via MSF_VIDEO_HW=d3d12va. 0.9.4.179 (P3): opt-in NVDEC
// (MSF_VIDEO_HW=nvdec, AV_HWDEVICE_TYPE_CUDA) and Vulkan Video
// (MSF_VIDEO_HW=vulkan) alongside the unchanged D3D11VA default. Devices are
// created once on first use; later calls are free. Windows only — other
// platforms decode in software. Never throws.
enum class HwKind { D3D11VA=0, D3D12VA=1, NVDEC=2, VULKAN=3 };
static HwKind hwKindFromEnv(){
    const char* v=std::getenv("MSF_VIDEO_HW");
    if(v){
        const std::string s(v);
        if(s=="d3d12va") return HwKind::D3D12VA;
        if(s=="nvdec") return HwKind::NVDEC;
        if(s=="vulkan") return HwKind::VULKAN;
    }
    return HwKind::D3D11VA;
}
static const char* hwKindName(HwKind k){
    switch(k){
        case HwKind::D3D12VA: return "d3d12va";
        case HwKind::NVDEC: return "nvdec";
        case HwKind::VULKAN: return "vulkan";
        default: return "d3d11va";
    }
}
static bool parseHmsDuration(const char* s,double& out){
    if(!s || !*s) return false;
    int h=0,m=0; double sec=0.0;
    if(std::sscanf(s,"%d:%d:%lf",&h,&m,&sec)!=3) return false;
    if(h<0 || m<0 || m>=60 || !std::isfinite(sec) || sec<0.0) return false;
    out=h*3600.0+m*60.0+sec;
    return true;
}
// 0.9.4.196: explicit opt-in for recovering playable-but-incomplete video
// rows (truthful partial fingerprint). Default strict completeness is
// unchanged when the variable is unset or "0".
static bool forceIncompleteEnabled(){
    const char* v=std::getenv("MSF_VIDEO_FORCE_INCOMPLETE");
    return v && *v && v[0]!='0';
}
static enum AVPixelFormat hwKindPixFmt(HwKind k){
    switch(k){
        case HwKind::D3D12VA: return AV_PIX_FMT_D3D12;
        case HwKind::NVDEC: return AV_PIX_FMT_CUDA;
        case HwKind::VULKAN: return AV_PIX_FMT_VULKAN;
        default: return AV_PIX_FMT_D3D11;
    }
}
static AVBufferRef* hwDeviceCached(HwKind kind){
#ifdef _WIN32
    static AVBufferRef* dev11=nullptr; static AVBufferRef* dev12=nullptr;
    static AVBufferRef* devNv=nullptr; static AVBufferRef* devVk=nullptr;
    static bool tried11=false, tried12=false, triedNv=false, triedVk=false;
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    auto create=[&](AVBufferRef*& dev,bool& tried,AVHWDeviceType type)->AVBufferRef*{
        if(!tried){ tried=true; if(av_hwdevice_ctx_create(&dev,type,nullptr,nullptr,0)<0) dev=nullptr; }
        return dev;
    };
    switch(kind){
        case HwKind::D3D12VA: return create(dev12,tried12,AV_HWDEVICE_TYPE_D3D12VA);
        case HwKind::NVDEC: return create(devNv,triedNv,AV_HWDEVICE_TYPE_CUDA);
        case HwKind::VULKAN: return create(devVk,triedVk,AV_HWDEVICE_TYPE_VULKAN);
        default: return create(dev11,tried11,AV_HWDEVICE_TYPE_D3D11VA);
    }
#else
    (void)kind; return nullptr;
#endif
}
static enum AVPixelFormat pickHwFormat(AVCodecContext*,const enum AVPixelFormat* fmts){
    const enum AVPixelFormat want=hwKindPixFmt(hwKindFromEnv());
    for(const enum AVPixelFormat* p=fmts;*p!=(enum AVPixelFormat)-1;++p)
        if(*p==want) return *p;
    return fmts[0];
}
static bool hwDecodeWanted(){
    const char* v=std::getenv("MSF_VIDEO_HW");
    return !(v&&std::string(v)=="off");
}
// 0.9.4.180 (P2 profiling): optional decoder thread-count override for the
// worker/thread oversubscription experiment. Unset leaves FFmpeg's default
// untouched; values outside 1..64 are ignored.
static void applyThreadCountEnv(AVCodecContext* cc){
    if(!cc) return;
    const char* v=std::getenv("MSF_VIDEO_THREADS");
    if(!v || !*v) return;
    char* end=nullptr;
    const long n=std::strtol(v,&end,10);
    if(end!=v && n>=1 && n<=64) cc->thread_count=(int)n;
}
static bool isHwPixFmt(int fmt){
    return fmt==AV_PIX_FMT_D3D11 || fmt==AV_PIX_FMT_D3D12 ||
           fmt==AV_PIX_FMT_CUDA || fmt==AV_PIX_FMT_VULKAN;
}
// 0.9.4.176: reuse the sweep's sws context across emitted frames. The
// conversion parameters are constant within a sweep (source format/size may
// change on exotic streams, so the key still checks all five values). Output
// pixels are identical to constructing/freeing a context per frame.
struct SwsCache {
    SwsContext* ctx=nullptr;
    int sw=0,sh=0,dw=0,dh=0,fmt=AV_PIX_FMT_NONE;
    ~SwsCache(){ if(ctx) sws_freeContext(ctx); }
    SwsContext* get(const AVFrame* src,int w,int h){
        if(!src||src->width<=0||src->height<=0||src->format<0) return nullptr;
        if(ctx&&sw==src->width&&sh==src->height&&fmt==src->format&&dw==w&&dh==h) return ctx;
        if(ctx){ sws_freeContext(ctx); ctx=nullptr; }
        ctx=sws_getContext(src->width,src->height,(AVPixelFormat)src->format,
                           w,h,AV_PIX_FMT_GRAY8,SWS_BILINEAR,nullptr,nullptr,nullptr);
        if(ctx){ sw=src->width; sh=src->height; fmt=src->format; dw=w; dh=h; }
        return ctx;
    }
};
#endif
bool VideoDecoder::hwUsed() const { return hwUsed_; }
double VideoDecoder::sweepHwDownloadMs() const { return hwDownloadMs_; }
double VideoDecoder::sweepSwsMs() const { return swsMs_; }
double VideoDecoder::sweepDerive32Ms() const { return derive32Ms_; }
std::string VideoDecoder::hwBackend() const { return hwBackend_; }
int VideoDecoder::hwFallbacks() const { return hwFallbacks_; }
bool VideoDecoder::hwFailedPreEmit() const {
#ifdef MSF_HAS_FFMPEG
    return hwFailedPreEmit_;
#else
    return false;
#endif
}
bool VideoDecoder::hardwarePathActive() const {
#ifdef MSF_HAS_FFMPEG
    return hwActive_;
#else
    return false;
#endif
}
bool VideoDecoder::probeHwDevice() {
#ifdef MSF_HAS_FFMPEG
    return hwDeviceCached(hwKindFromEnv())!=nullptr;
#else
    return false;
#endif
}
std::string VideoDecoder::probeHwBackend() {
#ifdef MSF_HAS_FFMPEG
    const HwKind kind=hwKindFromEnv();
    return hwDeviceCached(kind) ? std::string(hwKindName(kind)) : std::string();
#else
    return std::string();
#endif
}
bool VideoDecoder::reopenSoftware(){
    const std::string p=path_;
    close();
    hwForcedOff_=true;
    return open(p);
}
bool VideoDecoder::open(const std::string&p){
#ifdef MSF_HAS_FFMPEG
    AVFormatContext* fmt=nullptr;
    if(avformat_open_input(&fmt,p.c_str(),nullptr,nullptr)<0)return false;
    if(avformat_find_stream_info(fmt,nullptr)<0){avformat_close_input(&fmt);return false;}
    int si=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0);
    if(si<0){avformat_close_input(&fmt);return false;}
    AVStream* st=fmt->streams[si];
    const AVCodec* c=avcodec_find_decoder(st->codecpar->codec_id);
    if(!c){avformat_close_input(&fmt);return false;}
    AVCodecContext* cc=avcodec_alloc_context3(c);
    if(!cc||avcodec_parameters_to_context(cc,st->codecpar)<0){if(cc)avcodec_free_context(&cc);avformat_close_input(&fmt);return false;}
    applyThreadCountEnv(cc);
    // 0.9.4.170 (F-2 re-review): try hardware first, fall back to software.
    // MSF_VIDEO_HW=off (or reopenSoftware) forces the software path.
    hwUsed_=false; hwBackend_.clear(); hwFallbacks_=0; hwFailedPreEmit_=false;
    hwActive_=false; hwDev_=nullptr;
    hwDownloadMs_=swsMs_=derive32Ms_=0;
    if(!hwForcedOff_ && hwDecodeWanted()){
        const HwKind hwKind=hwKindFromEnv();
        AVBufferRef* dev=hwDeviceCached(hwKind);
        if(dev){
            cc->hw_device_ctx=av_buffer_ref(dev);
            if(cc->hw_device_ctx){ cc->get_format=pickHwFormat; hwDev_=dev; hwActive_=true; hwBackend_=hwKindName(hwKind); }
        }
    }
    bool opened=(avcodec_open2(cc,c,nullptr)>=0);
    if(!opened && hwActive_){
        // HW open failed (e.g. driver refused this codec): rebuild the
        // context without hardware and try software before giving up.
        avcodec_free_context(&cc);
        cc=avcodec_alloc_context3(c);
        if(cc && avcodec_parameters_to_context(cc,st->codecpar)>=0){
            applyThreadCountEnv(cc);
            hwActive_=false; hwDev_=nullptr; hwBackend_.clear(); ++hwFallbacks_;
            opened=(avcodec_open2(cc,c,nullptr)>=0);
        }
    }
    if(!opened){ if(cc)avcodec_free_context(&cc); avformat_close_input(&fmt); return false; }
    fmt_=fmt;codec_=cc;stream_=si;path_=p;
    info_.width=cc->width;info_.height=cc->height;
    info_.codec=(c && c->name)?std::string(c->name):std::string();
    int depth=0;
    if(st->codecpar->format>=0){
      const AVPixFmtDescriptor* desc=av_pix_fmt_desc_get((AVPixelFormat)st->codecpar->format);
      if(desc && desc->nb_components>0) depth=desc->comp[0].depth;
    }
    if(depth<=0) depth=st->codecpar->bits_per_raw_sample>0?st->codecpar->bits_per_raw_sample
                                                         :st->codecpar->bits_per_coded_sample;
    info_.bitDepth=depth>8?depth:8;
    AVRational fr=av_guess_frame_rate(fmt,st,nullptr);
    info_.fps=fr.den?av_q2d(fr):0;
    info_.duration=st->duration>0?st->duration*av_q2d(st->time_base):(fmt->duration>0?fmt->duration/(double)AV_TIME_BASE:0);
    // 0.9.4.167 (P1): normalize the stream-time origin. Sampling targets
    // are video-time (0-based); without this offset a nonzero start_time
    // shifts every selected sample (verified 2.5 s shift on an
    // output_ts_offset fixture in 0.9.4.166).
    info_.startOffsetSec=0;
    if(st->start_time!=AV_NOPTS_VALUE){
      const double off=st->start_time*av_q2d(st->time_base);
      if(std::isfinite(off)) info_.startOffsetSec=off;
    }
    // 0.9.4.195: Matroska/WebM commonly omits AVStream.duration while its
    // per-track DURATION tag (HH:MM:SS.nnn) carries the video track end.
    // Falling back to container duration here counted a longer audio track as
    // missing video and rejected complete clips; prefer the track tag.
    if(st->duration<=0 && st->metadata){
      AVDictionaryEntry* de=av_dict_get(st->metadata,"DURATION",nullptr,0);
      double tagEnd=0.0;
      if(de && parseHmsDuration(de->value,tagEnd)){
        const double tagDur=tagEnd-info_.startOffsetSec;
        if(std::isfinite(tagDur) && tagDur>0.05) info_.duration=tagDur;
      }
    }
    // 0.9.4.195: some MP4 writers emit a negative edit-list/pre-roll origin:
    // video packets start before AVStream.start_time (often reported as 0)
    // while stream duration spans the full packet range. A player clamps the
    // lead-in and plays the complete clip; without anchoring at the first
    // packet PTS the tail looks missing by the lead-in length. Restrict this
    // to streams whose container and video durations agree (normal audio-tail
    // differences only); wildly inconsistent metadata is not normalized.
    if(fmt->duration>0 && std::fabs(fmt->duration/(double)AV_TIME_BASE-info_.duration)<=10.0){
      AVPacket* probe=av_packet_alloc();
      if(probe){
        for(int n=0;n<64 && av_read_frame(fmt,probe)>=0;++n){
          if(probe->stream_index==si){
            if(probe->pts!=AV_NOPTS_VALUE){
              const double firstPts=probe->pts*av_q2d(st->time_base);
              if(std::isfinite(firstPts) && firstPts<info_.startOffsetSec-0.05)
                info_.startOffsetSec=firstPts;
            }
            av_packet_unref(probe);
            break;
          }
          av_packet_unref(probe);
        }
        av_packet_free(&probe);
      }
    }
    return true;
#else
    std::ifstream f(path_from_utf8(p),std::ios::binary);if(!f)return false;
    path_=p; info_={};
    std::string q="ffprobe -v error -select_streams v:0 -show_entries stream=width,height,duration,r_frame_rate -of default=noprint_wrappers=1 \""+p+"\"";
    // Metadata class: 30 s budget (local probe, normally < 2 s).
    std::string out; if(!captureSilent(q,out,30000))return false;
    std::istringstream ss(out);std::string line;while(std::getline(ss,line)){auto pos=line.find('=');if(pos==std::string::npos)continue;auto k=line.substr(0,pos),v=line.substr(pos+1);try{if(k=="width")info_.width=std::stoi(v);else if(k=="height")info_.height=std::stoi(v);else if(k=="duration")info_.duration=std::stod(v);}catch(...){}}
    return info_.width>0&&info_.height>0&&info_.duration>0;
#endif
}
bool VideoDecoder::info(VideoInfo&o)const{o=info_;return !path_.empty();}
bool VideoDecoder::frameAt(double seconds,int w,int h,VideoFrame&o){
    std::vector<double> ts{seconds};
    std::vector<VideoFrame> frames;
    if(!framesAt(ts,w,h,frames) || frames.empty()) return false;
    o=std::move(frames.front());
    return true;
}
bool VideoDecoder::frameAtColor(double seconds,int w,int h,ColorFrame&o){
    if(path_.empty() || w<=0 || h<=0 || !std::isfinite(seconds) || seconds<0) return false;
#ifdef MSF_HAS_FFMPEG
    if(!fmt_ || !codec_ || stream_<0) return false;
    AVFormatContext* fmt=reinterpret_cast<AVFormatContext*>(fmt_);
    AVCodecContext* cc=reinterpret_cast<AVCodecContext*>(codec_);
    AVStream* st=fmt->streams[stream_];
    const double startOffC=info_.startOffsetSec;
    // 0.9.4.195: seek 1 s earlier (floored at 0). Seeking exactly to an
    // MPEG-TS stream's first timestamp can land on the keyframe but skip the
    // in-band SPS/PPS that precede it, leaving the H.264 decoder with zero
    // frames even though the file plays normally.
    double seekSecC=seconds+startOffC;
    if(seekSecC>0.0) seekSecC=std::max(0.0,seekSecC-1.0);
    int64_t ts=av_rescale_q((int64_t)(seekSecC*1000000.0),AV_TIME_BASE_Q,st->time_base);
    if(av_seek_frame(fmt,stream_,ts,AVSEEK_FLAG_BACKWARD)<0) return false;
    avcodec_flush_buffers(cc);
    AVPacket* pkt=av_packet_alloc(); AVFrame* fr=av_frame_alloc();
    if(!pkt||!fr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    AVFrame* xfr=av_frame_alloc();
    if(!xfr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    bool got=false;
    while(!got && av_read_frame(fmt,pkt)>=0){
        if(pkt->stream_index==stream_ && avcodec_send_packet(cc,pkt)>=0){
            while(avcodec_receive_frame(cc,fr)>=0){
                double t=fr->best_effort_timestamp==AV_NOPTS_VALUE?seconds:fr->best_effort_timestamp*av_q2d(st->time_base)-startOffC;
                if(t+0.05<seconds) continue;
                // 0.9.4.170 (F-2): download HW frames before conversion.
                // A failed download fails this frame (display path has no
                // retry; the next scan rebuilds it the same way).
                AVFrame* src=fr;
                if(hwActive_ && isHwPixFmt(fr->format)){
                    av_frame_unref(xfr);
                    if(av_hwframe_transfer_data(xfr,fr,0)<0) break;
                    if(!hwUsed_) hwUsed_=true;
                    src=xfr;
                }
                AVFrame* dst=av_frame_alloc(); if(!dst) break;
                dst->format=AV_PIX_FMT_RGB24; dst->width=w; dst->height=h;
                SwsContext* sws=sws_getContext(src->width,src->height,(AVPixelFormat)src->format,w,h,AV_PIX_FMT_RGB24,SWS_BILINEAR,nullptr,nullptr,nullptr);
                if(sws && av_frame_get_buffer(dst,1)>=0){
                    sws_scale(sws,src->data,src->linesize,0,src->height,dst->data,dst->linesize);
                    o.timestamp=t; o.width=w; o.height=h; o.rgb.resize((size_t)w*h*3);
                    for(int y=0;y<h;++y) std::copy(dst->data[0]+y*dst->linesize[0],dst->data[0]+y*dst->linesize[0]+w*3,o.rgb.begin()+size_t(y)*w*3);
                    got=true;
                }
                if(sws)sws_freeContext(sws); av_frame_free(&dst);
                break;
            }
        }
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt); av_frame_free(&fr); av_frame_free(&xfr);
    return got;
#else
    (void)o; return false;
#endif
}

bool VideoDecoder::framesAt(const std::vector<double>& seconds,int w,int h,std::vector<VideoFrame>& out,
                      const std::atomic<bool>* cancel,std::size_t* decodedOut,std::size_t* errorOut,std::size_t* noptsOut){
    out.clear();
    forcedIncomplete_=false;
    if(errorOut) *errorOut=0;
    if(noptsOut) *noptsOut=0;
    if(path_.empty() || w<=0 || h<=0 || seconds.empty()) return false;
    if(cancel && cancel->load(std::memory_order_relaxed)) return false;
#ifdef MSF_HAS_FFMPEG
    if(!fmt_ || !codec_ || stream_<0) return false;
    std::vector<double> targets=seconds;
    targets.erase(std::remove_if(targets.begin(),targets.end(),[](double v){return !std::isfinite(v)||v<0;}),targets.end());
    if(targets.empty()) return false;
    std::sort(targets.begin(),targets.end());
    targets.erase(std::unique(targets.begin(),targets.end(),[](double a,double b){return std::abs(a-b)<1e-6;}),targets.end());
    AVFormatContext* fmt=reinterpret_cast<AVFormatContext*>(fmt_);
    AVCodecContext* cc=reinterpret_cast<AVCodecContext*>(codec_);
    AVStream* st=fmt->streams[stream_];
    // 0.9.4.167 (P1): normalize the stream-time origin. Targets are
    // video-time (0-based); seeking and frame times translate by the
    // recorded offset so containers with nonzero start_time sample the
    // same content as zero-start ones.
    const double startOff=info_.startOffsetSec;
    // 0.9.4.195: look back 1 s (never before 0) so MPEG-TS seeks include the
    // in-band SPS/PPS before the first keyframe; exact-timestamp seeks decode
    // zero frames for those streams.
    double seekSec=targets.front()+startOff;
    if(seekSec>0.0) seekSec=std::max(0.0,seekSec-1.0);
    int64_t ts=av_rescale_q((int64_t)(seekSec*1000000.0),AV_TIME_BASE_Q,st->time_base);
    if(av_seek_frame(fmt,stream_,ts,AVSEEK_FLAG_BACKWARD)<0) return false;
    avcodec_flush_buffers(cc);
    AVPacket* pkt=av_packet_alloc(); AVFrame* fr=av_frame_alloc();
    if(!pkt||!fr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    // 0.9.4.170 (F-2): scratch surface for HW frame download. HW frames
    // live on the GPU; sws_scale needs system memory, so D3D11 frames are
    // transferred here before conversion. Allocated once per sweep.
    AVFrame* xfr=av_frame_alloc();
    if(!xfr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    // Resolve a received frame to convertible system memory. Returns null
    // on HW download failure: pre-emit (out still empty) sets the retry
    // flag so the caller can restart the sweep in software; post-emit the
    // caller sees an ordinary sweep failure (existing contract).
    double hwDlMs=0, swsOutMs=0;
    auto resolveFrame=[&](AVFrame* f)->AVFrame*{
        if(!hwActive_ || !isHwPixFmt(f->format)) return f;
        av_frame_unref(xfr);
        const auto td0=std::chrono::steady_clock::now();
        const int tr=av_hwframe_transfer_data(xfr,f,0);
        hwDlMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-td0).count();
        if(tr<0){
            if(out.empty()) hwFailedPreEmit_=true;
            if(errorOut) ++(*errorOut);
            return nullptr;
        }
        if(!hwUsed_) hwUsed_=true;
        return xfr;
    };
    std::size_t next=0;
    // 0.9.4.155: count every frame FFmpeg actually produces, not just the
    // ones matching a sample target. GPU-decode replacement and frame-
    // download savings cannot be measured from kept frames alone.
    bool cancelled=false;
    // 0.9.4.158 (P1): last decoded frame time for the tail rule below.
    // 0.9.4.194: track the maximum frame display end (PTS + frame duration),
    // not only PTS. VFR/GIF-derived clips can carry a long final frame whose
    // display duration reaches the container duration; comparing duration
    // against the last PTS + fps slack alone rejected valid files as truncated.
    // 0.9.4.196: track the raw stream-time range of decoded frames. Some MP4s
    // carry junk/negative packets before the decodable first frame; anchoring
    // the 0-based timeline at the first *decoded* frame lets a complete clip
    // whose decoded span equals its declared duration succeed on a retry.
    double lastFrameEndT=-1e300,firstRawT=0,lastRawEnd=-1e300; bool anyDecoded=false;
    const double frameTb=av_q2d(st->time_base);
    auto noteFrame=[&](double raw,double t){
        if(!anyDecoded) firstRawT=raw;
        anyDecoded=true;
        double d=0.0;
        if(fr->duration>0){
            const double fd=fr->duration*frameTb;
            if(std::isfinite(fd)&&fd>0.0) d=fd;
        }
        if(t+d>lastFrameEndT) lastFrameEndT=t+d;
        if(raw+d>lastRawEnd) lastRawEnd=raw+d;
    };
    if(decodedOut) *decodedOut=0;
    SwsCache swsCache;
    auto emitFrame=[&](AVFrame* decoded,AVFrame*& resolved,double t)->bool{
        // 0.9.4.177: decoded-frame download is deferred until a frame matches
        // a sample target (see callers), and reused across targets of the same
        // decoded frame.
        if(!resolved) resolved=resolveFrame(decoded);
        AVFrame* src=resolved;
        if(!src) return false;
        AVFrame* dst=av_frame_alloc(); if(!dst) return false;
        dst->format=AV_PIX_FMT_GRAY8; dst->width=w; dst->height=h;
        SwsContext* sws=swsCache.get(src,w,h);
        if(!sws || av_frame_get_buffer(dst,1)<0){av_frame_free(&dst);return false;}
        const auto ts0=std::chrono::steady_clock::now();
        sws_scale(sws,src->data,src->linesize,0,src->height,dst->data,dst->linesize);
        swsOutMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-ts0).count();
        VideoFrame vf; vf.timestamp=t; vf.width=w; vf.height=h; vf.gray.resize((size_t)w*h);
        for(int y=0;y<h;++y) std::copy(dst->data[0]+y*dst->linesize[0],dst->data[0]+y*dst->linesize[0]+w,vf.gray.begin()+size_t(y)*w);
        av_frame_free(&dst); out.push_back(std::move(vf)); return true;
    };
    // 0.9.4.164 (P2): decode anomaly accounting. Rejected input packets
    // (including EAGAIN drops, which this sweep skips rather than draining
    // for -- a known frame-loss path, now visible) and non-EOF demuxer read
    // errors are counted, never silent. EAGAIN on receive is normal flow
    // control, not an error.
    int readRc=0;
    while(next<targets.size() && (readRc=av_read_frame(fmt,pkt))>=0){
        // Cooperative cancel between packet reads: a Stop (or the stall
        // watchdog) landing mid-sweep stops here instead of decoding to EOF.
        // 0.9.4.158 (P0): a cancelled sweep is a failure, never a partial
        // success. The flag is recorded so the tail below clears the
        // partial output instead of returning it as a usable sample set.
        if(cancel && cancel->load(std::memory_order_relaxed)){ av_packet_unref(pkt); cancelled=true; break; }
        if(pkt->stream_index==stream_){
            const int sent=avcodec_send_packet(cc,pkt);
            // 0.9.4.164 (P2): rejected input is counted, never silent.
            if(sent<0){ if(errorOut) ++(*errorOut); }
            else while(avcodec_receive_frame(cc,fr)>=0){
                if(decodedOut) ++(*decodedOut);
                // 0.9.4.177: defer HW frame download until a decoded frame
                // actually matches a sample target. Previously every decoded
                // intermediate frame was downloaded to CPU and discarded.
                // 0.9.4.166 (P1): a NOPTS frame carries no measured time; the
        // requested target is substituted and counted. Such samples hold
        // assumed, not observed, timing.
        double t=0,raw=0; const bool nopts=fr->best_effort_timestamp==AV_NOPTS_VALUE;
        if(nopts){ t=targets[next]; raw=t+startOff; if(noptsOut) ++(*noptsOut); }
        else { raw=fr->best_effort_timestamp*av_q2d(st->time_base); t=raw-startOff; }
                noteFrame(raw,t);
                AVFrame* resolved=nullptr;
                while(next<targets.size() && t+0.05>=targets[next]){
                    // 0.9.4.158 (P0): an emit failure is a sweep failure.
                    // Returning the frames gathered so far would let the
                    // caller fingerprint (and cache) an incomplete sample
                    // set as if it were complete.
                    if(!emitFrame(fr,resolved,t)) { av_packet_unref(pkt); av_packet_free(&pkt); av_frame_free(&fr); av_frame_free(&xfr); out.clear(); return false; }
                    ++next;
                }
                if(next>=targets.size()) break;
            }
        }
        av_packet_unref(pkt);
        if(next>=targets.size()) break;
        // Once decoding has passed the last requested timestamp, there is no useful work left.
        if(next<targets.size() && !out.empty() && out.back().timestamp>targets.back()+0.05) break;
    }
    // 0.9.4.164 (P2): a non-EOF demuxer error ends the sweep like EOF does;
    // count it so truncated/errored reads are visible in telemetry.
    if(readRc<0 && readRc!=AVERROR_EOF){ if(errorOut) ++(*errorOut); }
    // 0.9.4.158 (P1): EOF flush/drain. B-frames (and any reordered frames)
    // held inside the decoder never surface from av_read_frame, so without
    // a NULL-packet drain the tail samples would silently go missing while
    // the sweep still reported success.
    if(!cancelled && next<targets.size()){
        if(avcodec_send_packet(cc,nullptr)<0){ if(errorOut) ++(*errorOut); }
        else {
            while(next<targets.size() && avcodec_receive_frame(cc,fr)>=0){
                if(decodedOut) ++(*decodedOut);
                // 0.9.4.166 (P1): a NOPTS frame carries no measured time; the
        // requested target is substituted and counted. Such samples hold
        // assumed, not observed, timing.
        double t=0,raw=0; const bool nopts=fr->best_effort_timestamp==AV_NOPTS_VALUE;
        if(nopts){ t=targets[next]; raw=t+startOff; if(noptsOut) ++(*noptsOut); }
        else { raw=fr->best_effort_timestamp*av_q2d(st->time_base); t=raw-startOff; }
                noteFrame(raw,t);
                AVFrame* resolved=nullptr;
                while(next<targets.size() && t+0.05>=targets[next]){
                    if(!emitFrame(fr,resolved,t)) { av_packet_free(&pkt); av_frame_free(&fr); av_frame_free(&xfr); out.clear(); return false; }
                    ++next;
                }
            }
        }
    }
    av_packet_free(&pkt); av_frame_free(&fr); av_frame_free(&xfr);
    // 0.9.4.158 (P0/P1) completeness contract: success means every requested
    // sample was produced and no cancel landed mid-sweep, EXCEPT trailing
    // targets within endpoint-quantization slack of the last decoded frame.
    // The plan always appends the exact duration endpoint, but the last
    // decodable frame precedes it by up to a frame interval (low-fps files:
    // tenths of a second), so demanding it would fail legitimate files.
    // Cancelled sweeps always fail with cleared output: no partial sample
    // set may reach fingerprinting or the caches. A truncated file (or
    // decoder errors) leaves missing targets FAR beyond the slack, so it
    // still fails with nothing stored.
    if(cancelled || (cancel && cancel->load(std::memory_order_relaxed))){ out.clear(); return false; }
    double slack=0.5;
    if(info_.fps>0.5) slack=std::clamp(1.5/info_.fps,0.15,1.5);
    // 0.9.4.196: if the first decoded frame precedes the assumed origin and
    // the decoded stream span matches the declared video duration, retry once
    // anchored at that first frame. This separates negative/junk lead-in
    // packets from real truncation (decoded span must still cover duration).
    if(anyDecoded && info_.duration>0.0 && firstRawT<startOff-0.05){
        const double span=lastRawEnd-firstRawT;
        if(std::fabs(span-info_.duration)<=slack){
            info_.startOffsetSec=firstRawT;
            return framesAt(seconds,w,h,out,cancel,decodedOut,errorOut,noptsOut);
        }
    }
    if(!anyDecoded || out.empty()){ out.clear(); return false; }
    if(next<targets.size()){
        // Tail tolerance: trailing targets within endpoint-quantization slack
        // of the last frame's display end are excused (frame-grid / muxer
        // rounding / a long final VFR frame at the duration endpoint).
        // Anything else missing means real content loss (truncation, decode
        // errors) -> failure unless MSF_VIDEO_FORCE_INCOMPLETE explicitly
        // opts into storing a partial fingerprint for recovery diagnostics.
        bool tailOk=true;
        for(std::size_t k=next;k<targets.size();++k){
            if(!(targets[k]<=lastFrameEndT+slack)){ tailOk=false; break; }
        }
        if(!tailOk){
            if(!forceIncomplete_ && !forceIncompleteEnabled()){ out.clear(); return false; }
            forcedIncomplete_=true;
        }
    }
    for(std::size_t i=0;i<out.size();++i){
        if(!(out[i].timestamp+0.05>=targets[i])){ out.clear(); return false; }
        if(i>0 && out[i].timestamp+1e-6<out[i-1].timestamp){ out.clear(); return false; }
    }
    hwDownloadMs_=hwDlMs; swsMs_=swsOutMs;
    return true;
#else
    // Fallback keeps the same API. Without linked FFmpeg, delegate each requested
    // timestamp to the command-line decoder (the optimized single-pass path is used
    // whenever FFmpeg is linked).
    // 0.9.4.158: same completeness contract as the linked path (P0/P1),
    // including the endpoint tail tolerance (the CLI seek for a duration-
    // endpoint target yields no frame on low-fps files).
    std::size_t valid=0;
    std::vector<double> validStamps;
    std::size_t firstMissOrdinal=SIZE_MAX, lastOkOrdinal=0;
    double lastOkStamp=0; bool anyOk=false;
    for(double secondsAt:seconds){
        if(cancel && cancel->load(std::memory_order_relaxed)){ out.clear(); return false; }
        if(!std::isfinite(secondsAt)||secondsAt<0) continue;
        const std::size_t vi=valid++;
        validStamps.push_back(secondsAt);
        std::ostringstream cmd; cmd<<"ffmpeg -v error -ss "<<secondsAt<<" -i \""<<path_<<"\" -frames:v 1 -vf scale="<<w<<":"<<h<<",format=gray -f rawvideo pipe:1";
        // Decode class: 120 s budget (single frame, normally < 10 s).
        // 0.9.4.164 (P2): CLI/decode failures count like linked-path errors.
        std::string raw; if(!captureSilent(cmd.str(),raw,120000)){ firstMissOrdinal=std::min(firstMissOrdinal,vi); if(errorOut) ++(*errorOut); continue; }
        if(raw.size()!=(size_t)w*h){ firstMissOrdinal=std::min(firstMissOrdinal,vi); if(errorOut) ++(*errorOut); continue; }
        std::vector<std::uint8_t> data(raw.begin(),raw.end());
        out.push_back({secondsAt,w,h,std::move(data)});
        lastOkOrdinal=vi; lastOkStamp=secondsAt; anyOk=true;
        // No-FFmpeg fallback: each CLI decode yields at most one kept frame.
        if(decodedOut) ++(*decodedOut);
    }
    if(cancel && cancel->load(std::memory_order_relaxed)){ out.clear(); return false; }
    if(out.size()==valid) return !out.empty();
    // Partial CLI results fail, except trailing misses within endpoint slack
    // of the last produced sample. An interior gap means real content loss.
    if(!anyOk){ out.clear(); return false; }
    if(firstMissOrdinal<=lastOkOrdinal){ out.clear(); return false; }
    for(std::size_t k=0;k<validStamps.size();++k){
        if(k>lastOkOrdinal && !(validStamps[k]<=lastOkStamp+1.0)){ out.clear(); return false; }
    }
    return !out.empty();
#endif
}

bool VideoDecoder::framesAt96Plus32(const std::vector<double>& seconds,std::vector<VideoFrame>& out96,std::vector<VideoFrame>& out32,
                               const std::atomic<bool>* cancel,std::size_t* decodedOut,std::size_t* errorOut,std::size_t* noptsOut){
    out96.clear(); out32.clear();
    derive32Ms_=0;
    // 0.9.4.158: framesAt owns the completeness contract (including the
    // endpoint tail tolerance), so a true result is used as-is.
    if(!framesAt(seconds,96,96,out96,cancel,decodedOut,errorOut,noptsOut)){ out96.clear(); out32.clear(); return false; }
    const auto deriveT0=std::chrono::steady_clock::now();
    out32.reserve(out96.size());
    for(const auto& f:out96){
        if(f.width!=96||f.height!=96||f.gray.size()!=(std::size_t)96*96) continue;
        VideoFrame d; d.timestamp=f.timestamp; d.width=32; d.height=32;
        d.gray.resize((std::size_t)32*32);
        for(int y=0;y<32;++y)for(int x=0;x<32;++x){
            unsigned s=0;
            for(int dy=0;dy<3;++dy)for(int dx=0;dx<3;++dx) s+=f.gray[(std::size_t)(y*3+dy)*96+x*3+dx];
            d.gray[(std::size_t)y*32+x]=(std::uint8_t)((s+4)/9);
        }
        out32.push_back(std::move(d));
    }
    derive32Ms_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-deriveT0).count();
    // 0.9.4.158: the 32x32 set must stay 1:1 with the 96x96 sweep; a short
    // derived set is a sweep failure, not a smaller fingerprint.
    if(out32.size()!=out96.size() || out32.empty()){ out96.clear(); out32.clear(); return false; }
    return true;
}

bool VideoDecoder::framesAt96Plus32ExactSparse(const std::vector<double>& seconds,std::vector<VideoFrame>& out96,std::vector<VideoFrame>& out32,
                                               SparseSeekStats* st,const std::atomic<bool>* cancel,
                                               std::size_t* errorOut,std::size_t* noptsOut){
    // E-3B executor timing helper, file-local so it cannot be mistaken for a
    // shared API.
    const auto msSince=[](const std::chrono::steady_clock::time_point& t){
        return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    };
    out96.clear(); out32.clear();
    derive32Ms_=0; hwDownloadMs_=swsMs_=0;
    if(errorOut) *errorOut=0;
    if(noptsOut) *noptsOut=0;
    if(path_.empty()||seconds.empty()) return false;
    if(cancel && cancel->load(std::memory_order_relaxed)) return false;
#ifdef MSF_HAS_FFMPEG
    if(!fmt_ || !codec_ || stream_<0) return false;
    // Same target normalization as framesAt(): the executor must select exactly
    // the frames the production sweep would select for the same plan.
    std::vector<double> targets;
    targets.reserve(seconds.size());
    for(double v:seconds) if(std::isfinite(v)&&v>=0.0) targets.push_back(v);
    if(targets.empty()) return false;
    std::sort(targets.begin(),targets.end());
    targets.erase(std::unique(targets.begin(),targets.end(),[](double a,double b){return std::abs(a-b)<1e-6;}),targets.end());
    AVFormatContext* fmt=reinterpret_cast<AVFormatContext*>(fmt_);
    AVCodecContext* cc=reinterpret_cast<AVCodecContext*>(codec_);
    AVStream* strm=fmt->streams[stream_];
    const double tbSec=av_q2d(strm->time_base);
    const auto tAll=std::chrono::steady_clock::now();
    SparseSeekStats local;
    double hwDlMs=0,swsOutMs=0;
    AVPacket* pkt=av_packet_alloc(); AVFrame* fr=av_frame_alloc();
    if(!pkt||!fr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    // 0.9.4.170 (F-2): scratch surface for HW frame download (as in framesAt).
    AVFrame* xfr=av_frame_alloc();
    if(!xfr){av_packet_free(&pkt);av_frame_free(&fr);return false;}
    SwsCache swsCache;
    bool failed=false, cancelled=false, anyDecoded=false;
    double lastDecodedT=0.0;
    const double offSec=info_.startOffsetSec;
    std::size_t ti=0;
    bool landingChecked=false;
    bool landingViolationThisSeek=false;
    bool firstPktSeen=false;
    int64_t firstPktTs=AV_NOPTS_VALUE;
    bool done=false;
    double curTarget=0.0;
    int64_t curBackPts=0;
    auto consumeFrame=[&](AVFrame* frame)->bool{
        ++local.decoded; anyDecoded=true;
        const bool nopts=frame->best_effort_timestamp==AV_NOPTS_VALUE;
        if(!landingChecked){
            landingChecked=true;
            // The executor contract. If the decoder's first output is later
            // than what we asked for, production's frame may be unreachable.
            // Do not fail immediately: the caller retries one keyframe earlier
            // because B-frame DTS can put a keyframe's packet before the seek
            // request while its first output PTS is after target-0.05.
            if(!nopts && frame->best_effort_timestamp>curBackPts){
                landingViolationThisSeek=true;
                return true;
            }
        }
        // 0.9.4.167 (P1): compare in video time (stream PTS minus the
        // recorded offset), so offset containers select the same
        // content as zero-start ones. NOPTS falls back to the target.
        double ft;
        if(nopts){ ft=curTarget; if(noptsOut) ++(*noptsOut); }
        else ft=frame->best_effort_timestamp*tbSec-offSec;
        lastDecodedT=ft;
        if(ft+0.05<curTarget) return true;
        const auto tc0=std::chrono::steady_clock::now();
        // 0.9.4.170 (F-2): download HW frames before conversion.
        // A failed download rejects the candidate (the planner
        // then uses the sequential path), never a partial sample.
        AVFrame* src=frame; bool downloadFailed=false;
        if(hwActive_ && isHwPixFmt(frame->format)){
            av_frame_unref(xfr);
            const auto td=std::chrono::steady_clock::now();
            const int dtr=av_hwframe_transfer_data(xfr,frame,0);
            hwDlMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-td).count();
            if(dtr<0) downloadFailed=true;
            else { if(!hwUsed_) hwUsed_=true; src=xfr; }
        }
        if(downloadFailed){
            if(out96.empty()) hwFailedPreEmit_=true;
            if(errorOut) ++(*errorOut);
            return false;
        }
        AVFrame* dst=av_frame_alloc();
        bool converted=false;
        if(dst){
            dst->format=AV_PIX_FMT_GRAY8; dst->width=96; dst->height=96;
            SwsContext* sws=swsCache.get(src,96,96);
            if(sws&&av_frame_get_buffer(dst,1)>=0){
                const auto ts=std::chrono::steady_clock::now();
                sws_scale(sws,src->data,src->linesize,0,src->height,dst->data,dst->linesize);
                swsOutMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-ts).count();
                VideoFrame vf; vf.timestamp=ft; vf.width=96; vf.height=96; vf.gray.resize((size_t)96*96);
                for(int y=0;y<96;++y) std::copy(dst->data[0]+y*dst->linesize[0],dst->data[0]+y*dst->linesize[0]+96,vf.gray.begin()+size_t(y)*96);
                out96.push_back(std::move(vf));
                converted=true;
            }
            av_frame_free(&dst);
        }
        local.convertMs+=msSince(tc0);
        if(!converted){
            if(errorOut) ++(*errorOut);
            return false;
        }
        ++local.emitted; done=true; return true;
    };
    while(ti<targets.size() && !failed && !cancelled){
        if(cancel && cancel->load(std::memory_order_relaxed)){ cancelled=true; break; }
        curTarget=targets[ti];
        // Seek to target - 0.05, not target. The predicate admits a frame up to
        // 0.05 s EARLIER than the target, so landing on a keyframe at or before
        // target is not enough to reach the frame production would pick. Landing
        // at or before target-0.05 guarantees it is reachable. This is the E-2B
        // fix; the predicate, tolerance and target are all unchanged.
        // 0.9.4.167 (P1): seek in stream time (video-time target + offset).
        int64_t seekPts=av_rescale_q(
            (int64_t)((std::max(0.0,curTarget-0.05)+offSec)*1000000.0),AV_TIME_BASE_Q,strm->time_base);
        bool exhausted=false;
        int landingRetries=0;
        for(;;){
            if(cancel && cancel->load(std::memory_order_relaxed)){ cancelled=true; break; }
            curBackPts=seekPts;
            const auto ts0=std::chrono::steady_clock::now();
            if(av_seek_frame(fmt,stream_,curBackPts,AVSEEK_FLAG_BACKWARD)<0){++local.seekFailures;failed=true;break;}
            avcodec_flush_buffers(cc);
            ++local.seeks; local.seekMs+=msSince(ts0);
            done=false; landingChecked=false; landingViolationThisSeek=false;
            firstPktSeen=false; firstPktTs=AV_NOPTS_VALUE;
            const long long decodedBeforeSeek=local.decoded;
            int readRc=0;
            while(!done && !failed && !cancelled && !landingViolationThisSeek){
                if(cancel && cancel->load(std::memory_order_relaxed)){ cancelled=true; break; }
                readRc=av_read_frame(fmt,pkt);
                if(readRc<0) break;
                if(pkt->stream_index!=stream_){av_packet_unref(pkt);continue;}
                if(!firstPktSeen){
                    firstPktSeen=true;
                    firstPktTs = pkt->dts!=AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
                }
                const auto td0=std::chrono::steady_clock::now();
                const int sent=avcodec_send_packet(cc,pkt);
                local.decodeMs+=msSince(td0);
                av_packet_unref(pkt);
                if(sent<0){ if(errorOut) ++(*errorOut); continue; }
                for(;;){
                    const auto tr0=std::chrono::steady_clock::now();
                    const int got=avcodec_receive_frame(cc,fr);
                    local.decodeMs+=msSince(tr0);
                    if(got<0) break;
                    if(!consumeFrame(fr)){ failed=true; break; }
                    if(done || landingViolationThisSeek) break;
                }
            }
            if(failed||cancelled) break;
            // EOF flush/drain: B-frames and reordered frames are held inside the
            // decoder until a NULL packet is sent. Production framesAt() drains the
            // tail; without doing the same here the last sample(s) silently vanish.
            if(!done && !landingViolationThisSeek && readRc<0){
                if(readRc!=AVERROR_EOF){ if(errorOut) ++(*errorOut); }
                const auto td0=std::chrono::steady_clock::now();
                const int sentEnd=avcodec_send_packet(cc,nullptr);
                local.decodeMs+=msSince(td0);
                if(sentEnd<0){ if(errorOut) ++(*errorOut); }
                else {
                    for(;;){
                        const auto tr0=std::chrono::steady_clock::now();
                        const int got=avcodec_receive_frame(cc,fr);
                        local.decodeMs+=msSince(tr0);
                        if(got<0) break;
                        if(!consumeFrame(fr)){ failed=true; break; }
                        if(done || landingViolationThisSeek) break;
                    }
                }
            }
            if(failed||cancelled) break;
            if(landingViolationThisSeek){
                ++landingRetries;
                if(landingRetries>8 || !firstPktSeen || firstPktTs==AV_NOPTS_VALUE){
                    ++local.landingViolations; failed=true; break;
                }
                // Step behind the landed keyframe so the demuxer returns the
                // previous keyframe. A B-frame keyframe can have DTS <= request
                // while its first output PTS is after target-0.05 (seen on 30fps
                // H.264); retrying one keyframe earlier preserves the production
                // frame from target-0.05 onward.
                const int64_t margin=std::max<int64_t>(1,(int64_t)std::llround(0.5/std::max(1e-9,tbSec)));
                int64_t nextPts = firstPktTs>margin ? firstPktTs-margin : 0;
                if(nextPts>=curBackPts) nextPts = curBackPts>margin ? curBackPts-margin : 0;
                if(nextPts>=seekPts || seekPts<=0){
                    ++local.landingViolations; failed=true; break;
                }
                seekPts=nextPts;
                continue;
            }
            if(!done){
                // Match framesAt()'s endpoint tail tolerance: trailing targets within
                // slack of the last decoded frame are excused, not emitted. Only a
                // seek that actually decoded frames can vouch for the last frame.
                double slack=0.5;
                if(info_.fps>0.5) slack=std::clamp(1.5/info_.fps,0.15,1.5);
                bool excusable = anyDecoded && local.decoded>decodedBeforeSeek;
                if(excusable){
                    for(std::size_t k=ti;k<targets.size();++k){
                        if(!(targets[k]<=lastDecodedT+slack)){ excusable=false; break; }
                    }
                }
                if(!excusable){ failed=true; break; }
                exhausted=true; break;
            }
            break;
        }
        if(failed||cancelled) break;
        if(exhausted){ ti=targets.size(); break; }
        ++ti;
    }
    av_packet_free(&pkt); av_frame_free(&fr); av_frame_free(&xfr);
    hwDownloadMs_=hwDlMs; swsMs_=swsOutMs;
    local.totalMs=msSince(tAll);
    if(st)*st=local;
    if(cancelled || (cancel && cancel->load(std::memory_order_relaxed))){
        out96.clear(); out32.clear(); return false;
    }
    // The executor contract. A candidate is usable only when every non-excused
    // target was produced with the production predicate, with no landing
    // violation and no partial/truncated result. Trailing endpoint targets
    // excused by the framesAt() tolerance are deliberately absent from both
    // output vectors, exactly as in the production sweep.
    if(failed || local.landingViolations>0 || !anyDecoded || out96.empty()){
        out96.clear(); out32.clear(); return false;
    }
    if(out96.size()>targets.size()){ out96.clear(); out32.clear(); return false; }
    for(std::size_t i=0;i<out96.size();++i){
        if(!(out96[i].timestamp+0.05>=targets[i])){ out96.clear(); out32.clear(); return false; }
        if(i>0 && out96[i].timestamp+1e-6<out96[i-1].timestamp){ out96.clear(); out32.clear(); return false; }
    }
    const auto deriveT0=std::chrono::steady_clock::now();
    out32.reserve(out96.size());
    for(const auto& f:out96){
        if(f.width!=96||f.height!=96||f.gray.size()!=(std::size_t)96*96) continue;
        VideoFrame d; d.timestamp=f.timestamp; d.width=32; d.height=32;
        d.gray.resize((std::size_t)32*32);
        for(int y=0;y<32;++y)for(int x=0;x<32;++x){
            unsigned s=0;
            for(int dy=0;dy<3;++dy)for(int dx=0;dx<3;++dx) s+=f.gray[(std::size_t)(y*3+dy)*96+x*3+dx];
            d.gray[(std::size_t)y*32+x]=(std::uint8_t)((s+4)/9);
        }
        out32.push_back(std::move(d));
    }
    derive32Ms_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-deriveT0).count();
    // A partial 32x32 derivation would also be a wrong fingerprint, so the
    // counts are re-checked rather than trusting the skip above.
    if(out32.size()!=out96.size() || out32.empty()){ out96.clear(); out32.clear(); return false; }
    return true;
#else
    (void)st; (void)cancel; (void)errorOut; (void)noptsOut;
    return false;  // no FFmpeg: exact sparse seek is unavailable, never faked
#endif
}

std::string VideoDecoder::codecName() const {
#ifdef MSF_HAS_FFMPEG
    if(!fmt_ || stream_<0) return std::string();
    AVFormatContext* fmt=reinterpret_cast<AVFormatContext*>(fmt_);
    if(stream_>=(int)fmt->nb_streams) return std::string();
    const AVCodec* dec=avcodec_find_decoder(fmt->streams[stream_]->codecpar->codec_id);
    return dec?std::string(dec->name):std::string();
#else
    return std::string();
#endif
}

double VideoDecoder::gopFramesFromIndex() const {
#ifdef MSF_HAS_FFMPEG
    if(!fmt_ || stream_<0) return -1.0;
    AVFormatContext* fmt=reinterpret_cast<AVFormatContext*>(fmt_);
    if(stream_>=(int)fmt->nb_streams) return -1.0;
    AVStream* st=fmt->streams[stream_];
    // Container index, not a decode: cheap enough to run on every file.
    const int entries=avformat_index_get_entries_count(st);
    if(entries<=0) return -1.0;
    // Prefer the real frame count when the container provides one, so the GOP
    // is in frames rather than in index entries.
    double frames = st->nb_frames>0 ? (double)st->nb_frames : 0.0;
    if(frames<=0.0){
        const double dur=info_.duration>0?info_.duration:0.0;
        if(dur>0.0 && info_.fps>0.0) frames=dur*info_.fps;
    }
    if(frames<=0.0) return -1.0;
    return frames/(double)entries;
#else
    return -1.0;
#endif
}

void VideoDecoder::close(){
#ifdef MSF_HAS_FFMPEG
    hwDownloadMs_=swsMs_=derive32Ms_=0;
    if(codec_){auto*p=reinterpret_cast<AVCodecContext*>(codec_);avcodec_free_context(&p);codec_=nullptr;}
    if(fmt_){auto*p=reinterpret_cast<AVFormatContext*>(fmt_);avformat_close_input(&p);fmt_=nullptr;}
    // 0.9.4.170: hwDev_ borrows the process device (never freed here).
    hwDev_=nullptr; hwActive_=false;
#endif
    path_.clear();info_={};
}
}
