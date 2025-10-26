// YUY2 to RGBA conversion compute shader
// Stub implementation - will be fully implemented later

RWTexture2D<float4> OutputRGBA : register(u0);

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID) {
    // Stub: just output black
    OutputRGBA[DTid.xy] = float4(0, 0, 0, 1);
}
