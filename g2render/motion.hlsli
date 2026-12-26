// Phase 2: motion of solid objects (motion.h MotionConstants): render pixels, the frame before's place minus this one's.
cbuffer Motion : register(b3) {
    row_major float4x4 prevViewProj;   // of the frame before, without jitter
    float4 motionViewport;             // x, y, w, h
    float2 motionJitter;               // of this frame: pixels, right and down
    float prevTime;                    // the wind's clock then
    float mipBias;                     // of textures, when the picture is scaled up
    float cutoutBias;                  // of those with holes: as at full size, sharper ones flicker, blurred ones lose thin bars
    float treeWind;                    // how far the level's own trees sway
    float2 dots;                       // dissolve.hlsli: x: added to the pattern in this frame; y: how much of the rock's ledges and grain is there (rock.hlsli)
    float4 keyLight;                   // Phase 4C: where most light comes from outdoors; w: how much of it
    float4 landEye;                    // land.hlsl: xyz the camera; w: how much the ground is rounded
};
float2 PixelMotion(float2 at, float4 prevClip) {
    if (prevClip.w < 0.001) return 0;
    return motionViewport.xy + (prevClip.xy / prevClip.w * float2(0.5, -0.5) + 0.5) * motionViewport.zw - (at - motionJitter);
}
