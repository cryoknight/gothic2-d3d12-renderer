// Phase 2: the motion picture the upscalers read. Where a solid object wrote its own motion and is still the nearest thing,
// that; elsewhere (sky, water, objects that have almost faded) the camera's motion at the pixel's depth.
cbuffer Fill : register(b0) {
    row_major float4x4 reproject;   // clip space of now -> clip space of the frame before, both without jitter
    float4 viewport;
    float2 jitter;
    float infinity;                 // the depth of what is endlessly far
    float unused;
};
Texture2D<float2> solid : register(t0);
Texture2D<float> solidDepth : register(t1);
Texture2D<float> depth : register(t2);

float4 VSMain(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float2 PSMain(float4 pos : SV_Position) : SV_Target {
    const int3 at = int3(pos.xy, 0);
    const float2 own = solid.Load(at);
    const float d = depth.Load(at);
    if (own.x < 50000 && d > solidDepth.Load(at) - 1e-6) return own;
    const float2 now = pos.xy - jitter, ndc = ((now - viewport.xy) / viewport.zw - 0.5) * float2(2, -2);
    const float4 was = mul(float4(ndc, d < 1 ? d : infinity, 1), reproject);
    if (abs(was.w) < 1e-6) return 0;
    return viewport.xy + (was.xy / was.w * float2(0.5, -0.5) + 0.5) * viewport.zw - now;
}
