// RGBA16_FLOAT copied to a row-pitched buffer. Preserve the exact bits of
// every non-marker pixel. Direct3D NDC uses Y up, the game encodes Y down.
RWByteAddressBuffer vectors : register(u0);
ByteAddressBuffer depth : register(t0);
cbuffer Size : register(b0) {
    uint width; uint height; uint pitch; uint depthPitch;
    row_major float4x4 currentToPrevious;
};
[numthreads(16,16,1)]
void main(uint3 pos : SV_DispatchThreadID)
{
    if (pos.x >= width || pos.y >= height) return;
    uint address = pos.y * pitch + pos.x * 8;
    uint2 v = vectors.Load2(address);
    if (v.x != 0x40004000 || v.y != 0) return;
    uint replacement = 0;
    [branch] if (depthPitch != 0)
    {
        float z = asfloat(depth.Load(pos.y * depthPitch + pos.x * 4));
        float2 xy = (float2(pos.xy)+0.5) / float2(width,height) * float2(2,-2) + float2(-1,1);
        float4 old = mul(float4(xy,z,1),currentToPrevious);
        if (z>=0 && z<=1 && old.w>0.0001)
        {
            float2 motion = (old.xy/old.w - xy) * float2(0.5,-0.5);
            if (all(abs(motion)<=1))
            {
                // Canonicalize signed zero only for the two reconstructed components.
                uint2 halfBits = f32tof16(motion);
                replacement = (halfBits.x==0x8000 ? 0 : halfBits.x) |
                              ((halfBits.y==0x8000 ? 0 : halfBits.y)<<16);
            }
        }
    }
    vectors.Store(address, replacement);
}
