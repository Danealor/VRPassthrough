// Texture rotation compute shader
// Rotates texture by 90 degree increments
// For now: simple passthrough (rotation will be implemented later)

cbuffer RotationConstants : register(b0) {
    int rotationDegrees;  // 0, 90, 180, or 270
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID) {
    // For now: simple passthrough (no rotation)
    // TODO: Implement rotation based on rotationDegrees constant
    OutputTexture[DTid.xy] = InputTexture[DTid.xy];
}
