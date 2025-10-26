// YUY2 to RGBA conversion compute shader
// YUY2 format: packed as [Y0 U Y1 V] where U and V are shared between two pixels
// Input texture is R8G8_UNORM where RG contains the packed YUY2 data

Texture2D<float2> InputYUY2 : register(t0);
RWTexture2D<float4> OutputRGBA : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID) {
    // Each thread processes one pixel
    uint x = DTid.x;
    uint y = DTid.y;

    // YUY2 format: pixels come in pairs [Y0 U Y1 V]
    // Determine if we're an even or odd pixel
    uint pairIndex = x / 2;
    bool isEvenPixel = (x % 2) == 0;

    // Sample the packed YUY2 data
    // For even pixels (x=0,2,4...): we want Y0 and UV
    // For odd pixels (x=1,3,5...): we want Y1 and UV
    float2 sample0 = InputYUY2[uint2(pairIndex * 2, y)];     // [Y0 U]
    float2 sample1 = InputYUY2[uint2(pairIndex * 2 + 1, y)]; // [Y1 V]

    // Extract Y, U, V components
    float Y = isEvenPixel ? sample0.r : sample1.r;
    float U = sample0.g;
    float V = sample1.g;

    // Convert from [0,1] range to proper YUV range
    // Y is in range [16/255, 235/255] -> normalize to [0, 1]
    // U and V are in range [16/255, 240/255] -> normalize to [-0.5, 0.5]
    Y = (Y * 255.0 - 16.0) / 219.0;
    U = (U * 255.0 - 128.0) / 224.0;
    V = (V * 255.0 - 128.0) / 224.0;

    // YUV to RGB conversion (ITU-R BT.601)
    float R = Y + 1.402 * V;
    float G = Y - 0.344136 * U - 0.714136 * V;
    float B = Y + 1.772 * U;

    // Clamp to valid range
    R = saturate(R);
    G = saturate(G);
    B = saturate(B);

    // Output RGBA
    OutputRGBA[uint2(x, y)] = float4(R, G, B, 1.0);
}
