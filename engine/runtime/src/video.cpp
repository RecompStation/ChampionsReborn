#include "champions/video.hpp"
#include <algorithm>
#include <cstring>
#include <vector>
#include "iv_datatypedef.h"
#include "iv.h"
#include "ivd.h"
#include "impeg2d.h"

namespace champions::video {
namespace {
using Byte=std::uint8_t;
struct Mpeg final : Decoder {
    Format info{};
    std::span<const Byte> bytes;
    std::vector<iv_mem_rec_t> records;
    std::vector<std::vector<Byte>> storage;
    std::vector<Byte> pixels,input;
    iv_obj_t* codec{};
    bool flushing{},done{},initialized{};
    ~Mpeg() override{
        if(!initialized)return;
        iv_retrieve_mem_rec_ip_t ip{};
        iv_retrieve_mem_rec_op_t op{};
        ip.u4_size=sizeof(ip);op.u4_size=sizeof(op);
        ip.e_cmd=IV_CMD_RETRIEVE_MEMREC;
        ip.pv_mem_rec_location=records.data();
        impeg2d_api_function(codec,&ip,&op);
    }
    std::uint64_t count{};
    Format format() const override{return info;}
    bool mode(IVD_VIDEO_DECODE_MODE_T value){
        ivd_ctl_set_config_ip_t ip{};
        ivd_ctl_set_config_op_t op{};
        ip.u4_size=sizeof(ip);op.u4_size=sizeof(op);
        ip.e_cmd=IVD_CMD_VIDEO_CTL;ip.e_sub_cmd=IVD_CMD_CTL_SETPARAMS;
        ip.e_frm_skip_mode=IVD_SKIP_NONE;
        ip.e_frm_out_mode=IVD_DISPLAY_FRAME_OUT;
        ip.e_vid_dec_mode=value;
        return impeg2d_api_function(codec,&ip,&op)==IV_SUCCESS;
    }
    bool open(std::span<const Byte> stream){
        if(stream.size()<12 || stream.size()>256u*1024*1024 || std::memcmp(stream.data(),"\0\0\1\xb3",4))return false;
        constexpr unsigned rates[]={0,24000,24,25,30000,30,50,60000,60};
        unsigned r=stream[7]&15;
        if(r<1 || r>8)return false;
        unsigned w=stream[4]*16u+(stream[5]>>4),h=(stream[5]&15u)*256+stream[6];
        if(w<16 || h<16 || w>1920 || h>1088 || w%16 || h%16)return false;
        info={w,h,rates[r],rates[r]>1000?1001u:1u};
        bytes=stream;
        iv_num_mem_rec_ip_t ask{};
        iv_num_mem_rec_op_t reply{};
        ask.u4_size=sizeof(ask);ask.e_cmd=IV_CMD_GET_NUM_MEM_REC;
        reply.u4_size=sizeof(reply);
        if(impeg2d_api_function(nullptr,&ask,&reply)!=IV_SUCCESS ||
           !reply.u4_num_mem_rec || reply.u4_num_mem_rec>256)return false;
        records.resize(reply.u4_num_mem_rec);
        for(auto& m:records)m.u4_size=sizeof(m);
        impeg2d_fill_mem_rec_ip_t fill{};
        impeg2d_fill_mem_rec_op_t mem{};
        auto& request=fill.s_ivd_fill_mem_rec_ip_t;
        request.u4_size=sizeof(fill);request.e_cmd=IV_CMD_FILL_NUM_MEM_REC;
        request.pv_mem_rec_location=records.data();
        request.u4_max_frm_wd=w;request.u4_max_frm_ht=h;
        fill.e_output_format=IV_YUV_420P;
        mem.s_ivd_fill_mem_rec_op_t.u4_size=sizeof(mem);
        if(impeg2d_api_function(nullptr,&fill,&mem)!=IV_SUCCESS ||
           mem.s_ivd_fill_mem_rec_op_t.u4_num_mem_rec_filled!=records.size())return false;
        std::size_t budget=128u<<20;
        for(auto& m:records){
            auto a=m.u4_mem_alignment;
            if(!a || a>65536 || (a&(a-1)) || m.u4_mem_size>budget)return false;
            budget-=m.u4_mem_size;
            auto& block=storage.emplace_back(m.u4_mem_size+a);
            void* p=block.data();
            auto size=block.size();
            if(!(m.pv_base=std::align(a,m.u4_mem_size,p,size)))return false;
        }
        codec=static_cast<iv_obj_t*>(records[0].pv_base);
        codec->u4_size=sizeof(*codec);
        codec->pv_fxns=reinterpret_cast<void*>(impeg2d_api_function);
        impeg2d_init_ip_t init{};
        impeg2d_init_op_t result{};
        auto& cfg=init.s_ivd_init_ip_t;
        cfg.u4_size=sizeof(init);cfg.e_cmd=IVD_API_COMMAND_TYPE_T(IV_CMD_INIT);
        cfg.pv_mem_rec_location=records.data();cfg.u4_num_mem_rec=unsigned(records.size());
        cfg.u4_frm_max_wd=w;cfg.u4_frm_max_ht=h;cfg.e_output_format=IV_YUV_420P;
        result.s_ivd_init_op_t.u4_size=sizeof(result);
        if(impeg2d_api_function(codec,&init,&result)!=IV_SUCCESS)return false;
        initialized=true;
        if(!mode(IVD_DECODE_HEADER))return false;
        ivd_video_decode_ip_t ip{};
        ivd_video_decode_op_t op{};
        ip.u4_size=sizeof(ip);op.u4_size=sizeof(op);
        ip.e_cmd=IVD_CMD_VIDEO_DECODE;
        input.resize((1u<<20)+256);
        ip.u4_num_Bytes=unsigned(std::min<std::size_t>(bytes.size(),1u<<20));
        std::memcpy(input.data(),bytes.data(),ip.u4_num_Bytes);
        ip.pv_stream_buffer=input.data();
        if(impeg2d_api_function(codec,&ip,&op)!=IV_SUCCESS || op.u4_pic_wd!=w || op.u4_pic_ht!=h)return false;
        pixels.resize(w*h*3/2);
        return mode(IVD_DECODE_FRAME);
    }
    Result next(Picture& out) override {
        out={};
        if(done)return Result::end;
        unsigned area=info.width*info.height;
        for(unsigned attempt=0;attempt<16;attempt++){
            if(bytes.empty() && !flushing){
                ivd_ctl_flush_ip_t flush{};
                ivd_ctl_flush_op_t status{};
                flush.u4_size=sizeof(flush);status.u4_size=sizeof(status);
                flush.e_cmd=IVD_CMD_VIDEO_CTL;flush.e_sub_cmd=IVD_CMD_CTL_FLUSH;
                if(impeg2d_api_function(codec,&flush,&status)!=IV_SUCCESS)return Result::error;
                flushing=true;
            }
            ivd_video_decode_ip_t ip{};
            ivd_video_decode_op_t op{};
            ip.u4_size=sizeof(ip);op.u4_size=sizeof(op);
            ip.e_cmd=IVD_CMD_VIDEO_DECODE;
            ip.u4_num_Bytes=unsigned(std::min<std::size_t>(bytes.size(),1u<<20));
            if(!flushing){
                std::memcpy(input.data(),bytes.data(),ip.u4_num_Bytes);
                std::memset(input.data()+ip.u4_num_Bytes,0,256);
                ip.pv_stream_buffer=input.data();
            }
            auto& buf=ip.s_out_buffer;
            buf.u4_num_bufs=3;
            for(unsigned i=0;i<3;i++){
                buf.pu1_bufs[i]=pixels.data()+(i?area+(i-1)*area/4:0);
                buf.u4_min_out_buf_size[i]=i?area/4:area;
            }
            auto code=impeg2d_api_function(codec,&ip,&op);
            if(flushing && !op.u4_output_present){done=true;return Result::end;}
            if(code!=IV_SUCCESS || (!flushing && !op.u4_num_bytes_consumed) ||
               op.u4_num_bytes_consumed>ip.u4_num_Bytes)return Result::error;
            bytes=bytes.subspan(op.u4_num_bytes_consumed);
            if(!op.u4_output_present)continue;
            auto& p=op.s_disp_frm_buf;
            if(p.u4_y_wd!=info.width || p.u4_y_ht!=info.height || p.u4_y_strd!=info.width ||
               p.u4_u_strd!=info.width/2 || p.u4_v_strd!=info.width/2)return Result::error;
            out={{pixels.data(),area},{pixels.data()+area,area/4},{pixels.data()+area+area/4,area/4},count++};
            return Result::frame;
        }
        return Result::error;
    }
};
}
std::unique_ptr<Decoder> mpeg2(std::span<const Byte> bytes){
    auto decoder=std::make_unique<Mpeg>();
    if(!decoder->open(bytes))return {};
    return decoder;
}
}
