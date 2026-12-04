#pragma once

// Each affine output is monotone in each input while the other two are fixed.
// Evaluate its extrema in the same floating-point order as transform_point.
// An independent depth interval gives conservative bounds for each plane.
inline unsigned vita_mesh_clip_mask(const float *box,const float *matrix,
                                    float bottom,float top,float left,float right)
{
    float low[3],high[3];
    for (int axis=0;axis<3;++axis) {
        const auto term=[&](int i,bool upper) {
            const float k=matrix[3*i+axis];
            return k*box[i+3*(upper!=(k<0))];
        };
        low[axis]=((term(0,false)+term(1,false))+term(2,false))+matrix[9+axis];
        high[axis]=((term(0,true)+term(1,true))+term(2,true))+matrix[9+axis];
    }
    const auto min_depth=[&](float slope) { return (slope<0 ? high[2] : low[2])*slope; };
    const auto max_depth=[&](float slope) { return (slope<0 ? low[2] : high[2])*slope; };
    // Negated comparisons keep any unordered interval on the clipping path.
    return unsigned(!(high[1]<=min_depth(bottom))) |
           (unsigned(!(low[1]>=max_depth(top)))<<1) |
           (unsigned(!(low[0]>=max_depth(left)))<<2) |
           (unsigned(!(high[0]<=min_depth(right)))<<3);
}
