// Each slot contains its vertices followed by immutable quad indices.
// take_target waits for the prior display job before sharing the live palette.
static constexpr unsigned enhanced_capacity=8192;
struct EnhancedSlot {
    Block memory;
    unsigned quads{};
    Vertex *verts() const { return static_cast<Vertex*>(memory.data); }
    uint16_t *indices() const { return reinterpret_cast<uint16_t*>(verts()+enhanced_capacity*4); }
    bool init() {
        if (memory.mapped) return true;
        if (!memory.allocate(enhanced_capacity*(4*sizeof(Vertex)+6*sizeof(uint16_t)),Memory::normal,true)) {
            memory.release();
            return false;
        }
        auto *out=indices();
        for (unsigned q=0;q<enhanced_capacity;++q)
            for (unsigned k : {0u,1u,2u,2u,1u,3u}) *out++=uint16_t(4*q+k);
        return true;
    }
};
std::array<EnhancedSlot,3> enhanced_slots;
unsigned enhanced_slot=0;
bool enhanced_target=false;
struct ScreenPoint { float x,y; };

// A cabinet list may use a sub-viewport. Clip against its inclusive bounds
// before triangulating. The GPU clips full-screen geometry to the render target.
static int clip_enhanced(const gpu3d_poly &p,std::array<ScreenPoint,12> &points) {
    for (unsigned k=0;k<4;++k) points[k]={p.x[k],p.y[k]};
    if (p.cx0<=0 && p.cy0<=0 && p.cx1>=int(width)-1 && p.cy1>=int(height)-1) return 4;
    const float limits[]={float(p.cx0),float(p.cx1+1),float(p.cy0),float(p.cy1+1)};
    int count=4;
    for (int side=0;side<4 && count;++side) {
        std::array<ScreenPoint,12> clipped;
        int size=0;
        auto distance=[&](ScreenPoint a) {
            float d=(side<2 ? a.x : a.y)-limits[side];
            return (side & 1) ? -d : d;
        };
        auto a=points[count-1];
        float da=distance(a);
        for (int k=0;k<count;++k) {
            auto b=points[k];
            float db=distance(b);
            if ((da>=0)!=(db>=0)) {
                if (size==int(clipped.size())) return -1;
                float t=da/(da-db);
                clipped[size++]={a.x+t*(b.x-a.x),a.y+t*(b.y-a.y)};
            }
            if (db>=0) {
                if (size==int(clipped.size())) return -1;
                clipped[size++]=b;
            }
            a=b;
            da=db;
        }
        std::copy_n(clipped.begin(),size,points.begin());
        count=size;
    }
    return count;
}

bool emit_enhanced_quad(const gpu3d_poly &poly,EnhancedSlot &slot,VertexWriter &writer) {
    std::array<ScreenPoint,12> points;
    int count=clip_enhanced(poly,points);
    if (count<0) return false;
    if (count<3) return true;
    const bool checker=(poly.flags&G3_CHECKER)!=0;
    int row=ink_row(poly.colour|0xff000000u,checker);
    if (row<0) return false;
    const float ink=(row+0.5f)/atlas_height;
    const auto vertex=[&](ScreenPoint p)->Vertex {
        return {p.x,p.y,checker ? (p.x+p.y-0.5f)/atlas_width : 0.5f/atlas_width,ink};
    };
    for (int k=1;k+1<count;k+=2) {
        if (slot.quads==enhanced_capacity) return false;
        Vertex *dst=writer.next_quad();
        dst[0]=vertex(points[k]); dst[1]=vertex(points[k+1]);
        dst[2]=vertex(points[0]); dst[3]=vertex(points[std::min(k+2,count-1)]);
        ++slot.quads;
    }
    return true;
}

bool begin_enhanced_mesh() {
    enhanced_slot=(enhanced_slot+1)%enhanced_slots.size();
    auto &slot=enhanced_slots[enhanced_slot];
    if (!slot.init()) return false;
    if (occupied>atlas_height*3/4) { atlas_keys.fill(UINT64_MAX); occupied=0; }
    slot.quads=0;
    return true;
}

bool build_enhanced_mesh(const std::vector<gpu3d_poly> &polys) {
    if (!begin_enhanced_mesh()) return false;
    auto &slot=enhanced_slots[enhanced_slot];
    VertexWriter writer(*this,slot.verts());
    for (const auto &poly : polys)
        if (!emit_enhanced_quad(poly,slot,writer)) return false;
    writer.flush();
    return true;
}

#ifdef VR_GXM_FUSED_MESH
bool pack_sorted_mesh(size_t count,const VitaBatchAt &batch_at,bool blend_shadows) {
    if (!begin_enhanced_mesh()) return false;
    auto &slot=enhanced_slots[enhanced_slot];
    VertexWriter writer(*this,slot.verts());
    for (size_t n=0;n<count;++n) {
        const auto batch=batch_at(n);
        if (batch.y2<batch.y1) continue;
        const bool full_view=batch.x1<=0 && batch.y1<=0 &&
            batch.x2>=int(width)-1 && batch.y2>=int(height)-1;
        for (size_t i=0;i<batch.faces.size();++i) {
            if (i+16<batch.faces.size()) __builtin_prefetch(batch.faces[i+16]);
            if (i+8<batch.faces.size())
                for (const auto *point:batch.faces[i+8]->p) {
                    __builtin_prefetch(point);
                    __builtin_prefetch(reinterpret_cast<const char *>(point+1)-1);
                }
            const auto &face=*batch.faces[i];
            const int colour=face.col<0 ? -1-face.col : face.col;
            constexpr int moire=0x01000000;
            if (blend_shadows && (colour&moire)) return false;
            ScreenPoint corners[4];
            bool inside=true;
            for (unsigned k=0;k<4;++k) {
                const auto &s=face.p[k]->s;
                corners[k]={float(s.x),float(s.y)};
                if (!full_view && !(corners[k].x>=batch.x1 && corners[k].x<=batch.x2+1 &&
                                    corners[k].y>=batch.y1 && corners[k].y<=batch.y2+1)) inside=false;
            }
            const bool checker=(colour&moire)!=0;
            if (inside) {
                const int row=ink_row(0xff000000u|(uint32_t(colour)&0xffffff),checker);
                if (row<0 || slot.quads==enhanced_capacity) return false;
                const float ink=(row+0.5f)/atlas_height;
                auto *out=writer.next_quad();
                // Same fan diagonal and checker phase as the clipped emitter.
                for (unsigned k : {1u,2u,0u,3u}) {
                    const auto p=corners[k];
                    *out++={p.x,p.y,checker ? (p.x+p.y-0.5f)/atlas_width : 0.5f/atlas_width,ink};
                }
                ++slot.quads;
                continue;
            }
            gpu3d_poly poly{};
            poly.cx0=batch.x1; poly.cx1=batch.x2; poly.cy0=batch.y1; poly.cy1=batch.y2;
            poly.colour=uint32_t(colour)&0xffffff;
            poly.flags=checker ? G3_CHECKER : 0;
            for (unsigned k=0;k<4;++k) { poly.x[k]=corners[k].x; poly.y[k]=corners[k].y; }
            if (!emit_enhanced_quad(poly,slot,writer)) return false;
        }
    }
    writer.flush();
    return true;
}
#endif
