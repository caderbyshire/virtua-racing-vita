#include "vita_gpu.h"
#include "vita_span_mesh.h"
#include "vita_fixed_edges.h"
#include "vita_scanout_mesh.h"
#include "vita_cabinet_raster.h"
extern "C" {
#include "../screen.h"
}
#include <psp2/gxm.h>
#include <psp2/display.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/dmac.h>
#include <SDL3/SDL_timer.h>
#include <psp2/kernel/sysmem.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef VR_ENHANCED_GXM
#include "vita_enhanced_cost.h"
extern bool vr_enhanced_recording;
#endif
extern "C" const SceGxmProgram vr_texture_v, vr_texture_f;
namespace {
constexpr unsigned width=496, height=384, atlas_width=8, atlas_height=1024;
constexpr unsigned quad_limit=32768, index_quads=16384;
enum class Memory { normal, vertex_code, fragment_code };

struct Block {
    SceUID id=-1;
    void *data=nullptr;
    unsigned offset=0;
    Memory kind=Memory::normal;
    bool mapped=false;

    bool allocate(unsigned bytes, Memory mode=Memory::normal, bool graphics=false) {
        kind=mode;
        const auto type=graphics ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW : SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE;
        const unsigned align=graphics ? 256*1024 : 4096;
        const unsigned size=(bytes+align-1)&~(align-1);
        id=sceKernelAllocMemBlock("VR polygon GPU",type,size,nullptr);
        if (id<0 || sceKernelGetMemBlockBase(id,&data)<0) return false;
        int err;
        if (kind==Memory::vertex_code) err=sceGxmMapVertexUsseMemory(data,size,&offset);
        else if (kind==Memory::fragment_code) err=sceGxmMapFragmentUsseMemory(data,size,&offset);
        else err=sceGxmMapMemory(data,size,SCE_GXM_MEMORY_ATTRIB_RW);
        return mapped=err>=0;
    }
    void release() {
        if (mapped) {
            if (kind==Memory::vertex_code) sceGxmUnmapVertexUsseMemory(data);
            else if (kind==Memory::fragment_code) sceGxmUnmapFragmentUsseMemory(data);
            else sceGxmUnmapMemory(data);
        }
        if (id>=0) sceKernelFreeMemBlock(id);
        id=-1; mapped=false; data=nullptr;
    }
};

struct Vertex { float x,y,u,v; };
struct Batch { size_t first,count; bool checker; };

bool ok(int err,const char *call) {
    if (err>=0) return true;
    fprintf(stderr,"Vita GXM %s failed (%08x)\n",call,unsigned(err));
    return false;
}

class VitaGPU final : public VitaRenderer {
#ifdef VR_ENHANCED_GXM
    uint32_t job_serial=0;
    VitaGxmCost *cost=nullptr;
#endif
    bool wait_notification(const char *name) {
#ifdef VR_ENHANCED_GXM
        const uint64_t start=cost ? SDL_GetTicksNS() : 0;
#endif
        const bool result=ok(sceGxmNotificationWait(&complete),name);
#ifdef VR_ENHANCED_GXM
        if (start) cost->fence_ns+=SDL_GetTicksNS()-start;
#endif
        return result;
    }
    bool initialized=false;
    Block vdm,vertex_ring,fragment_ring,fragment_code,patch,vertex_usse,fragment_usse;
    Block vertices,indices,background,palette,pixels;
    std::vector<uint8_t> host_memory;
    std::vector<Batch> batches;
    std::vector<gpu3d_edge> edges;
    SceGxmContext *ctx=nullptr;
    SceGxmRenderTarget *target=nullptr;
    SceGxmColorSurface surface{};
    SceGxmTexture background_tex{},palette_tex{};
    SceGxmShaderPatcher *patcher=nullptr;
    SceGxmShaderPatcherId vertex_id=nullptr,fragment_id=nullptr;
    SceGxmVertexProgram *vp=nullptr;
    SceGxmFragmentProgram *solid=nullptr,*checker=nullptr;
    const SceGxmProgramParameter *matrix=nullptr;
    size_t quads=0;
    int edge_fraction_range=15*(1<<12); // 1/32 pixel clearance on both sides
    SceGxmNotification complete{};
    std::array<uint64_t,atlas_height> atlas_keys;
    unsigned occupied=0;

    // Complete the CPU stores before the DMA call and order subsequent CPU accesses.
    static void drain_picture_stores() { asm volatile("dsb sy" ::: "memory"); }
    static int ordered_dma_copy(void *dst,const void *src,size_t size) {
        drain_picture_stores();
        const int status=sceDmacMemcpy(dst,src,size);
        drain_picture_stores();
        return status;
    }
    void upload_pixels(void *dst,const void *src,size_t bytes) {
        // Smaller dirty bands cost less than issuing a DMA request.
        if (dma_upload && bytes>=65536) {
            if (ordered_dma_copy(dst,src,bytes)>=0) return;
            picture_dma_verified=dma_upload=false;
        }
        std::memcpy(dst,src,bytes);
    }

    // Write 64 KiB at a time to cached ARM memory, then stream the completed
    // vertices to CDRAM. The first four vertices hold the backdrop rectangle.
    std::array<Vertex,4096> staged_vertices;
    class VertexWriter {
        VitaGPU &gpu;
        Vertex *destination;
        size_t sent=0, used=0;
    public:
        explicit VertexWriter(VitaGPU &owner,Vertex *output=nullptr) : gpu(owner),
            destination(output ? output : static_cast<Vertex*>(owner.vertices.data)+4) {}
        Vertex *next_quad() {
            if (used==gpu.staged_vertices.size()) flush();
            Vertex *v=gpu.staged_vertices.data()+used;
            used+=4;
            return v;
        }
        void flush() {
            if (!used) return;
            auto *dest=destination+sent;
            gpu.upload_pixels(dest,gpu.staged_vertices.data(),used*sizeof(Vertex));
            sent+=used; used=0;
        }
    };

    bool picture_dma_verified=false;

    bool picture_dma_tested=false;
    void measure_upload(std::vector<uint32_t> &picture) {
        if (picture_dma_tested) return;
        picture_dma_tested=true;
        auto *dst=static_cast<uint32_t *>(background.data);
        volatile uint32_t *visible=dst;
        const size_t words=picture.size(), bytes=words*sizeof(*dst);
        const auto original=picture;
        std::array<uint64_t,24> cpu{},dma{};
        auto copy=[&](unsigned round,unsigned step,bool hardware) {
            const uint32_t salt=(2*round+step+1)*0x9e3779b9u;
            for (size_t i=0;i<words;++i) picture[i]=original[i]^salt;
            visible[0]=~picture[0];
            visible[words/2]=~picture[words/2];
            visible[words-1]=~picture.back();
            drain_picture_stores();
            if (visible[0]!=~picture[0] || visible[words/2]!=~picture[words/2] ||
                visible[words-1]!=~picture.back()) return false;
            const uint64_t start=SDL_GetTicksNS();
            if (hardware) {
                if (ordered_dma_copy(dst,picture.data(),bytes)<0) return false;
                dma[round]=SDL_GetTicksNS()-start;
            } else {
                std::memcpy(dst,picture.data(),bytes);
                cpu[round]=SDL_GetTicksNS()-start;
            }
            for (size_t i=0;i<words;++i) if (visible[i]!=picture[i]) return false;
            return true;
        };
        bool passed=true;
        for (unsigned i=0;i<cpu.size() && passed;++i)
            passed=copy(i,0,i%2==0) && copy(i,1,i%2!=0);
        std::copy(original.begin(),original.end(),picture.begin());
        if (!passed) return;
        std::sort(cpu.begin(),cpu.end());
        std::sort(dma.begin(),dma.end());
        upload_cpu_us=(cpu[11]+cpu[12])/2000;
        upload_dma_us=(dma[11]+dma[12])/2000;
        picture_dma_verified=true;
        dma_upload=upload_dma_us<upload_cpu_us;
    }

    int ink_row(uint32_t colour,bool check) {
        const uint64_t key=(uint64_t(check)<<32)|colour;
        // Neighbouring palette colours often differ in just one channel.
        uint32_t hash=(colour^(colour>>16)^uint32_t(check))*0x9e3779b9u;
        unsigned row=hash>>(32-10);
        for (unsigned i=0;i<atlas_height;++i,row=(row+1)&(atlas_height-1)) {
            if (atlas_keys[row]==key) return int(row);
            if (atlas_keys[row]!=UINT64_MAX) continue;
            atlas_keys[row]=key; ++occupied;
            auto *ink=static_cast<uint32_t *>(palette.data)+row*atlas_width;
            if (check) {
                for (unsigned x=0;x<atlas_width;x+=2) { ink[x]=colour|0xff000000u; ink[x+1]=0; }
            } else std::fill_n(ink,atlas_width,colour);
            return int(row);
        }
        return -1;
    }

    bool make_context() {
        SceGxmInitializeParams init{};
        init.displayQueueMaxPendingCount=1;
        init.displayQueueCallback=[](const void *){};
        init.displayQueueCallbackDataSize=4;
        init.parameterBufferSize=4*1024*1024;
        if (!ok(sceGxmInitialize(&init),"initialize")) return false;
        initialized=true;
        complete.address=sceGxmGetNotificationRegion();
        if (!complete.address) return false;
        complete.value=*complete.address;
        SceGxmContextParams c{};
        c.vdmRingBufferMemSize=SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
        c.vertexRingBufferMemSize=SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
        c.fragmentRingBufferMemSize=SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
        c.fragmentUsseRingBufferMemSize=SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
        if (!vdm.allocate(c.vdmRingBufferMemSize) || !vertex_ring.allocate(c.vertexRingBufferMemSize) ||
            !fragment_ring.allocate(c.fragmentRingBufferMemSize) ||
            !fragment_code.allocate(c.fragmentUsseRingBufferMemSize,Memory::fragment_code)) return false;
        host_memory.resize(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
        c.hostMem=host_memory.data();
        c.hostMemSize=host_memory.size();
        c.vdmRingBufferMem=vdm.data;
        c.vertexRingBufferMem=vertex_ring.data;
        c.fragmentRingBufferMem=fragment_ring.data;
        c.fragmentUsseRingBufferMem=fragment_code.data;
        c.fragmentUsseRingBufferOffset=fragment_code.offset;
        if (!ok(sceGxmCreateContext(&c,&ctx),"context")) return false;

        SceGxmRenderTargetParams t{};
        t.width=width; t.height=height; t.scenesPerFrame=1;
        t.multisampleMode=SCE_GXM_MULTISAMPLE_NONE; t.driverMemBlock=-1;
        return ok(sceGxmCreateRenderTarget(&t,&target),"target");
    }

    bool make_shaders() {
        constexpr unsigned pool=64*1024;
        if (!patch.allocate(pool) || !vertex_usse.allocate(pool,Memory::vertex_code) ||
            !fragment_usse.allocate(pool,Memory::fragment_code)) return false;
        SceGxmShaderPatcherParams p{};
        p.hostAllocCallback=[](void *,unsigned n){return malloc(n);};
        p.hostFreeCallback=[](void *,void *mem){free(mem);};
        p.bufferMem=patch.data; p.bufferMemSize=pool;
        p.vertexUsseMem=vertex_usse.data; p.vertexUsseMemSize=pool; p.vertexUsseOffset=vertex_usse.offset;
        p.fragmentUsseMem=fragment_usse.data; p.fragmentUsseMemSize=pool; p.fragmentUsseOffset=fragment_usse.offset;
        if (!ok(sceGxmShaderPatcherCreate(&p,&patcher),"shader patcher") ||
            !ok(sceGxmShaderPatcherRegisterProgram(patcher,&vr_texture_v,&vertex_id),"vertex shader") ||
            !ok(sceGxmShaderPatcherRegisterProgram(patcher,&vr_texture_f,&fragment_id),"fragment shader")) return false;
        const auto *pos=sceGxmProgramFindParameterByName(&vr_texture_v,"aPosition");
        const auto *uv=sceGxmProgramFindParameterByName(&vr_texture_v,"aTexcoord");
        matrix=sceGxmProgramFindParameterByName(&vr_texture_v,"wvp");
        if (!pos || !uv || !matrix) return false;
        SceGxmVertexAttribute attr[2]={
            {0,0,SCE_GXM_ATTRIBUTE_FORMAT_F32,2,uint16_t(sceGxmProgramParameterGetResourceIndex(pos))},
            {0,8,SCE_GXM_ATTRIBUTE_FORMAT_F32,2,uint16_t(sceGxmProgramParameterGetResourceIndex(uv))}};
        const SceGxmVertexStream stream={sizeof(Vertex),SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
        SceGxmBlendInfo mask{};
        mask.colorMask=SCE_GXM_COLOR_MASK_ALL;
        mask.colorFunc=mask.alphaFunc=SCE_GXM_BLEND_FUNC_ADD;
        mask.colorSrc=SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        mask.colorDst=mask.alphaDst=SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        mask.alphaSrc=SCE_GXM_BLEND_FACTOR_ZERO;
        return ok(sceGxmShaderPatcherCreateVertexProgram(patcher,vertex_id,attr,2,&stream,1,&vp),"vertex layout") &&
            ok(sceGxmShaderPatcherCreateFragmentProgram(patcher,fragment_id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                SCE_GXM_MULTISAMPLE_NONE,nullptr,&vr_texture_v,&solid),"opaque program") &&
            ok(sceGxmShaderPatcherCreateFragmentProgram(patcher,fragment_id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                SCE_GXM_MULTISAMPLE_NONE,&mask,&vr_texture_v,&checker),"checker program");
    }

    bool make_buffers() {
        if (!pixels.allocate(width*height*4,Memory::normal,true) ||
            !background.allocate(width*height*4,Memory::normal,true) ||
            !palette.allocate(atlas_width*atlas_height*4,Memory::normal,true) ||
            !vertices.allocate((quad_limit+1)*4*sizeof(Vertex),Memory::normal,true) ||
            !indices.allocate(2*index_quads*6*sizeof(uint16_t),Memory::normal,true)) return false;
        auto *ix=static_cast<uint16_t *>(indices.data);
        for (unsigned q=0;q<index_quads;++q) {
            const unsigned v=q*4;
            for (unsigned j : {0u,1u,2u,2u,1u,3u}) *ix++=uint16_t(v+j);
        }
        for (unsigned q=index_quads;q>0;--q) {
            const unsigned v=(q-1)*4;
            for (unsigned j : {0u,1u,2u,2u,1u,3u}) *ix++=uint16_t(v+j);
        }
        auto *v=static_cast<Vertex *>(vertices.data);
        v[0]={0,0,0,0}; v[1]={width,0,1,0}; v[2]={0,height,0,1}; v[3]={width,height,1,1};
        if (!ok(sceGxmColorSurfaceInit(&surface,SCE_GXM_COLOR_FORMAT_A8R8G8B8,SCE_GXM_COLOR_SURFACE_LINEAR,
                SCE_GXM_COLOR_SURFACE_SCALE_NONE,SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,width,height,width,pixels.data),"colour surface") ||
            !ok(sceGxmTextureInitLinear(&background_tex,background.data,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB,width,height,0),"backdrop texture") ||
            !ok(sceGxmTextureInitLinear(&palette_tex,palette.data,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB,atlas_width,atlas_height,0),"ink texture")) return false;
        for (auto tex : {&background_tex,&palette_tex}) {
            sceGxmTextureSetMinFilter(tex,SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetMagFilter(tex,SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetVAddrMode(tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
        sceGxmTextureSetUAddrMode(&background_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
        return ok(sceGxmTextureSetUAddrMode(&palette_tex,SCE_GXM_TEXTURE_ADDR_REPEAT),"ink repeat");
    }

    bool geometry(const gpu3d_poly *p,size_t count,const gpu3d_span *spans,size_t ns,bool combined) {
        if (occupied>atlas_height*3/4) {
            atlas_keys.fill(UINT64_MAX);
            occupied=0;
        }
        unsigned last_poly=UINT32_MAX;
        float row=0;
        quads=0;
        batches.clear();
        VertexWriter writer(*this);
        auto emit=[&](unsigned poly,float y0,float y1,
                                                  float l0,float r0,float l1,float r1) {
            if (poly>=count || quads==quad_limit) return false;
            const bool check=(p[poly].flags&G3_CHECKER)!=0;
            const bool blend=check || (combined && !(p[poly].colour&0xff000000u));
            if (poly!=last_poly) {
                if (p[poly].flags&(G3_SHADOW|G3_ROWS)) return false;
                // The coverage blend writes zero marker bits for painted pixels.
                // A solid with other marker bits uses the opaque program.
                const uint32_t colour=blend ? p[poly].colour|0xff000000u : p[poly].colour;
                int slot=ink_row(colour,check);
                if (slot<0) return false;
                row=(float(slot)+0.5f)/atlas_height;
                last_poly=poly;
            }
            if (batches.empty() || batches.back().checker!=blend || batches.back().count==index_quads)
                batches.push_back({quads,0,blend});
            ++batches.back().count; ++quads;
            auto *v=writer.next_quad();
            auto vertex=[&](float x,float y) {
                *v++={x,y,check ? (x+y-0.5f)/atlas_width : 0.5f/atlas_width,row};
            };
            vertex(l0,y0); vertex(r0,y0); vertex(l1,y1); vertex(r1,y1);
            return true;
        };
        if (!vita_cabinet_mesh(edges,spans,ns,count,width,height,edge_fraction_range,emit,integer_edge_rows)) return false;
        writer.flush();
        return true;
    }

    bool prepare(const gpu3d_poly *p,size_t count,const gpu3d_span *s,size_t ns) {
#ifdef VR_VITA_GXM_PRESENT
        if (!wait_for_display()) return false;
#endif
        const bool combined=count && std::any_of(p,p+count,[](const gpu3d_poly &poly) {
            return (poly.flags&G3_CHECKER)!=0;
        });
        if (geometry(p,count,s,ns,combined)) return true;
        if (occupied<atlas_height) return false;
        atlas_keys.fill(UINT64_MAX);
        occupied=0;
        return geometry(p,count,s,ns,combined);
    }

    bool projection(unsigned w,unsigned h) {
        sceGxmSetDefaultRegionClipAndViewport(ctx,w-1,h-1);
        sceGxmSetCullMode(ctx,SCE_GXM_CULL_NONE);
        sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetVertexProgram(ctx,vp);
        const float ortho[16]={2.0f/w,0,0,0, 0,-2.0f/h,0,0, 0,0,1,0, -1,1,0,1};
        void *uniform=nullptr;
        return ok(sceGxmReserveVertexDefaultUniformBuffer(ctx,&uniform),"uniform") &&
            ok(sceGxmSetUniformDataF(uniform,matrix,0,16,ortho),"projection");
    }

    bool draw_rect(const SceGxmTexture &tex,SceGxmFragmentProgram *program,const Vertex *rect) {
        sceGxmSetFragmentProgram(ctx,program);
        return ok(sceGxmSetFragmentTexture(ctx,0,&tex),"texture") &&
            ok(sceGxmSetVertexStream(ctx,0,rect),"rectangle vertices") &&
            ok(sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,indices.data,6),"draw rectangle");
    }

    bool draw_batches(bool direct=false) {
        if (!ok(sceGxmSetFragmentTexture(ctx,0,&palette_tex),"polygon inks")) return false;
        for (const auto &batch : batches) {
            sceGxmSetFragmentProgram(ctx,batch.checker?checker:solid);
            auto *start=static_cast<Vertex *>(vertices.data)+(batch.first+1)*4;
            if (!ok(sceGxmSetVertexStream(ctx,0,start),"polygon vertices") ||
                !ok(sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,indices.data,batch.count*6),"draw polygons"))
                return false;
        }
        if (direct) direct_draw_calls+=batches.size();
        return true;
    }

    bool finish_scene(bool drawn) {
        ++complete.value;
        if (!ok(sceGxmEndScene(ctx,nullptr,&complete),"end scene")) return false;
        return wait_notification("fragment fence") && drawn;
    }

    bool resolve(int y0,int y1) {
        ++complete.value;
        if (!ok(sceGxmTransferCopy(width,y1-y0+1,0,0,SCE_GXM_TRANSFER_COLORKEY_NONE,
                    SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,SCE_GXM_TRANSFER_LINEAR,pixels.data,0,y0,width*4,
                    SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,SCE_GXM_TRANSFER_LINEAR,background.data,0,y0,width*4,
                    nullptr,0,&complete),"resolve pixels") ||
            !wait_notification("resolve fence")) return false;
        return true;
    }

    bool submit() {
        if (!ok(sceGxmBeginScene(ctx,0,target,nullptr,nullptr,nullptr,&surface,nullptr),"begin scene")) return false;
        return finish_scene(projection(width,height) &&
            draw_rect(background_tex,solid,static_cast<Vertex *>(vertices.data)) && draw_batches());
    }

#ifdef VR_VITA_GXM_PRESENT
#include "vita_gpu_present.inc"
#endif

public:
    std::vector<gpu3d_edge> *fixed_edges() override { return &edges; }
    const char *name() const override { return "Vita GXM"; }
    bool init() {
        atlas_keys.fill(UINT64_MAX);
        if (!make_context() || !make_shaders() || !make_buffers()) return false;
        integer_edge_rows=true;
        if (check_pixels()) return true;
        integer_edge_rows=false;
        edges.clear();
        if (check_pixels()) return true;
        edges.clear();
        edge_fraction_range=3*(1<<14); // Previous 1/8 pixel clearance.
        return check_pixels();
    }
    bool check_pixels() {
        std::vector<uint32_t> image(width*height),expected;
        for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x)
            image[y*width+x]=0x84000000u | (x&255)<<16 | (y&255)<<8 | ((x+y)&255);
        measure_upload(image);
        expected=image;
        gpu3d_poly ink[4]{};
        ink[0].colour=0x00426bad;
        ink[1].colour=0x00aa25e7;
        ink[1].flags=G3_CHECKER;
        ink[2].colour=0xffabcdef;
        ink[3].colour=0x00ffff00;
        // The Acropolis road touches x=495 on the first row of this steep edge.
        edges.push_back({3,249,252,878192,32440320,-183500,-10704213,0,495});
        // Tapered and subpixel-width faces captured on the three courses.
        edges.push_back({3,129,149,27918336,28263890,-160563,-154903,0,495});
        edges.push_back({3,118,137,21037056,21420442,-141419,-140902,0,495});
        edges.push_back({3,271,290,12845056,12936806,91750,91750,0,495});
        edges.push_back({3,191,216,11665408,28901376,-173015,141557,0,495});
        std::vector<gpu3d_span> spans;
        for (int y=4;y<220;++y) spans.push_back({0,y,4+y/2,390});
        for (int y=16;y<300;++y) spans.push_back({1,y,32+y/3,460-y/4});
        spans.push_back({2,120,160,210});
        for (auto &s:spans) for (int x=s.xa;x<=s.xb;++x)
            if (!(ink[s.poly].flags&G3_CHECKER) || !((x^s.y)&1))
                expected[s.y*width+x]=ink[s.poly].colour;
        for (const auto &edge:edges) {
            for (int y=edge.y0;y<edge.y1;++y) {
                const int n=y-edge.y0;
                const int left=std::max(edge.clip0,(edge.left+n*edge.dl)>>16);
                const int right=std::min(edge.clip1,(edge.right+n*edge.dr)>>16);
                for (int x=left;x<=right;++x) expected[y*width+x]=ink[edge.poly].colour;
            }
        }
        const auto original=image;
        for (int attempt=0;attempt<2;++attempt) {
            if (attempt) image=original;
            if (!draw(ink,4,spans.data(),spans.size(),0,image.data(),image.size()*4,width,height,0,height-1,nullptr))
                return false;
            unsigned differences=0;
            for (unsigned i=0;i<image.size();++i) if (image[i]!=expected[i]) {
                if (differences<3) sceClibPrintf("GXM self-test at %u,%u expected %08x got %08x\n",
                    i%width,i/width,expected[i],image[i]);
                ++differences;
            }
            sceClibPrintf("GXM self-test: %u of %u pixels differ; solid %08x checker %08x line %08x\n",
                differences,width*height,image[15*width+72],image[60*width+64],image[120*width+180]);
            if (!differences) {
                edges.clear();
                return true;
            }
        }
        return false;
    }
    bool draw(const gpu3d_poly *polys,size_t count,const gpu3d_span *spans,size_t ns,size_t extra,
              uint32_t *px,size_t bytes,int w,int h,int y0,int y1,double *) override {
        if (w!=int(width) || h!=int(height) || bytes<width*height*4 || extra ||
            y0<0 || y1>=h || y1<y0) return false;
        if (!prepare(polys,count,spans,ns)) return false;
        if (!quads) return true;
        upload_pixels(background.data,px,width*height*4);
        if (!submit()) return false;
        if (!resolve(y0,y1)) return false;
        const size_t offset=size_t(y0)*width;
        memcpy(px+offset,static_cast<uint32_t *>(background.data)+offset,size_t(y1-y0+1)*width*4);
        return true;
    }
    ~VitaGPU() override {
#ifdef VR_VITA_GXM_PRESENT
        wait_for_display();
#endif
        if (ctx) sceGxmFinish(ctx);
        if (initialized) sceGxmDisplayQueueFinish();
#ifdef VR_VITA_GXM_PRESENT
        release_present();
#endif
        if (checker) sceGxmShaderPatcherReleaseFragmentProgram(patcher,checker);
        if (solid) sceGxmShaderPatcherReleaseFragmentProgram(patcher,solid);
        if (vp) sceGxmShaderPatcherReleaseVertexProgram(patcher,vp);
        if (fragment_id) sceGxmShaderPatcherUnregisterProgram(patcher,fragment_id);
        if (vertex_id) sceGxmShaderPatcherUnregisterProgram(patcher,vertex_id);
        if (patcher) sceGxmShaderPatcherDestroy(patcher);
        if (target) sceGxmDestroyRenderTarget(target);
        if (ctx) sceGxmDestroyContext(ctx);
        for (auto *mem : {&pixels,&background,&palette,&vertices,&indices,&patch,&vertex_usse,&fragment_usse,
                          &vdm,&vertex_ring,&fragment_ring,&fragment_code}) mem->release();
        if (initialized) sceGxmTerminate();
    }
};
}
std::unique_ptr<VitaRenderer> make_vita_gpu()
{
    auto gpu=std::make_unique<VitaGPU>();
    if (!gpu->init()) return nullptr;
    return gpu;
}

#ifdef VR_VITA_GXM_PRESENT
bool check_vita_scanout(VitaRenderer &gpu) {
    model1::gpu_parts parts;
    std::vector<uint32_t> lower(width*height),upper(64*64),reference;
    for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x)
        lower[y*width+x]=((x&255)<<16)|((y&255)<<8)|((x+y)&255);
    for (unsigned y=0;y<64;++y) for (unsigned x=0;x<64;++x)
        upper[y*64+x]=((x+y)%5)?model1::KEY:0x00c02087;
    parts.img[model1::TEX_MID]={lower.data(),width,height,width,1};
    parts.img[model1::TEX_TOP]={upper.data(),64,64,64,1};
    model1::gpu_op fill;
    fill.dw=width; fill.dh=height; fill.colour=0x125460;
    parts.ops.push_back(fill);
    model1::gpu_op image;
    image.tex=model1::TEX_MID; image.dw=image.sw=width; image.dh=image.sh=height;
    parts.ops.push_back(image);
    image.tex=model1::TEX_TOP;image.dw=image.sw=64;image.dh=image.sh=64;image.dx=36;image.dy=59;
    parts.ops.push_back(image);
    model1::compose_cpu(parts,width,height,reference);
    for (unsigned mode=0;mode<3;++mode) {
        const bool wide=mode!=1,fit=mode==2;
        if (!gpu.present(parts,wide,fit,false)) return false;
        const bool match=vr_screen_check_arcade(reference.data(),width,height,wide,fit,false,true);
        sceClibPrintf("VR GXM composed screen aspect %u %s\n",mode,match?"matched":"differed");
        if (match && (!gpu.present_cpu_picture(reference.data(),wide,fit,false) ||
            !vr_screen_check_arcade(reference.data(),width,height,wide,fit,false,true))) {
            sceClibPrintf("VR GXM CPU picture scale failed at aspect %u\n",mode);
            return false;
        }
        if (!match) {
            SceDisplayFrameBuf front{};
            front.size=sizeof(front);
            if (sceDisplayGetFrameBuf(&front,SCE_DISPLAY_SETBUF_IMMEDIATE)==0 && vr_screen_owns_buffer(front.base))
                if (FILE *fp=fopen("ux0:data/virtua-racing/compare-gxm-scanout.argb","wb")) {
                    fwrite(front.base,4,front.pitch*front.height,fp); fclose(fp);
                }
            return false;
        }
    }
    unsigned dma_trials=0;
    VitaScaleSample prior;
    for (unsigned frame=0;frame<18;++frame) {
        for (auto &pixel:reference) pixel^=0x007351ac;
        if (!gpu.present_cpu_picture(reference.data(),true,false,false,&prior,0x14) ||
            !vr_screen_check_arcade(reference.data(),width,height,true,false,false,true)) return false;
        if (frame>0 && frame<=16) dma_trials+=prior.used_dma;
    }
    if (dma_trials!=0 && dma_trials!=16) return false;
    sceClibPrintf("VR live uploads matched all 18 panel images, %u DMA uploads in 16 measured pictures\n",dma_trials);
    // The relative order is underlay, polygons, then HUD. Derive the original
    // polygon texels independently before comparing every physical display pixel.
    std::vector<uint32_t> plane(width*height,model1::KEY);
    for (int y=58;y<=96;++y) for (int x=29;x<=81;++x)
        if (!((y^x)&1)) plane[y*width+x]=0x00632672;
    for (int n=0;n<3;++n)
        for (int x=(878192-n*183500)>>16;x<=((32440320-n*10704213)>>16);++x)
            plane[(249+n)*width+x]=0x00ffff00;
    parts.img[model1::TEX_3D]={plane.data(),width,height,width,1};
    image={};
    image.tex=model1::TEX_3D; image.dw=image.sw=width; image.dh=image.sh=height;
    parts.ops.insert(parts.ops.begin()+2,image);
    model1::compose_cpu(parts,width,height,reference);
    parts.d3_target=0;
    for (unsigned method=0;method<3;++method) for (unsigned aspect=0;aspect<3;++aspect) {
        const bool hardware=method!=0;
        std::vector<gpu3d_poly> polys(2);
        polys[0].colour=0x00632672; polys[0].flags=G3_CHECKER;
        polys[1].colour=0x00ffff00;
        std::vector<gpu3d_span> spans;
        for (int y=58;y<=96;++y) spans.push_back({0,y,29,81});
        auto &edges=*gpu.fixed_edges();
        edges.clear();
        edges.push_back({1,249,252,878192,32440320,-183500,-10704213,0,495});
        gpu.set_gpu_polygons(hardware,method==2);
        const bool wide=aspect!=1,fit=aspect==2;
        if (!gpu.take_target(polys,spans,0,width,height,58,251,0) ||
            !gpu.present(parts,wide,fit,false) ||
            !vr_screen_check_arcade(reference.data(),width,height,wide,fit,false,true)) return false;
        sceClibPrintf("VR polygon scanout %s aspect %u matched\n",method==2?"GXM cabinet":hardware?"GXM panel":"ARM+GXM",aspect);
    }
    return true;
}
#endif
