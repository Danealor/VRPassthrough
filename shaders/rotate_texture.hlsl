// Texture rotation shader (vertex + pixel)
// Stub implementation - will be fully implemented later

Texture2D<float4> InputTexture : register(t0);
SamplerState LinearSampler : register(s0);

struct VSOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

// Vertex shader (fullscreen triangle)
VSOutput VSMain(uint vertexID : SV_VertexID) {
    VSOutput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(output.uv * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// Pixel shader
float4 PSMain(VSOutput input) : SV_TARGET {
    // Stub: just passthrough
    return InputTexture.Sample(LinearSampler, input.uv);
}
